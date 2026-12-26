#pragma once

#include "Features/ESP/Worker/hdr_histogram.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>

namespace esp::worker
{
    // Engine activity, not local pawn existence, controls camera reads. Dead
    // players and spectators still need a camera; background menus do not.
    inline bool ShouldReadLiveCamera(bool hasClientBase, bool resolved,
        bool inGame, bool menu, bool recovering) noexcept
    {
        return hasClientBase && resolved && inGame && !menu && !recovering;
    }

    inline int DataWorkerTargetHz(bool recovering, bool hasBases,
        bool resolved, bool inGame, bool menu, int liveHz) noexcept
    {
        if (recovering) return 220;
        if (!hasBases) return 45;
        if (resolved && menu) return 90;
        if (resolved && inGame) return liveHz;
        return 180;
    }

    inline constexpr int kCameraIdlePollHz = 45;

    template <std::size_t N>
    struct CounterIntervalSample {
        std::array<uint64_t, N> counts = {};
        uint64_t durationUs = 0;
        uint64_t completedAtUs = 0;
        bool valid = false;
    };

    // Single-writer sampler of monotonic totals. The original totals are never
    // reset; a counter/clock reset invalidates just this interval.
    template <std::size_t N>
    class CounterInterval {
    public:
        bool Due(uint64_t nowUs) const noexcept
        {
            return !initialized_ || nowUs < baselineUs_ ||
                nowUs - baselineUs_ >= 1000000u;
        }

        CounterIntervalSample<N> Observe(
            const std::array<uint64_t, N>& totals, uint64_t nowUs) noexcept
        {
            if (!Due(nowUs)) return sample_;
            bool reset = !initialized_ || nowUs <= baselineUs_;
            for (std::size_t i = 0; i < N; ++i)
                reset = reset || totals[i] < baseline_[i];
            sample_ = {};
            if (!reset) {
                for (std::size_t i = 0; i < N; ++i)
                    sample_.counts[i] = totals[i] - baseline_[i];
                sample_.durationUs = nowUs - baselineUs_;
                sample_.completedAtUs = nowUs;
                sample_.valid = true;
            }
            baseline_ = totals;
            baselineUs_ = nowUs;
            initialized_ = true;
            return sample_;
        }

    private:
        std::array<uint64_t, N> baseline_ = {};
        CounterIntervalSample<N> sample_ = {};
        uint64_t baselineUs_ = 0;
        bool initialized_ = false;
    };

    inline constexpr uint64_t kCameraSnapshotFreshUs = 500000u;
    inline constexpr uint64_t kCameraSelfHealCooldownUs = 250000u;
    inline constexpr uint64_t kCameraStallCycleUs = 15000u;
    inline constexpr uint64_t kWorkerStallLogCooldownUs = 1000000u;
    inline constexpr uint64_t kWorkerRecentPeakWindowUs = 10000000u;
    inline constexpr uint64_t kSlowCycleSnapshotIntervalUs = 200000u;
    inline constexpr uint64_t kDataSupervisorIntervalUs = 20000u;
    inline constexpr uint32_t kCameraPersistentRecoveryMissMultiplier = 4u;
    inline constexpr uint64_t kLiveHistoryWindowUs = 15000000u;
    inline constexpr uint32_t kWorkerRestartInitialBackoffMs = 100u;
    inline constexpr uint32_t kWorkerRestartMaxBackoffMs = 2000u;

    inline constexpr std::array kSlowCycleLaneNames{
        "engine", "base", "players", "commit", "aux", "inventory", "bones",
        "world", "bomb", "enrichment", "refresh", "outside"};
    using DataCycleStages = std::array<uint64_t, kSlowCycleLaneNames.size()>;
    inline constexpr std::size_t kCycleRefreshLane = kSlowCycleLaneNames.size() - 2;
    inline constexpr std::size_t kCycleOutsideLane = kSlowCycleLaneNames.size() - 1;

    struct SlowCycleWindow {
        uint64_t startUs = 0;
        uint64_t sampledAtUs = 0;
        uint64_t count = 0;
        uint64_t worstUs = 0;
        DataCycleStages dominantCounts = {};
        DataCycleStages sumUs = {};
        DataCycleStages worst = {};

