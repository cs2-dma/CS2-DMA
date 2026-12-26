#pragma once

#include <cstdint>
#include <cstddef>
#include <atomic>
#include <mutex>
#include <shared_mutex>

namespace esp::state
{
    inline constexpr int kSnapshotRingSlotCount = 8;
    inline constexpr uint64_t kPresentationReadGapHoldUs = 100000u;

    enum class FrameReadResult : uint8_t { Read, Busy, Unavailable };

#pragma warning(push)
#pragma warning(disable: 4324)
    template<typename T>
    struct alignas(64) AtomicSlot {
        static constexpr uint32_t kWriterBit = 0x80000000u;
        std::atomic<uint32_t> state{0};
        T data{};
    };
#pragma warning(pop)

    template<typename T>
    class SnapshotLease {
    public:
        SnapshotLease() noexcept = default;
        explicit SnapshotLease(AtomicSlot<T>* slot) noexcept : slot_(slot) {}
        ~SnapshotLease() { Reset(); }

        SnapshotLease(const SnapshotLease&) = delete;
        SnapshotLease& operator=(const SnapshotLease&) = delete;

        SnapshotLease(SnapshotLease&& other) noexcept : slot_(other.slot_) {
            other.slot_ = nullptr;
        }

        SnapshotLease& operator=(SnapshotLease&& other) noexcept {
            if (this != &other) {
                Reset();
                slot_ = other.slot_;
                other.slot_ = nullptr;
            }
            return *this;
        }

        void Reset() noexcept {
            if (slot_) {
                slot_->state.fetch_sub(1u, std::memory_order_release);
                slot_ = nullptr;
            }
        }

        explicit operator bool() const noexcept { return slot_ != nullptr; }
        const T* Get() const noexcept { return slot_ ? &slot_->data : nullptr; }
        const T& operator*() const noexcept { return slot_->data; }
        const T* operator->() const noexcept { return &slot_->data; }

    private:
        AtomicSlot<T>* slot_ = nullptr;
    };

    template<typename T, std::size_t N>
    SnapshotLease<T> TryAcquirePublishedLease(
        AtomicSlot<T> (&slots)[N],
        const std::atomic<int>& published) noexcept
    {
        for (std::size_t attempt = 0; attempt < N * 4u; ++attempt) {
            const int index = published.load(std::memory_order_acquire);
            if (index < 0 || index >= static_cast<int>(N))
                return {};
            auto& slot = slots[index];
            uint32_t s = slot.state.load(std::memory_order_acquire);
            while ((s & AtomicSlot<T>::kWriterBit) == 0u) {
                if (slot.state.compare_exchange_weak(
                        s, s + 1u,
                        std::memory_order_acquire,
                        std::memory_order_relaxed)) {
                    if (published.load(std::memory_order_acquire) == index)
                        return SnapshotLease<T>(&slot);
                    slot.state.fetch_sub(1u, std::memory_order_release);
                    break;
                }
            }
        }
        return {};
    }

    template<typename T, std::size_t N, typename Consumer>
    FrameReadResult ReadPublishedAtomicSlot(
        AtomicSlot<T> (&slots)[N],
        const std::atomic<int>& published,
        Consumer&& consume)
    {
        const int initialIndex = published.load(std::memory_order_acquire);
        if (initialIndex < 0 || initialIndex >= static_cast<int>(N))
            return FrameReadResult::Unavailable;
        auto lease = TryAcquirePublishedLease(slots, published);
        if (!lease) {
            const int finalIndex = published.load(std::memory_order_acquire);
            if (finalIndex < 0 || finalIndex >= static_cast<int>(N))
                return FrameReadResult::Unavailable;
            return FrameReadResult::Busy;
        }
        consume(*lease);
        return FrameReadResult::Read;
    }

