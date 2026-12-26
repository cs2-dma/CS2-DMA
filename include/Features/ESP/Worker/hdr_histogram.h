#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <limits>

namespace esp::telemetry
{
    // Lock-free-friendly, zero-allocation log-linear HDR latency histogram.
    // Provides exact 1-unit resolution for [0, 2 * 2^SubBits) and bounded
    // relative error <= 1 / 2^(SubBits + 1) (at bucket midpoint) across the
    // full dynamic range up to 2^(SubBits + MaxGroups - 1) - 1, plus an
    // overflow bucket tracked against the exact maximum value.
    template <unsigned SubBits = 5u, unsigned MaxGroups = 16u>
    class HdrHistogram
    {
    public:
        static_assert(SubBits >= 2u && SubBits <= 8u);
        static_assert(MaxGroups >= 2u && MaxGroups <= 24u);

        static constexpr size_t kSubBuckets = size_t{1} << SubBits;
        static constexpr size_t kOverflowBucket = static_cast<size_t>(MaxGroups) * kSubBuckets;
        static constexpr size_t kBucketCount = kOverflowBucket + 1u;

        void Reset() noexcept
        {
            buckets_.fill(0u);
            count_ = 0u;
            sum_ = 0u;
            minValue_ = (std::numeric_limits<uint64_t>::max)();
            maxValue_ = 0u;
        }

        static constexpr size_t BucketIndex(uint64_t value) noexcept
        {
            if (value < kSubBuckets)
                return static_cast<size_t>(value);
            const unsigned bitWidth = static_cast<unsigned>(std::bit_width(value));
            const unsigned shift = bitWidth - SubBits - 1u;
            const unsigned group = shift + 1u;
            if (group >= MaxGroups)
                return kOverflowBucket;
            const size_t subIdx = static_cast<size_t>((value >> shift) - kSubBuckets);
            return static_cast<size_t>(group) * kSubBuckets + subIdx;
        }

        static constexpr uint64_t BucketLow(size_t index) noexcept
        {
            if (index < kSubBuckets)
                return static_cast<uint64_t>(index);
            if (index >= kOverflowBucket)
                return static_cast<uint64_t>(kSubBuckets) << (MaxGroups - 1u);
            const unsigned group = static_cast<unsigned>(index / kSubBuckets);
            const size_t subIdx = index % kSubBuckets;
            const unsigned shift = group - 1u;
            return (static_cast<uint64_t>(kSubBuckets) + static_cast<uint64_t>(subIdx)) << shift;
        }

        static constexpr uint64_t BucketMid(size_t index) noexcept
        {
            if (index < kSubBuckets * 2u)
                return static_cast<uint64_t>(index);
            if (index >= kOverflowBucket)
                return static_cast<uint64_t>(kSubBuckets) << (MaxGroups - 1u);
            const unsigned group = static_cast<unsigned>(index / kSubBuckets);
            const size_t subIdx = index % kSubBuckets;
            const unsigned shift = group - 1u;
            const uint64_t low =
                (static_cast<uint64_t>(kSubBuckets) + static_cast<uint64_t>(subIdx)) << shift;
            return low + (uint64_t{1} << (shift - 1u));
        }

        void Record(uint64_t value) noexcept
        {
            const size_t idx = BucketIndex(value);
            if (buckets_[idx] < (std::numeric_limits<uint32_t>::max)())
                ++buckets_[idx];
            ++count_;
            sum_ += value;
            if (value < minValue_)
                minValue_ = value;
            if (value > maxValue_)
                maxValue_ = value;
        }

        void MergeFrom(const HdrHistogram& other) noexcept
        {
            if (other.count_ == 0u)
                return;
            for (size_t i = 0; i < kBucketCount; ++i)
                buckets_[i] += other.buckets_[i];
            count_ += other.count_;
            sum_ += other.sum_;
            if (other.minValue_ < minValue_)
                minValue_ = other.minValue_;
            if (other.maxValue_ > maxValue_)
                maxValue_ = other.maxValue_;
        }