        void Observe(uint64_t elapsedUs, uint64_t budgetUs, DataCycleStages lanes) noexcept
        {
            if (elapsedUs <= budgetUs)
                return;
            uint64_t accounted = 0;
            for (std::size_t i = 0; i < kCycleOutsideLane; ++i)
                accounted += lanes[i];
            lanes[kCycleOutsideLane] = elapsedUs > accounted ? elapsedUs - accounted : 0u;
            std::size_t dominant = 0;
            for (std::size_t i = 0; i < lanes.size(); ++i) {
                sumUs[i] += lanes[i];
                if (lanes[i] > lanes[dominant])
                    dominant = i;
            }
            ++dominantCounts[dominant];
            ++count;
            if (elapsedUs > worstUs) {
                worstUs = elapsedUs;
                worst = lanes;
            }
        }
    };

    struct DisplayInterval {
        uint64_t scene = 0;
        bool live = false;
        uint64_t samples = 0;
        uint64_t totalUs = 0;
        DataCycleStages lanes{};

        void Record(uint64_t cycleUs, const DataCycleStages& stages) noexcept
        {
            ++samples;
            totalUs += cycleUs;
            for (std::size_t i = 0; i < lanes.size(); ++i)
                lanes[i] += stages[i];
        }

        [[nodiscard]] float Mean(uint64_t sumUs) const noexcept
        {
            return samples ? static_cast<float>(sumUs) / static_cast<float>(samples) : 0.0f;
        }
    };

    struct StageWindow {
        uint64_t startUs = 0;
        uint64_t sampledAtUs = 0;
        uint64_t samples = 0;
        uint64_t totalCycleUs = 0;
        std::array<esp::telemetry::StageWindowLaneSummary, kSlowCycleLaneNames.size()> lanes{};
        DisplayInterval display{};
    };

    // Smooth 10-second sliding telemetry window (10 x 1s sub-slices) backed
    // by O(1) log-linear HDR latency histograms (no sample-count cap, zero
    // sorting on worker threads, optional per-stage distribution tracking).
    class RollingCycleStats {
    public:
        static constexpr std::size_t kSliceCount = 10u;
        static constexpr uint64_t kSliceDurationUs = 1000000u;
        using CycleHistogram = esp::telemetry::HdrHistogram<5u, 16u>;
        using StageHistogram = esp::telemetry::HdrHistogram<4u, 15u>;

        struct Slice {
            uint64_t startUs = 0;
            uint64_t firstSampleUs = 0;
            uint64_t lastSampleUs = 0;
            uint64_t samples = 0;
            uint64_t overBudget = 0;
            uint64_t over5ms = 0;
            uint64_t over16ms = 0;
            uint64_t deadlineMisses = 0;
            uint64_t peakUs = 0;
            CycleHistogram cycleHist{};
            SlowCycleWindow slow{};
        };

        struct StageSlice {
            std::array<StageHistogram, kSlowCycleLaneNames.size()> hist{};
            std::array<uint64_t, kSlowCycleLaneNames.size()> sumUs{};
            uint64_t totalCycleUs = 0;
            uint64_t samples = 0;

            void Reset() noexcept
            {
                for (auto& h : hist)
                    h.Reset();
                sumUs.fill(0u);
                totalCycleUs = 0u;
                samples = 0u;
            }
        };

        struct Window {
            uint64_t windowStartUs = 0;
            uint64_t sampledAtUs = 0;
            uint64_t firstSampleUs = 0;
            uint64_t lastSampleUs = 0;
            uint64_t samples = 0;
            uint64_t overBudget = 0;
            uint64_t over5ms = 0;
            uint64_t over16ms = 0;
            uint64_t deadlineMisses = 0;
            uint64_t peakUs = 0;
            uint64_t avgUs = 0;
            uint64_t p50Us = 0;
            uint64_t p95Us = 0;
            uint64_t p99Us = 0;
            uint64_t p999Us = 0;

            uint64_t DurationUs() const noexcept
            {
                return sampledAtUs >= windowStartUs ? sampledAtUs - windowStartUs : 0;
            }

            double ObservedHz() const noexcept
            {
                return samples >= 2 && lastSampleUs > firstSampleUs
                    ? 1000000.0 * static_cast<double>(samples - 1) / static_cast<double>(lastSampleUs - firstSampleUs)
                    : 0.0;
            }
        };

        struct Summary : Window {
            SlowCycleWindow slow{};
            StageWindow stages{};
        };

        explicit RollingCycleStats(bool trackAllStages = false)
            : stageSlices_(trackAllStages
                ? std::make_unique<std::array<StageSlice, kSliceCount>>()
                : nullptr)
        {
        }

