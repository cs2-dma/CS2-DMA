#pragma once

#include "Features/Target/target.h"
#include "Features/WebRadar/webradar.h"

#include <functional>
#include <string>
#include <string_view>

namespace webradar::diagnostics
{
    using TargetStatusProvider = std::function<target::RuntimeStatus()>;

    // Registers an optional target::GetRuntimeStatus provider so diagnostics
    // can report target/aim/trigger telemetry without coupling WebRadar tests
    // to Target runtime compilation units.
    void SetTargetStatusProvider(TargetStatusProvider provider);

    // Builds the full /api/diagnostics JSON payload. Backward-compatible with
    // all original top-level fields while adding HDR quantiles, per-stage
    // rolling distributions, DMA scatter/coalescing stats, camera/overlay
    // quantiles, subsystem health, WebRadar stats, and target status.
    std::string BuildDiagnosticsJson(const RuntimeStats& webStats, bool pretty = false);

    // Self-contained offline dark-mode HTML dashboard served at /diagnostics.
    std::string_view DashboardHtml() noexcept;
}
