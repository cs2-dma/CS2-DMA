#pragma once

#include "Features/ESP/Worker/hdr_histogram.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace ui::metrics
{
    inline constexpr std::array<std::string_view, 8> kTabs{
        "ESP", "Target", "Radar", "WEBRadar", "World", "Settings", "Profiles", "Input Device"
    };

    struct TabSummary {
        uint64_t visits = 0;
        uint64_t lastOpenUs = 0;
        uint64_t maxOpenUs = 0;
        uint64_t samples = 0;
        uint64_t p50Us = 0;
        uint64_t p95Us = 0;
        uint64_t p99Us = 0;
        uint64_t maxUs = 0;
    };

    struct Summary {
        std::array<TabSummary, kTabs.size()> tabs{};
        size_t current = kTabs.size();
    };

    class MenuHistory {
        struct Entry {
            uint64_t visits = 0;
            uint64_t lastOpenUs = 0;
            uint64_t maxOpenUs = 0;
            esp::telemetry::HdrHistogram<> steady;
        };
        std::array<Entry, kTabs.size()> tabs_{};
        size_t current_ = kTabs.size();

    public:
        void Close() noexcept { current_ = kTabs.size(); }

        void Record(std::string_view tab, uint64_t elapsedUs) noexcept
        {
            if (current_ < kTabs.size() && tab == kTabs[current_]) {
                tabs_[current_].steady.Record(elapsedUs);
                return;
            }
            const auto it = std::find(kTabs.begin(), kTabs.end(), tab);
            current_ = static_cast<size_t>(it - kTabs.begin());
            if (it == kTabs.end())
                return;
            auto& entry = tabs_[current_];
            ++entry.visits;
            entry.lastOpenUs = elapsedUs;
            entry.maxOpenUs = (std::max)(entry.maxOpenUs, elapsedUs);
        }

        Summary Read() const noexcept
        {
            Summary result;
            result.current = current_;
            for (size_t i = 0; i < tabs_.size(); ++i) {
                const auto& entry = tabs_[i];
                if (!entry.visits)
                    continue;
                const auto q = entry.steady.ComputeQuantiles();
                result.tabs[i] = {entry.visits, entry.lastOpenUs, entry.maxOpenUs,
                    entry.steady.Count(), q.p50, q.p95, q.p99, entry.steady.Max()};
            }
            return result;
        }
    };
}