        void Reset(uint64_t nowUs) noexcept
        {
            for (auto& sl : slices_) {
                sl = {};
                sl.cycleHist.Reset();
            }
            if (stageSlices_) {
                for (auto& ssl : *stageSlices_)
                    ssl.Reset();
            }
            activeSlice_ = 0;
            slices_[0].startUs = nowUs;
            slices_[0].slow.startUs = nowUs;
            windowStartUs_ = nowUs;
        }

        void Advance(uint64_t nowUs) noexcept
        {
            if (slices_[activeSlice_].startUs == 0 || nowUs < slices_[activeSlice_].startUs) {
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
            for (uint64_t s = 0; s < steps; ++s) {
                sliceStart += kSliceDurationUs;
                activeSlice_ = (activeSlice_ + 1u) % kSliceCount;
                slices_[activeSlice_] = {};
                slices_[activeSlice_].cycleHist.Reset();
                slices_[activeSlice_].startUs = sliceStart;
                slices_[activeSlice_].slow.startUs = sliceStart;
                if (stageSlices_)
                    (*stageSlices_)[activeSlice_].Reset();
            }
            windowStartUs_ = sliceStart;
            for (const auto& sl : slices_) {
                if (sl.startUs != 0 && sl.startUs < windowStartUs_)
                    windowStartUs_ = sl.startUs;
            }
        }

        void Record(uint64_t nowUs, uint64_t cycleUs, uint64_t budgetUs,
            bool skippedDeadline, const DataCycleStages* stages = nullptr,
            uint32_t activeStageMask = 0xFFFFFFFFu) noexcept
        {
            Advance(nowUs);
            auto& sl = slices_[activeSlice_];
            if (!sl.samples) sl.firstSampleUs = nowUs;
            sl.lastSampleUs = nowUs;
            ++sl.samples;
            if (skippedDeadline) ++sl.deadlineMisses;
            if (cycleUs > sl.peakUs) sl.peakUs = cycleUs;
            sl.cycleHist.Record(cycleUs);
            if (cycleUs > budgetUs) {
                ++sl.overBudget;
                if (stages) sl.slow.Observe(cycleUs, budgetUs, *stages);
            }
            if (cycleUs > 5000u) ++sl.over5ms;
            if (cycleUs > 16667u) ++sl.over16ms;
            if (stageSlices_ && stages) {
                auto& ssl = (*stageSlices_)[activeSlice_];
                ++ssl.samples;
                ssl.totalCycleUs += cycleUs;
                uint64_t accounted = 0u;
                for (std::size_t i = 0; i < kCycleOutsideLane; ++i)
                    accounted += (*stages)[i];
                const uint64_t outsideUs = cycleUs > accounted ? (cycleUs - accounted) : 0u;
                for (std::size_t i = 0; i < kSlowCycleLaneNames.size(); ++i) {
                    const uint64_t laneUs = (i == kCycleOutsideLane) ? outsideUs : (*stages)[i];
                    ssl.sumUs[i] += laneUs;
                    if (((activeStageMask >> i) & 1u) != 0u)
                        ssl.hist[i].Record(laneUs);
                }
            }
        }

        Summary Summarize(uint64_t nowUs, bool includePercentiles, bool includeSlow,
            bool includeStageStats = false) noexcept
        {
            Advance(nowUs);
            Summary out{};
            out.windowStartUs = windowStartUs_;
            out.sampledAtUs = nowUs;
            out.slow.startUs = windowStartUs_;
            out.slow.sampledAtUs = nowUs;
            out.stages.startUs = windowStartUs_;
            out.stages.sampledAtUs = nowUs;
            if (includePercentiles)
                mergedCycleHist_.Reset();
            for (const auto& sl : slices_) {
                if (sl.startUs == 0) continue;
                if (sl.samples) {
                    if (!out.samples || sl.firstSampleUs < out.firstSampleUs) out.firstSampleUs = sl.firstSampleUs;
                    out.lastSampleUs = (std::max)(out.lastSampleUs, sl.lastSampleUs);
                }
                out.samples += sl.samples;
                out.overBudget += sl.overBudget;
                out.over5ms += sl.over5ms;
                out.over16ms += sl.over16ms;
                out.deadlineMisses += sl.deadlineMisses;
                if (sl.peakUs > out.peakUs) out.peakUs = sl.peakUs;
                if (includePercentiles)
                    mergedCycleHist_.MergeFrom(sl.cycleHist);
                if (includeSlow && sl.slow.count != 0) {
                    out.slow.count += sl.slow.count;
                    for (std::size_t i = 0; i < out.slow.dominantCounts.size(); ++i) {
                        out.slow.dominantCounts[i] += sl.slow.dominantCounts[i];
                        out.slow.sumUs[i] += sl.slow.sumUs[i];
                    }
                    if (sl.slow.worstUs > out.slow.worstUs) {
                        out.slow.worstUs = sl.slow.worstUs;
                        out.slow.worst = sl.slow.worst;
                    }
                }
            }
            if (includePercentiles && mergedCycleHist_.Count() > 0u) {
                out.avgUs = mergedCycleHist_.Mean();
                const auto q = mergedCycleHist_.ComputeQuantiles();
                out.p50Us = q.p50;
                out.p95Us = q.p95;
                out.p99Us = q.p99;
                out.p999Us = q.p999;
            }
            if (includeStageStats && stageSlices_) {
                uint64_t totalCycleUs = 0u;
                uint64_t stageSamples = 0u;
                for (std::size_t s = 0; s < kSliceCount; ++s) {
                    if (slices_[s].startUs == 0u) continue;
                    totalCycleUs += (*stageSlices_)[s].totalCycleUs;
                    stageSamples += (*stageSlices_)[s].samples;
                }
                out.stages.samples = stageSamples;
                out.stages.totalCycleUs = totalCycleUs;
                for (std::size_t lane = 0; lane < kSlowCycleLaneNames.size(); ++lane) {
                    mergedStageHist_.Reset();
                    uint64_t laneSumUs = 0u;
                    for (std::size_t s = 0; s < kSliceCount; ++s) {
                        if (slices_[s].startUs == 0u) continue;
                        laneSumUs += (*stageSlices_)[s].sumUs[lane];
                        mergedStageHist_.MergeFrom((*stageSlices_)[s].hist[lane]);
                    }
                    auto& dst = out.stages.lanes[lane];
                    dst.sumUs = laneSumUs;
                    dst.activeCount = mergedStageHist_.Count();
                    dst.avgActiveUs = mergedStageHist_.Mean();
                    dst.maxUs = mergedStageHist_.Max();
                    if (dst.activeCount > 0u) {
                        const auto q = mergedStageHist_.ComputeQuantiles();
                        dst.p50Us = q.p50;
                        dst.p95Us = q.p95;
                        dst.p99Us = q.p99;
                    }
                    dst.sharePermille = totalCycleUs > 0u
                        ? static_cast<uint32_t>((std::min)(uint64_t{1000u}, (laneSumUs * 1000u) / totalCycleUs))
                        : 0u;
                }
            }
            return out;
        }

    private:
        std::array<Slice, kSliceCount> slices_{};
        std::unique_ptr<std::array<StageSlice, kSliceCount>> stageSlices_;
        std::size_t activeSlice_ = 0;
        uint64_t windowStartUs_ = 0;
        CycleHistogram mergedCycleHist_{};
        StageHistogram mergedStageHist_{};
    };
    inline constexpr std::array<uint64_t, 21> kCycleLatencyUpperBoundsUs = {
        500u, 750u, 1000u, 1250u, 1500u, 2000u,
        2500u, 3334u, 4000u, 5000u, 6000u, 7000u, 8000u, 8334u,
        10000u, 12000u, 14000u, 16000u, 16667u, 33000u, 1000000u,
    };

