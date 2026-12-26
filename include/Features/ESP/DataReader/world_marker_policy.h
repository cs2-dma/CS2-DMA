#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>

#include "app/Core/memory_address.h"

namespace esp::data
{
    inline constexpr int kMaxDroppedWeaponMarkers = 384;
    inline constexpr int kMaxUtilityEffectMarkers = 128;
    inline constexpr int kMaxProjectileMarkers = 64;
    inline constexpr int kMaxDroppedBombMarkers = 8;
    inline constexpr int kWorldMarkerScratchCapacity = kMaxDroppedWeaponMarkers +
        kMaxUtilityEffectMarkers + kMaxProjectileMarkers + kMaxDroppedBombMarkers;
    inline constexpr uint64_t kWorldMarkerReadGapHoldUs = 350000u;
    inline constexpr uint64_t kInfernoEmptyConfirmationUs = 60000u;

    template<class Vector, class ValidPosition>
    bool ResolveSmokeOrigin(const Vector& position, size_t positionBytes,
        uint8_t active, size_t activeBytes, uint8_t spawned, size_t spawnedBytes,
        Vector& output, ValidPosition validPosition)
    {
        if (positionBytes != sizeof(Vector) || !validPosition(position) ||
            !((activeBytes == sizeof(active) && active == 1u) ||
              (spawnedBytes == sizeof(spawned) && spawned == 1u)))
            return false;
        output = position;
        return true;
    }

    struct WorldVectorReadChunk {
        size_t first = 0;
        size_t count = 0;
    };

    template<class Vector, size_t N>
    std::array<WorldVectorReadChunk, 3> PlanWorldVectorReads(uintptr_t address) noexcept
    {
        static_assert(N <= 64 && sizeof(Vector) * N <= 4096);
        std::array<WorldVectorReadChunk, 3> chunks{};
        if (!app::memory_address::IsCanonicalUserPointer(address) ||
            address > app::memory_address::kMaximumUserAddress - sizeof(Vector) * N)
            return chunks;
        size_t first = 0, used = 0;
        while (first < N && used < chunks.size()) {
            const auto current = address + sizeof(Vector) * first;
            const auto pageCount = (4096u - (current & 4095u)) / sizeof(Vector);
            const auto count = (std::min)(N - first, (std::max)(size_t{1}, pageCount));
            chunks[used++] = {first, count};
            first += count;
        }
        return chunks;
    }

    template<class Vector, size_t N, class ValidPosition>
    bool ResolveInfernoSampledOrigin(const Vector (&points)[N], uint64_t validSamples,
        int fireCount, bool countComplete, Vector& output, ValidPosition validPosition)
    {
        static_assert(N <= 64);
        if (!countComplete || fireCount <= 0 || fireCount > static_cast<int>(N))
            return false;
        for (int i = 0; i < fireCount; ++i) {
            if ((validSamples & (uint64_t{1} << i)) != 0 && validPosition(points[i])) {
                output = points[i];
                return true;
            }
        }
        return false;
    }

    template<size_t N>
    bool ReadInfernoBurningMask(const uint8_t (&burning)[N], size_t completedBytes,
        uint64_t& mask) noexcept
    {
        static_assert(N > 0 && N <= 64);
        mask = 0;
        if (completedBytes != sizeof(burning)) return false;
        for (size_t i = 0; i < N; ++i) {
            if (burning[i] > 1u) { mask = 0; return false; }
            if (burning[i] != 0u) mask |= uint64_t{1} << i;
        }
        return true;
    }

    template<size_t N>
    bool ReadSampledInfernoBurningMask(const uint8_t (&burning)[N], uint64_t validSamples,
        uint64_t& mask) noexcept
    {
        static_assert(N > 0 && N <= 64);
        mask = 0;
        for (size_t i = 0; i < N; ++i) {
            const uint64_t bit = uint64_t{1} << i;
            if ((validSamples & bit) == 0 || burning[i] == 0)
                continue;
            if (burning[i] > 1u) {
                mask = 0;
                return false;
            }
            mask |= bit;
        }
        const uint64_t expected = UINT64_MAX >> (64u - N);
        return mask != 0 || validSamples == expected;
    }