        uint64_t Count() const noexcept { return count_; }
        uint64_t Sum() const noexcept { return sum_; }
        uint64_t Min() const noexcept { return count_ == 0u ? 0u : minValue_; }
        uint64_t Max() const noexcept { return count_ == 0u ? 0u : maxValue_; }
        uint64_t Mean() const noexcept { return count_ == 0u ? 0u : (sum_ / count_); }

        // Queries a single quantile in permille (e.g. 500 = p50, 950 = p95, 990 = p99, 999 = p99.9).
        uint64_t QuantilePermille(uint32_t permille) const noexcept
        {
            if (count_ == 0u)
                return 0u;
            if (permille == 0u)
                return minValue_;
            if (permille >= 1000u)
                return maxValue_;
            const uint64_t rank = (count_ * static_cast<uint64_t>(permille) + 999u) / 1000u;
            uint64_t cumulative = 0u;
            for (size_t i = 0; i < kBucketCount; ++i) {
                cumulative += buckets_[i];
                if (cumulative >= rank) {
                    const uint64_t estimate = (i >= kOverflowBucket) ? maxValue_ : BucketMid(i);
                    return std::clamp(estimate, minValue_, maxValue_);
                }
            }
            return maxValue_;
        }

        struct Quantiles
        {
            uint64_t p50 = 0u;
            uint64_t p95 = 0u;
            uint64_t p99 = 0u;
            uint64_t p999 = 0u;
        };

        // Computes p50, p95, p99, p99.9 in a single forward pass over buckets_.
        Quantiles ComputeQuantiles() const noexcept
        {
            Quantiles q{};
            if (count_ == 0u)
                return q;
            const uint64_t r50 = (std::max)(uint64_t{1}, (count_ * 500u + 999u) / 1000u);
            const uint64_t r95 = (std::max)(uint64_t{1}, (count_ * 950u + 999u) / 1000u);
            const uint64_t r99 = (std::max)(uint64_t{1}, (count_ * 990u + 999u) / 1000u);
            const uint64_t r999 = (std::max)(uint64_t{1}, (count_ * 999u + 999u) / 1000u);
            uint64_t cumulative = 0u;
            bool got50 = false, got95 = false, got99 = false;
            auto valueAt = [&](size_t idx) noexcept -> uint64_t {
                const uint64_t est = (idx >= kOverflowBucket) ? maxValue_ : BucketMid(idx);
                return std::clamp(est, minValue_, maxValue_);
            };
            for (size_t i = 0; i < kBucketCount; ++i) {
                const uint32_t c = buckets_[i];
                if (c == 0u)
                    continue;
                cumulative += c;
                if (!got50 && cumulative >= r50) {
                    q.p50 = valueAt(i);
                    got50 = true;
                }
                if (!got95 && cumulative >= r95) {
                    q.p95 = valueAt(i);
                    got95 = true;
                }
                if (!got99 && cumulative >= r99) {
                    q.p99 = valueAt(i);
                    got99 = true;
                }
                if (cumulative >= r999) {
                    q.p999 = valueAt(i);
                    break;
                }
            }
            return q;
        }

    private:
        std::array<uint32_t, kBucketCount> buckets_{};
        uint64_t count_ = 0u;
        uint64_t sum_ = 0u;
        uint64_t minValue_ = (std::numeric_limits<uint64_t>::max)();
        uint64_t maxValue_ = 0u;
    };

    // Compact summary of one pipeline stage over a sliding window.
    struct StageWindowLaneSummary
    {
        uint64_t activeCount = 0u;
        uint64_t sumUs = 0u;
        uint64_t avgActiveUs = 0u;
        uint64_t p50Us = 0u;
        uint64_t p95Us = 0u;
        uint64_t p99Us = 0u;
        uint64_t maxUs = 0u;
        uint32_t sharePermille = 0u; // Share of total pipeline cycle time (0..1000).
    };

    // Generic 10-second sliding latency window backed by 10x1s HDR histograms.
    // Smooth rollover without 10-second zero-drops and without sample count caps.
    template <unsigned SubBits = 5u, unsigned MaxGroups = 16u, size_t SliceCount = 10u>
    class RollingLatencyWindow
    {
    public:
        static constexpr size_t kSliceCount = SliceCount;
        static constexpr uint64_t kSliceDurationUs = 1000000u;

