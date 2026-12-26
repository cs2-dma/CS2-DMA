#pragma once

#include "app/UI/MenuShell/menu_metrics.h"

#include <string>
#include <cstdint>
#include <vector>

namespace overlay {
    struct FrameTiming {
        uint64_t timestampUs = 0;
        uint64_t frameUs = 0;
        uint64_t messagesUs = 0;
        uint64_t syncUs = 0;
        uint64_t drawUs = 0;
        uint64_t presentUs = 0;
        uint64_t pacingWaitUs = 0;
        uint64_t unaccountedUs = 0;
        uint64_t menuUs = 0;
        bool menuOpen = false;
    };

    struct FrameHistory {
        FrameTiming last;
        FrameTiming worst;
        FrameTiming lastSlow;
        uint64_t menuFirstFrameUs = 0;
        uint64_t framesRecorded = 0;
        uint64_t slowFrames = 0;
        uint64_t pacingTimeouts = 0;

        void Record(FrameTiming sample, bool pacingTimedOut) noexcept
        {
            const uint64_t accounted = sample.messagesUs + sample.syncUs + sample.drawUs +
                sample.presentUs + sample.pacingWaitUs;
            sample.unaccountedUs = sample.frameUs > accounted ? sample.frameUs - accounted : 0;
            if (sample.menuOpen && !last.menuOpen)
                menuFirstFrameUs = sample.menuUs;
            ++framesRecorded;
            last = sample;
            if (sample.frameUs > worst.frameUs)
                worst = sample;
            if (sample.frameUs > 50000u) {
                lastSlow = sample;
                ++slowFrames;
            }
            if (pacingTimedOut)
                ++pacingTimeouts;
        }
    };

    struct PerfStats {
        uint64_t frameUs = 0;
        uint64_t maxFrameUs = 0;
        uint64_t syncUs = 0;
        uint64_t drawUs = 0;
        uint64_t presentUs = 0;
        uint64_t pacingWaitUs = 0;
        uint64_t avgFrameUs = 0;
        uint64_t p50FrameUs = 0;
        uint64_t p95FrameUs = 0;
        uint64_t p99FrameUs = 0;
        uint64_t p95DrawUs = 0;
        uint64_t frameSamples10s = 0;
        uint64_t graphicsRecoveries = 0;
        int32_t graphicsLastError = 0;
        FrameHistory history;
        ui::metrics::Summary menu;
        uint64_t sampledAtUs = 0;
        bool visible = false;

        int64_t LastFrameAgeUs() const noexcept
        {
            if (history.framesRecorded == 0 || sampledAtUs < history.last.timestampUs)
                return -1;
            return static_cast<int64_t>(sampledAtUs - history.last.timestampUs);
        }
    };

    bool Create(int width, int height, std::string* outErrorMessage = nullptr);
    void Run();
    PerfStats GetPerfStats();
    void Destroy();
    std::vector<std::string> GetMonitorNames();
}