    inline std::size_t LatencyBucketIndex(uint64_t durationUs) noexcept
    {
        for (std::size_t i = 0; i < kCycleLatencyUpperBoundsUs.size(); ++i) {
            if (durationUs <= kCycleLatencyUpperBoundsUs[i])
                return i;
        }
        return kCycleLatencyUpperBoundsUs.size() - 1u;
    }

    inline uint64_t LatencyPercentileUpperBound(
        const std::array<uint64_t, kCycleLatencyUpperBoundsUs.size()>& buckets,
        uint64_t sampleCount,
        uint32_t percentile) noexcept
    {
        if (sampleCount == 0)
            return 0;
        const uint64_t rank =
            (sampleCount * static_cast<uint64_t>(percentile) + 99u) / 100u;
        uint64_t cumulative = 0;
        for (std::size_t i = 0; i < buckets.size(); ++i) {
            cumulative += buckets[i];
            if (cumulative >= rank)
                return kCycleLatencyUpperBoundsUs[i];
        }
        return kCycleLatencyUpperBoundsUs.back();
    }

    inline bool IsWorkerCooldownElapsed(uint64_t lastUs, uint64_t nowUs, uint64_t cooldownUs)
    {
        return lastUs == 0 ||
               nowUs <= lastUs ||
               (nowUs - lastUs) >= cooldownUs;
    }

