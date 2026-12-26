#pragma once

#include "ScatterReadTracker.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <vector>

namespace dma
{
    struct CoalescedBatchStats
    {
        ReadBatchQuality quality{};
        uint64_t physicalRanges = 0;
        uint64_t coalescedMerges = 0;
        uint32_t prepareFailures = 0;
    };

    // Page-safe intra-batch scatter coalescer & deduplicator.
    // Merges overlapping/duplicate reads and adjacent reads on the EXACT SAME
    // 4 KiB virtual page (never crossing a page boundary when bridging gaps, so
    // no extra pages or spurious faults are ever introduced). Single unmerged
    // requests prepare directly into caller buffers with zero extra memcpy.
    template <typename ByteCount = uint32_t>
    class ScatterCoalescer
    {
    public:
        static_assert(sizeof(ByteCount) == 4);

        static constexpr uint64_t kPageShift = 12u;
        static constexpr uint64_t kDefaultMaxGapBytes = 512u;
        static constexpr uint64_t kDefaultMaxMergedBytes = 2048u;

        struct LogicalRequest
        {
            uint64_t address = 0;
            void* dst = nullptr;
            ByteCount size = 0;
            ByteCount* callerOutput = nullptr;
        };

        struct PhysicalRange
        {
            uint64_t address = 0;
            ByteCount size = 0;
            ByteCount completed = 0;
            size_t orderStart = 0;
            size_t orderCount = 0;
            size_t scratchOffset = 0;
            bool prepared = false;
        };

        bool Add(uint64_t address, void* dst, size_t size, ByteCount* callerOutput) noexcept
        {
            if (callerOutput)
                *callerOutput = 0;
            if (!address || !dst || !size ||
                size > static_cast<size_t>((std::numeric_limits<ByteCount>::max)()) ||
                address > (std::numeric_limits<uint64_t>::max)() - (size - 1u)) {
                return false;
            }
            // Preserve VMMDLL_Scatter_PrepareEx's zero-fill contract.
            std::memset(dst, 0, size);
            logical_.push_back(LogicalRequest{
                address,
                dst,
                static_cast<ByteCount>(size),
                callerOutput
            });
            return true;
        }

        size_t LogicalCount() const noexcept { return logical_.size(); }

        template <typename PrepareFn>
        uint32_t PrepareRanges(
            PrepareFn&& prepareFn,
            uint64_t maxGapBytes = kDefaultMaxGapBytes,
            uint64_t maxMergedBytes = kDefaultMaxMergedBytes)
        {
            ranges_.clear();
            const size_t n = logical_.size();
            if (n == 0u)
                return 0u;

            order_.resize(n);
            for (size_t i = 0; i < n; ++i)
                order_[i] = i;

            if (n > 1u) {
                if (n <= 16u) {
                    for (size_t i = 1; i < n; ++i) {
                        const size_t key = order_[i];
                        const auto& keyReq = logical_[key];
                        size_t j = i;
                        while (j > 0u) {
                            const auto& prevReq = logical_[order_[j - 1u]];
                            const bool less = (keyReq.address < prevReq.address) ||
                                (keyReq.address == prevReq.address && keyReq.size > prevReq.size);
                            if (!less)
                                break;
                            order_[j] = order_[j - 1u];
                            --j;
                        }
                        order_[j] = key;
                    }
                } else {
                    std::sort(order_.begin(), order_.end(), [&](size_t a, size_t b) noexcept {
                        const auto& ra = logical_[a];
                        const auto& rb = logical_[b];
                        return ra.address < rb.address ||
                            (ra.address == rb.address && ra.size > rb.size);
                    });
                }
            }

            size_t totalScratchBytes = 0u;
            size_t i = 0u;
            while (i < n) {
                const auto& first = logical_[order_[i]];
                uint64_t curAddr = first.address;
                uint64_t curEnd = curAddr + static_cast<uint64_t>(first.size);
                const uint64_t firstPage = curAddr >> kPageShift;
                bool curSinglePage = firstPage == ((curEnd - 1u) >> kPageShift);

                size_t j = i + 1u;
                while (j < n) {
                    const auto& next = logical_[order_[j]];
                    const uint64_t nextAddr = next.address;
                    const uint64_t nextEnd = nextAddr + static_cast<uint64_t>(next.size);

                    // Exact identical request deduplication is always safe.
                    // Containment on a multi-page range is NOT merged because a
                    // multi-page scatter returns one combined completed count.
                    if (nextAddr == curAddr && nextEnd == curEnd) {
                        ++j;
                        continue;
                    }

                    // Adjacent/overlapping/contained merge ONLY within the exact same 4 KiB page.
                    if (!curSinglePage)
                        break;
                    const uint64_t nextStartPage = nextAddr >> kPageShift;
                    const uint64_t nextEndPage = (nextEnd - 1u) >> kPageShift;
                    if (nextStartPage != firstPage || nextEndPage != firstPage)
                        break;
                    if (nextAddr >= curAddr && nextEnd <= curEnd) {
                        ++j;
                        continue;
                    }
                    if (nextAddr > curEnd + maxGapBytes)
                        break;
                    const uint64_t mergedEnd = (std::max)(curEnd, nextEnd);
                    if (mergedEnd - curAddr > maxMergedBytes)
                        break;

                    curEnd = mergedEnd;
                    ++j;
                }

                const size_t count = j - i;
                const ByteCount rangeSize = static_cast<ByteCount>(curEnd - curAddr);
                size_t scratchOffset = 0u;
                if (count > 1u) {
                    scratchOffset = totalScratchBytes;
                    totalScratchBytes += static_cast<size_t>(rangeSize);
                }

                ranges_.push_back(PhysicalRange{
                    curAddr,
                    rangeSize,
                    0u,
                    i,
                    count,
                    scratchOffset,
                    false
                });
                i = j;
            }

            if (totalScratchBytes > scratch_.size())
                scratch_.resize(totalScratchBytes);

            uint32_t prepareFailures = 0u;
            for (PhysicalRange& range : ranges_) {
                uint8_t* targetBuffer = (range.orderCount == 1u)
                    ? static_cast<uint8_t*>(logical_[order_[range.orderStart]].dst)
                    : (scratch_.data() + range.scratchOffset);
                range.completed = 0u;
                range.prepared = prepareFn(range.address, targetBuffer, range.size, &range.completed);
                if (!range.prepared)
                    ++prepareFailures;
            }
            return prepareFailures;
        }