    template<typename ByteCount>
    uint64_t CompleteWorldSampleMask(const std::array<WorldVectorReadChunk, 3>& chunks,
        const ByteCount (&bytes)[3], size_t elementSize) noexcept
    {
        uint64_t valid = 0;
        for (size_t c = 0; c < chunks.size(); ++c) {
            const auto chunk = chunks[c];
            if (bytes[c] != chunk.count * elementSize)
                continue;
            for (size_t i = 0; i < chunk.count; ++i)
                valid |= uint64_t{1} << (chunk.first + i);
        }
        return valid;
    }

    template<class Vector, size_t N, class ValidPosition>
    bool ResolveInfernoOrigin(const Vector (&points)[N], size_t bytes,
        int fireCount, bool countComplete, Vector& output, ValidPosition validPosition)
    {
        const auto available = (std::min)(N, bytes / sizeof(Vector));
        const auto mask = available == 64 ? UINT64_MAX : (uint64_t{1} << available) - 1;
        return ResolveInfernoSampledOrigin(points, mask, fireCount, countComplete, output, validPosition);
    }

    inline bool ShouldCountWorldPositionReadMiss(bool readAttempted,
        bool readComplete, bool positionValid) noexcept
    {
        return readAttempted && (!readComplete || !positionValid);
    }

    inline bool IsWorldMarkerSourceFresh(uint64_t sampleUs, uint64_t nowUs) noexcept
    {
        return sampleUs != 0 && nowUs >= sampleUs &&
            nowUs - sampleUs <= kWorldMarkerReadGapHoldUs;
    }

    inline bool IsWorldMarkerLifetimeValid(bool valid, uint64_t sourceUs,
        uint64_t expiresUs, uint64_t nowUs) noexcept
    {
        if (!valid || sourceUs == 0 || sourceUs > nowUs)
            return false;
        return expiresUs != 0 ? expiresUs > nowUs : IsWorldMarkerSourceFresh(sourceUs, nowUs);
    }

    inline bool ShouldProcessDroppedItem(bool heavyCadence, bool discoveryShardActive,
                                        bool previouslyTracked) noexcept
    {
        return previouslyTracked || !heavyCadence || discoveryShardActive;
    }

    inline int ClampWorldMarkerCount(int count, size_t capacity) noexcept
    {
        return count <= 0 ? 0 : static_cast<int>(
            (std::min)(static_cast<size_t>(count), capacity));
    }

    // Stable, allocation-free priority selection. Source capacity and published
    // capacity are independent; never expose a count larger than the destination.
    template <typename Marker, size_t N, typename Priority>
    int PublishBoundedWorldMarkers(
        const Marker* source, size_t sourceCapacity, int sourceCount,
        Marker (&destination)[N], uint64_t nowUs, Priority priority)
    {
        int written = 0;
        const int available = source ? ClampWorldMarkerCount(sourceCount, sourceCapacity) : 0;
        for (int tier = 0; tier < 4 && written < static_cast<int>(N); ++tier) {
            for (int i = 0; i < available && written < static_cast<int>(N); ++i) {
                const auto& marker = source[i];
                if (priority(marker) != tier || !IsWorldMarkerLifetimeValid(
                        marker.valid, marker.sourceSampleUs, marker.expiresUs, nowUs))
                    continue;
                destination[written++] = marker;
            }
        }
        for (size_t i = static_cast<size_t>(written); i < N; ++i)
            destination[i] = {};
        return written;
    }

    enum class WorldMarkerDomain : uint8_t
    {
        DroppedItem,
        DroppedBomb,
        ActiveUtility,
    };