    inline bool IsRecentWorkerTimestamp(uint64_t lastUs, uint64_t nowUs, uint64_t windowUs)
    {
        return lastUs > 0 &&
               nowUs >= lastUs &&
               (nowUs - lastUs) <= windowUs;
    }

    inline bool IsCameraSampleFresh(uint64_t lastSuccessfulReadUs, uint64_t nowUs)
    {
        return IsRecentWorkerTimestamp(
            lastSuccessfulReadUs,
            nowUs,
            kCameraSnapshotFreshUs);
    }

    inline bool ShouldRunCameraSelfHeal(
        uint32_t consecutiveViewMisses,
        uint32_t recoveryMissThreshold,
        bool cameraRecoveryAllowed,
        uint64_t lastSelfHealUs,
        uint64_t nowUs)
    {
        return cameraRecoveryAllowed &&
               consecutiveViewMisses >= recoveryMissThreshold &&
               IsWorkerCooldownElapsed(lastSelfHealUs, nowUs, kCameraSelfHealCooldownUs);
    }

    inline bool ShouldRequestPersistentCameraRecovery(
        bool snapshotFresh,
        uint32_t consecutiveViewMisses,
        uint32_t recoveryMissThreshold)
    {
        return !snapshotFresh &&
               consecutiveViewMisses >= (recoveryMissThreshold * kCameraPersistentRecoveryMissMultiplier);
    }

    inline bool ShouldRequestCameraExceptionRecovery(
        bool engineInGame,
        bool sceneStable,
        bool snapshotFresh)
    {
        return engineInGame && sceneStable && !snapshotFresh;
    }

    inline bool ShouldLogWorkerStall(uint64_t cycleUs, uint64_t lastLogUs, uint64_t nowUs)
    {
        return cycleUs > kCameraStallCycleUs &&
               IsWorkerCooldownElapsed(lastLogUs, nowUs, kWorkerStallLogCooldownUs);
    }

    inline bool IsCameraPauseOrphaned(
        uint32_t pauseRequests,
        bool adminPauseActive,
        bool dmaRecovering)
    {
        return pauseRequests != 0u &&
               !adminPauseActive &&
               !dmaRecovering;
    }

    inline bool IsDataSupervisorDue(uint64_t lastRunUs, uint64_t nowUs)
    {
        return IsWorkerCooldownElapsed(
            lastRunUs,
            nowUs,
            kDataSupervisorIntervalUs);
    }

    inline uint32_t WorkerRestartBackoffMs(uint32_t consecutiveFailures)
    {
        uint32_t delayMs = kWorkerRestartInitialBackoffMs;
        for (uint32_t failure = 1u;
             failure < consecutiveFailures && delayMs < kWorkerRestartMaxBackoffMs;
             ++failure) {
            if (delayMs > (kWorkerRestartMaxBackoffMs / 2u))
                return kWorkerRestartMaxBackoffMs;
            delayMs *= 2u;
        }
        return delayMs;
    }

    template <typename TimePoint, typename Duration>
    inline bool IsWorkerScheduleSkipped(
        const TimePoint& previousSampleStart,
        const TimePoint& currentSampleStart,
        const Duration& interval)
    {
        // Call this with consecutive sample start times. A cycle that merely
        // exceeds its budget is represented by the over-budget counters; count
        // only a gap large enough to lose a complete sample opportunity.
        return previousSampleStart + interval + interval <= currentSampleStart;
    }

    template <typename TimePoint, typename Duration>
    inline TimePoint NextWorkerDeadline(
        const TimePoint& previousDeadline,
        const TimePoint& now,
        const Duration& interval)
    {
        const TimePoint scheduled = previousDeadline + interval;
        if (scheduled > now)
            return scheduled;

        // Preserve the fixed-rate cadence after a small overrun. Adding a full
        // interval here turns a 3.7 ms cycle into a ~7 ms loop. After a larger
        // stall, rebase at "now" so the worker does not run an unbounded burst
        // of catch-up iterations.
        return (now - scheduled) >= interval ? now : scheduled;
    }
}