    template<typename T, std::size_t N, typename WriteFn>
    bool TryPublishAtomicSlot(
        AtomicSlot<T> (&slots)[N],
        std::atomic<int>& published,
        int& nextWriteIndex,
        WriteFn&& writeFrame)
    {
        const int currentPublished = published.load(std::memory_order_acquire);
        for (int offset = 0; offset < static_cast<int>(N); ++offset) {
            const int candidate =
                ((nextWriteIndex + offset) % static_cast<int>(N) + static_cast<int>(N)) %
                static_cast<int>(N);
            if (candidate == currentPublished)
                continue;

            uint32_t expected = 0u;
            if (!slots[candidate].state.compare_exchange_strong(
                    expected,
                    AtomicSlot<T>::kWriterBit,
                    std::memory_order_acquire,
                    std::memory_order_relaxed)) {
                continue;
            }

            struct WriterGuard {
                std::atomic<uint32_t>* state = nullptr;
                ~WriterGuard() {
                    if (state)
                        state->store(0u, std::memory_order_release);
                }
            } guard{ &slots[candidate].state };

            writeFrame(slots[candidate].data);

            // Release writer ownership BEFORE publishing index so lock-free readers
            // immediately observe state == 0 on the newly published slot.
            guard.state->store(0u, std::memory_order_release);
            guard.state = nullptr;
            published.store(candidate, std::memory_order_release);
            nextWriteIndex = (candidate + 1) % static_cast<int>(N);
            return true;
        }
        return false;
    }

    template<typename Slot, std::size_t N, typename Consumer>
    FrameReadResult ReadPublishedSlot(Slot (&slots)[N], const std::atomic<int>& published,
        Consumer&& consume)
    {
        for (std::size_t attempt = 0; attempt < N; ++attempt) {
            const int index = published.load(std::memory_order_acquire);
            if (index < 0 || index >= static_cast<int>(N))
                return FrameReadResult::Unavailable;
            std::shared_lock lock(slots[index].mutex, std::try_to_lock);
            if (!lock.owns_lock() || published.load(std::memory_order_acquire) != index)
                continue;
            consume(slots[index].data);
            return FrameReadResult::Read;
        }
        return FrameReadResult::Busy;
    }

    inline bool IsSceneSnapshotFresh(uint64_t snapshotScene, uint64_t currentScene,
        uint64_t captureUs, uint64_t nowUs, uint64_t maxAgeUs = 500000u) noexcept
    {
        return snapshotScene == currentScene && captureUs > 0 && nowUs >= captureUs &&
            nowUs - captureUs <= maxAgeUs;
    }

    inline int NormalizeSnapshotSlotIndex(int idx, int slotCount = kSnapshotRingSlotCount)
    {
        if (slotCount <= 0)
            return 0;
        idx %= slotCount;
        if (idx < 0)
            idx += slotCount;
        return idx;
    }

    inline bool IsSnapshotSlotIndexValid(int idx, int slotCount = kSnapshotRingSlotCount)
    {
        return idx >= 0 && idx < slotCount;
    }

    inline int AdvanceSnapshotWriteCursor(
        int usedIdx,
        int publishedIdx,
        int slotCount = kSnapshotRingSlotCount)
    {
        if (slotCount < 2)
            return 0;

        int nextIdx = NormalizeSnapshotSlotIndex(usedIdx + 1, slotCount);
        publishedIdx = NormalizeSnapshotSlotIndex(publishedIdx, slotCount);
        if (nextIdx == publishedIdx)
            nextIdx = NormalizeSnapshotSlotIndex(nextIdx + 1, slotCount);
        return nextIdx;
    }

    inline bool ShouldApplyPlayerVisibilityFrame(
        uint64_t frameSceneSerial,
        uint64_t snapshotSceneSerial,
        uint64_t frameCaptureUs,
        uint64_t snapshotCaptureUs,
        uint64_t nowUs,
        uint64_t maxAgeUs = 100000u)
    {
        return frameSceneSerial == snapshotSceneSerial &&
               frameCaptureUs >= snapshotCaptureUs &&
               frameCaptureUs > 0 &&
               nowUs >= frameCaptureUs &&
               (nowUs - frameCaptureUs) <= maxAgeUs;
    }

    inline bool ShouldApplyCameraLocalPosition(
        uint64_t frameSceneSerial,
        uint64_t snapshotSceneSerial,
        uintptr_t positionPawn,
        uintptr_t snapshotPawn,
        bool positionValid,
        uint64_t positionUpdatedUs,
        uint64_t nowUs,
        uint64_t maxAgeUs)
    {
        return frameSceneSerial == snapshotSceneSerial &&
               positionPawn != 0 && positionPawn == snapshotPawn &&
               positionValid && positionUpdatedUs > 0 &&
               nowUs >= positionUpdatedUs &&
               nowUs - positionUpdatedUs <= maxAgeUs;
    }
}
