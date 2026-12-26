#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <mutex>

namespace esp::diagnostics
{
    // Process-lifetime counters. Subtract two snapshots from the same run.
    // Elapsed includes service, which includes the library call. All are wall times.
    enum class WorldPhase : std::size_t { Setup, Primary, Classification, Details, Markers, Count };
    inline constexpr std::size_t kWorldPhases = static_cast<std::size_t>(WorldPhase::Count);

    struct WorldPhaseTime {
        uint64_t elapsedUs = 0;
        uint64_t serviceUs = 0;
        uint64_t libraryUs = 0;
        uint64_t calls = 0;
    };

    struct WorldPass {
        std::array<WorldPhaseTime, kWorldPhases> phases{};
        uint64_t sinceUs = 0;
        std::size_t current = 0;

        void Step(WorldPhase next, uint64_t nowUs) noexcept
        {
            phases[current].elapsedUs += nowUs - sinceUs;
            current = static_cast<std::size_t>(next);
            sinceUs = nowUs;
        }

        void Service(uint64_t durationUs, uint64_t libraryUs) noexcept
        {
            phases[current].serviceUs += durationUs;
            phases[current].libraryUs += libraryUs;
            ++phases[current].calls;
        }
    };

    struct WorldTotals {
        std::array<WorldPhaseTime, kWorldPhases> phases{};
        uint64_t passes = 0;
        uint64_t cycles = 0;
        uint64_t committed = 0;

        void Add(const WorldPass& pass, uint64_t threadCycles, bool success) noexcept
        {
            ++passes;
            cycles += threadCycles;
            committed += success;
            for (std::size_t i = 0; i < kWorldPhases; ++i) {
                phases[i].elapsedUs += pass.phases[i].elapsedUs;
                phases[i].serviceUs += pass.phases[i].serviceUs;
                phases[i].libraryUs += pass.phases[i].libraryUs;
                phases[i].calls += pass.phases[i].calls;
            }
        }
    };

    struct WorldTimingSnapshot {
        WorldTotals regular, heavy, over4ms;
    };

    class WorldTiming {
    public:
        void Record(const WorldPass& pass, bool heavy, bool committed, uint64_t elapsedUs, uint64_t cycles)
        {
            std::lock_guard lock(mutex_);
            (heavy ? totals_.heavy : totals_.regular).Add(pass, cycles, committed);
            if (elapsedUs > 4000)
                totals_.over4ms.Add(pass, cycles, committed);
        }

        WorldTimingSnapshot Snapshot() const
        {
            std::lock_guard lock(mutex_);
            return totals_;
        }
    private:
        mutable std::mutex mutex_;
        WorldTimingSnapshot totals_;
    };

    inline WorldTiming worldTiming;
}