        struct Slice
        {
            uint64_t startUs = 0u;
            uint64_t over1ms = 0u;
            uint64_t overBudget = 0u;
            uint64_t over5ms = 0u;
            uint64_t over16ms = 0u;
            HdrHistogram<SubBits, MaxGroups> hist;
        };

        struct Summary
        {
            uint64_t windowStartUs = 0u;
            uint64_t samples = 0u;
            uint64_t sumUs = 0u;
            uint64_t avgUs = 0u;
            uint64_t p50Us = 0u;
            uint64_t p95Us = 0u;
            uint64_t p99Us = 0u;
            uint64_t p999Us = 0u;
            uint64_t peakUs = 0u;
            uint64_t over1ms = 0u;
            uint64_t overBudget = 0u;
            uint64_t over5ms = 0u;
            uint64_t over16ms = 0u;
        };

        void Reset(uint64_t nowUs) noexcept
        {
            for (auto& sl : slices_) {
                sl.startUs = 0u;
                sl.over1ms = sl.overBudget = sl.over5ms = sl.over16ms = 0u;
                sl.hist.Reset();
            }
            activeSlice_ = 0u;
            slices_[0].startUs = nowUs;
            windowStartUs_ = nowUs;
        }

        void Advance(uint64_t nowUs) noexcept
        {
            if (slices_[activeSlice_].startUs == 0u || nowUs < slices_[activeSlice_].startUs) {
                Reset(nowUs);
                return;
            }
            const uint64_t elapsed = nowUs - slices_[activeSlice_].startUs;
            if (elapsed < kSliceDurationUs)
                return;
            const uint64_t steps = elapsed / kSliceDurationUs;
            if (steps >= kSliceCount) {
                Reset(nowUs);
                return;
            }
            uint64_t sliceStart = slices_[activeSlice_].startUs;
            for (uint64_t s = 0u; s < steps; ++s) {
                sliceStart += kSliceDurationUs;
                activeSlice_ = (activeSlice_ + 1u) % kSliceCount;
                auto& sl = slices_[activeSlice_];
                sl.startUs = sliceStart;
                sl.over1ms = sl.overBudget = sl.over5ms = sl.over16ms = 0u;
                sl.hist.Reset();
            }
            windowStartUs_ = sliceStart;
            for (const auto& sl : slices_) {
                if (sl.startUs != 0u && sl.startUs < windowStartUs_)
                    windowStartUs_ = sl.startUs;
            }
        }

        void Record(uint64_t nowUs, uint64_t valueUs, uint64_t budgetUs = 0u) noexcept
        {
            Advance(nowUs);
            auto& sl = slices_[activeSlice_];
            sl.hist.Record(valueUs);
            if (valueUs > 1000u)
                ++sl.over1ms;
            if (budgetUs > 0u && valueUs > budgetUs)
                ++sl.overBudget;
            if (valueUs > 5000u)
                ++sl.over5ms;
            if (valueUs > 16667u)
                ++sl.over16ms;
        }

        Summary Summarize(uint64_t nowUs) noexcept
        {
            Advance(nowUs);
            Summary out{};
            out.windowStartUs = windowStartUs_;
            merged_.Reset();
            for (const auto& sl : slices_) {
                if (sl.startUs == 0u)
                    continue;
                out.over1ms += sl.over1ms;
                out.overBudget += sl.overBudget;
                out.over5ms += sl.over5ms;
                out.over16ms += sl.over16ms;
                merged_.MergeFrom(sl.hist);
            }
            out.samples = merged_.Count();
            out.sumUs = merged_.Sum();
            out.avgUs = merged_.Mean();
            out.peakUs = merged_.Max();
            if (out.samples > 0u) {
                const auto q = merged_.ComputeQuantiles();
                out.p50Us = q.p50;
                out.p95Us = q.p95;
                out.p99Us = q.p99;
                out.p999Us = q.p999;
            }
            return out;
        }

    private:
        std::array<Slice, kSliceCount> slices_{};
        size_t activeSlice_ = 0u;
        uint64_t windowStartUs_ = 0u;
        HdrHistogram<SubBits, MaxGroups> merged_{};
    };
}