    inline bool ShouldPreserveWorldMarker(
        WorldMarkerDomain domain,
        bool bombRefreshDue,
        bool droppedItemsRefreshDue,
        bool activeUtilityRefreshDue) noexcept
    {
        switch (domain) {
        case WorldMarkerDomain::DroppedItem:
            return !droppedItemsRefreshDue;
        case WorldMarkerDomain::DroppedBomb:
            return !droppedItemsRefreshDue && !bombRefreshDue;
        case WorldMarkerDomain::ActiveUtility:
            return !activeUtilityRefreshDue;
        }
        return false;
    }

    inline bool ShouldHoldWorldMarkerOnReadGap(
        uintptr_t sourceEntity, bool slotRequested, bool entityReadComplete,
        uintptr_t currentEntity, bool detailsComplete,
        uint64_t sourceSampleUs, uint64_t nowUs) noexcept
    {
        if (sourceEntity == 0 || !IsWorldMarkerSourceFresh(sourceSampleUs, nowUs))
            return false;
        if (slotRequested && entityReadComplete) {
            if (currentEntity != sourceEntity)
                return false; // Includes an authoritative null/deleted entity.
            if (detailsComplete)
                return false; // Current processing owns the result, including termination.
        }
        return true;
    }

    inline constexpr float kUtilityRemainingMaxSec = 60.0f;
    inline constexpr float kUtilityTickSkewToleranceSec = 2.0f;
    inline constexpr float kSmokeDurationSec = 18.0f;
    inline constexpr float kMolotovDurationSec = 7.0f;
    inline float ResolveInfernoDuration(float lifetime, bool available) noexcept
    {
        return available && std::isfinite(lifetime) && lifetime >= 0.5f && lifetime <= 30.0f
            ? lifetime : kMolotovDurationSec;
    }

    inline bool HasSmokeActivation(bool activeAvailable, uint8_t active,
        bool spawnedAvailable, uint8_t spawned) noexcept
    {
        // Volume receipt and a stationary projectile do not prove detonation.
        return (activeAvailable && active == 1u) ||
            (spawnedAvailable && spawned == 1u);
    }
    inline constexpr float kDecoyDurationSec = 15.0f;
    inline constexpr float kExplosiveDurationSec = 0.1f;
    inline constexpr uint64_t kSmokeFallbackUs = 18000000u;
    inline constexpr uint64_t kMolotovFallbackUs = 7000000u;
    inline constexpr uint64_t kDecoyFallbackUs = 15000000u;
    inline constexpr uint64_t kExplosiveFallbackUs = 100000u;
    inline constexpr uint64_t kProjectileMarkerHoldUs = 300000u;
    inline constexpr uint64_t kUtilityStationaryMinUs = 40000u;
    inline constexpr uint64_t kUtilityStationaryMaxSampleGapUs = 350000u;
    inline constexpr uint8_t kUtilityStationaryMinSamples = 2u;
    inline constexpr uint64_t kUtilityFieldHoldUs = 350000u;

    inline bool IsUtilityTickSample(int value) noexcept { return value >= 0 && value < 20000000; }
    inline bool IsUtilityFlagSample(uint8_t value) noexcept { return value <= 1; }
    inline bool IsInfernoCountSample(int value) noexcept { return value >= 0 && value <= 64; }
    inline bool IsInfernoLifetimeSample(float value) noexcept {
        return std::isfinite(value) && value >= 0 && value <= 30;
    }

    enum class UtilityField : size_t {
        SmokeTick, SmokeActive, SmokeVolume, SmokeSpawned,
        InfernoTick, InfernoLife, InfernoFireCount, InfernoPostEffect,
        DecoyTick, DecoyClientTick, ExplodeTick, Velocity, InfernoEmptySince, InfernoBurningSeen, Count
    };
    using UtilityFieldTimes = std::array<uint64_t, static_cast<size_t>(UtilityField::Count)>;