        CoalescedBatchStats Complete(bool executed) noexcept
        {
            CoalescedBatchStats stats{};
            for (const PhysicalRange& range : ranges_) {
                if (!range.prepared) {
                    ++stats.prepareFailures;
                    for (size_t k = 0; k < range.orderCount; ++k) {
                        const auto& req = logical_[order_[range.orderStart + k]];
                        if (req.callerOutput)
                            *req.callerOutput = 0u;
                    }
                    continue;
                }

                ++stats.physicalRanges;
                if (range.orderCount > 1u)
                    stats.coalescedMerges += static_cast<uint64_t>(range.orderCount - 1u);

                const ByteCount rangeCompleted =
                    (executed && range.completed <= range.size) ? range.completed : 0u;

                if (range.orderCount == 1u) {
                    const auto& req = logical_[order_[range.orderStart]];
                    if (rangeCompleted < req.size) {
                        std::memset(
                            static_cast<uint8_t*>(req.dst) + rangeCompleted,
                            0,
                            static_cast<size_t>(req.size - rangeCompleted));
                    }
                    if (req.callerOutput)
                        *req.callerOutput = rangeCompleted;
                    ++stats.quality.requests;
                    stats.quality.requestedBytes += req.size;
                    stats.quality.completedBytes += rangeCompleted;
                    stats.quality.incompleteRequests += (rangeCompleted != req.size) ? 1u : 0u;
                    continue;
                }

                const uint64_t validEnd = range.address + static_cast<uint64_t>(rangeCompleted);
                const uint8_t* rangeBuf = scratch_.data() + range.scratchOffset;
                for (size_t k = 0; k < range.orderCount; ++k) {
                    const auto& req = logical_[order_[range.orderStart + k]];
                    ByteCount completed = 0u;
                    if (validEnd > req.address) {
                        const uint64_t avail64 = (std::min)(
                            static_cast<uint64_t>(req.size),
                            validEnd - req.address);
                        completed = static_cast<ByteCount>(avail64);
                        const size_t relOffset = static_cast<size_t>(req.address - range.address);
                        std::memcpy(req.dst, rangeBuf + relOffset, static_cast<size_t>(completed));
                    }
                    if (completed < req.size) {
                        std::memset(
                            static_cast<uint8_t*>(req.dst) + completed,
                            0,
                            static_cast<size_t>(req.size - completed));
                    }
                    if (req.callerOutput)
                        *req.callerOutput = completed;
                    ++stats.quality.requests;
                    stats.quality.requestedBytes += req.size;
                    stats.quality.completedBytes += completed;
                    stats.quality.incompleteRequests += (completed != req.size) ? 1u : 0u;
                }
            }
            return stats;
        }

        void Reset() noexcept
        {
            logical_.clear();
            order_.clear();
            ranges_.clear();
            if (scratch_.capacity() > size_t{1} * 1024u * 1024u) {
                std::vector<uint8_t>().swap(scratch_);
            }
        }

    private:
        std::vector<LogicalRequest> logical_;
        std::vector<size_t> order_;
        std::vector<PhysicalRange> ranges_;
        std::vector<uint8_t> scratch_;
    };
}