    inline bool UpdateUtilityFieldFreshness(
        UtilityFieldTimes& times, UtilityField field, bool complete,
        uint64_t nowUs) noexcept
    {
        auto& stamp = times[static_cast<size_t>(field)];
        if (complete)
            stamp = nowUs;
        return stamp != 0 && nowUs >= stamp && nowUs - stamp <= kUtilityFieldHoldUs;
    }

    enum class UtilityTimerSource : uint8_t
    {
        None = 0,
        GameTick,
        EffectState,
        StationaryFallback,
    };

    struct UtilityTimerDecision
    {
        bool active = false;
        bool terminal = false;
        float remainingSec = -1.0f;
        uint64_t fallbackStartUs = 0;
        UtilityTimerSource source = UtilityTimerSource::None;
    };

    inline bool IsUtilityRemainingUnknown(float remainingSec)
    {
        return !std::isfinite(remainingSec) ||
               remainingSec < 0.0f ||
               remainingSec > kUtilityRemainingMaxSec;
    }

    inline float ClampUtilityRemainingSeconds(float remainingSec)
    {
        if (!std::isfinite(remainingSec))
            return -1.0f;
        if (remainingSec < 0.0f)
            return 0.0f;
        if (remainingSec > kUtilityRemainingMaxSec)
            return -1.0f;
        return remainingSec;
    }

    inline float CalculateUtilityRemainingFromTick(
        int tickStart,
        float durationSec,
        float intervalPerTick,
        float currentGameTime)
    {
        if (intervalPerTick <= 0.0f ||
            !std::isfinite(intervalPerTick) || !std::isfinite(durationSec) ||
            !std::isfinite(currentGameTime) ||
            tickStart <= 0 ||
            durationSec <= 0.0f ||
            currentGameTime <= 0.0f) {
            return -1.0f;
        }

        const float startSec = static_cast<float>(tickStart) * intervalPerTick;
        const float elapsedSec = currentGameTime - startSec;
        if (elapsedSec < -kUtilityTickSkewToleranceSec ||
            elapsedSec > durationSec + kUtilityTickSkewToleranceSec) {
            return -1.0f;
        }

        return ClampUtilityRemainingSeconds(durationSec - elapsedSec);
    }

    inline bool IsUtilityTickExpired(
        int tickStart,
        float durationSec,
        float intervalPerTick,
        float currentGameTime) noexcept
    {
        if (!std::isfinite(intervalPerTick) || !std::isfinite(durationSec) ||
            !std::isfinite(currentGameTime) || intervalPerTick <= 0.0f ||
            tickStart <= 0 ||
            durationSec <= 0.0f ||
            currentGameTime <= 0.0f) {
            return false;
        }
        const float startSec = static_cast<float>(tickStart) * intervalPerTick;
        return currentGameTime >= startSec &&
               (currentGameTime - startSec) >= durationSec;
    }

    inline bool ConfirmInfernoExtinguished(uint64_t& emptySinceUs, bool maskKnown,
        bool stillBurning, uint64_t nowUs) noexcept
    {
        if (!maskKnown || stillBurning || nowUs == 0) {
            emptySinceUs = 0;
            return false;
        }
        if (emptySinceUs == 0 || emptySinceUs > nowUs)
            emptySinceUs = nowUs;
        return nowUs - emptySinceUs >= kInfernoEmptyConfirmationUs;
    }

    inline uint64_t UpdateUtilityMarkerDeadline(
        bool signal, bool terminal, float remainingSec, uint64_t nowUs,
        uint64_t fallbackDurationUs, uint64_t& deadlineUs,
        UtilityTimerSource = UtilityTimerSource::None) noexcept
    {
        if (terminal) {
            deadlineUs = nowUs; // Keep an expired tombstone: no fallback re-arming.
            return 0;
        }
        if (signal && !IsUtilityRemainingUnknown(remainingSec)) {
            const auto duration = static_cast<uint64_t>((std::max)(0.0f, remainingSec) * 1000000.0f);
            const auto candidate = nowUs > UINT64_MAX - duration ? UINT64_MAX : nowUs + duration;
            if (deadlineUs == 0 || candidate < deadlineUs)
                deadlineUs = candidate;
        } else if (signal && deadlineUs == 0) {
            deadlineUs = nowUs > UINT64_MAX - fallbackDurationUs ? UINT64_MAX : nowUs + fallbackDurationUs;
        }
        // A read miss keeps the last deadline, never a newly invented full duration.
        return deadlineUs > nowUs ? deadlineUs : 0;
    }

    inline bool UpdateUtilityStationaryEvidence(
        bool positionFresh,
        bool positionUnchanged,
        uint64_t nowUs,
        uint64_t& lastSampleUs,
        uint64_t& stationarySinceUs,
        uint8_t& stationarySamples) noexcept
    {
        if (!positionFresh || nowUs == 0u) {
            return lastSampleUs != 0u &&
                   nowUs >= lastSampleUs &&
                   (nowUs - lastSampleUs) <= kUtilityStationaryMaxSampleGapUs &&
                   stationarySinceUs != 0u &&
                   stationarySamples >= kUtilityStationaryMinSamples &&
                   nowUs >= stationarySinceUs &&
                   (nowUs - stationarySinceUs) >= kUtilityStationaryMinUs;
        }

        const bool discontinuity =
            lastSampleUs == 0u ||
            nowUs < lastSampleUs ||
            (nowUs - lastSampleUs) > kUtilityStationaryMaxSampleGapUs;
        if (discontinuity || !positionUnchanged) {
            lastSampleUs = nowUs;
            stationarySinceUs = nowUs;
            stationarySamples = 1u;
            return false;
        }

        lastSampleUs = nowUs;
        if (stationarySamples < UINT8_MAX)
            ++stationarySamples;
        return stationarySinceUs != 0u &&
               stationarySamples >= kUtilityStationaryMinSamples &&
               nowUs >= stationarySinceUs &&
               (nowUs - stationarySinceUs) >= kUtilityStationaryMinUs;
    }

    inline UtilityTimerDecision ResolveUtilityTimer(
        bool identityConfirmed,
        bool explicitTerminal,
        bool tickRemainingKnown,
        float tickRemainingSec,
        bool effectActive,
        bool allowStationaryFallback,
        bool stationaryConfirmed,
        uint64_t stationarySinceUs,
        uint64_t nowUs,
        float durationSec) noexcept
    {
        UtilityTimerDecision result{};
        if (!identityConfirmed)
            return result;
        if (explicitTerminal) {
            result.terminal = true;
            return result;
        }
        if (tickRemainingKnown && !IsUtilityRemainingUnknown(tickRemainingSec)) {
            const float remaining = ClampUtilityRemainingSeconds(tickRemainingSec);
            if (remaining <= 0.0f) {
                result.terminal = true;
                return result;
            }
            result.active = true;
            result.remainingSec = remaining;
            result.source = UtilityTimerSource::GameTick;
            return result;
        }
        if (effectActive) {
            result.active = true;
            result.source = UtilityTimerSource::EffectState;
            return result;
        }
        if (!allowStationaryFallback ||
            !stationaryConfirmed ||
            stationarySinceUs == 0u ||
            nowUs < stationarySinceUs ||
            durationSec <= 0.0f) {
            return result;
        }

        const float elapsedSec =
            static_cast<float>(nowUs - stationarySinceUs) / 1000000.0f;
        const float remaining = durationSec - elapsedSec;
        if (remaining <= 0.0f) {
            result.terminal = true;
            return result;
        }
        result.active = true;
        result.remainingSec = remaining;
        result.fallbackStartUs = stationarySinceUs;
        result.source = UtilityTimerSource::StationaryFallback;
        return result;
    }
}
