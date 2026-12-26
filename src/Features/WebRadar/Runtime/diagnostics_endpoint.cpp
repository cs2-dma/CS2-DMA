#include "Features/WebRadar/diagnostics_endpoint.h"

#include "Features/ESP/esp.h"
#include "Features/ESP/Diagnostics/world_timing.h"
#include "Features/ESP/esp_renderer.h"
#include "Features/ESP/Recovery/dma_cache_profile.h"
#include "Features/ESP/Worker/worker_policy.h"
#include "app/Config/config.h"
#include "app/Core/build_info.h"
#include "app/Localization/localization.h"
#include "Game/Offsets/runtime_offsets.h"

#include <json/json.hpp>

#include <algorithm>
#include <cmath>
#include <mutex>
#include <utility>

namespace webradar::diagnostics
{
    namespace
    {
        std::mutex s_targetProviderMutex;
        TargetStatusProvider s_targetProvider;

        nlohmann::json WorldTimingJson()
        {
            const auto snapshot = esp::diagnostics::worldTiming.Snapshot();
            const auto group = [](const esp::diagnostics::WorldTotals& totals) {
                constexpr const char* names[] = {"setup", "primary", "classification", "details", "markers"};
                static_assert(std::size(names) == esp::diagnostics::kWorldPhases);
                nlohmann::json data = {{"passes", totals.passes}, {"committed", totals.committed},
                    {"thread_cycles", totals.cycles}};
                for (std::size_t i = 0; i < std::size(names); ++i) {
                    const auto& phase = totals.phases[i];
                    data[names[i]] = {{"elapsed_us", phase.elapsedUs},
                        {"service_us", phase.serviceUs}, {"library_us", phase.libraryUs},
                        {"calls", phase.calls}};
                }
                return data;
            };
            return {{"regular", group(snapshot.regular)}, {"heavy", group(snapshot.heavy)},
                {"over_4ms", group(snapshot.over4ms)}};
        }

        const char* SubsystemStateName(esp::SubsystemHealthState state) noexcept
        {
            switch (state) {
            case esp::SubsystemHealthState::Healthy: return "healthy";
            case esp::SubsystemHealthState::Degraded: return "degraded";
            case esp::SubsystemHealthState::Failed: return "failed";
            case esp::SubsystemHealthState::Unknown:
            default: return "unknown";
            }
        }

        const char* WarmupStateName(esp::SceneWarmupState state) noexcept
        {
            switch (state) {
            case esp::SceneWarmupState::ColdAttach: return "cold_attach";
            case esp::SceneWarmupState::SceneTransition: return "scene_transition";
            case esp::SceneWarmupState::HierarchyWarming: return "hierarchy_warming";
            case esp::SceneWarmupState::Stable: return "stable";
            case esp::SceneWarmupState::Recovery: return "recovery";
            default: return "unknown";
            }
        }

        const char* ResetKindName(esp::RuntimeResetKind kind) noexcept
        {
            switch (kind) {
            case esp::RuntimeResetKind::None: return "none";
            case esp::RuntimeResetKind::Soft: return "soft";
            case esp::RuntimeResetKind::Hard: return "hard";
            default: return "unknown";
            }
        }

        const char* GameStatusName(esp::GameStatus status) noexcept
        {
            switch (status) {
            case esp::GameStatus::Ok: return "ok";
            case esp::GameStatus::WaitCs2: return "wait_cs2";
            default: return "unknown";
            }
        }

        const char* TargetPhaseName(target::RuntimePhase phase) noexcept
        {
            switch (phase) {
            case target::RuntimePhase::Disabled: return "disabled";
            case target::RuntimePhase::InputUnavailable: return "input_unavailable";
            case target::RuntimePhase::DataUnavailable: return "data_unavailable";
            case target::RuntimePhase::Ready: return "ready";
            case target::RuntimePhase::WaitingForKey: return "waiting_for_key";
            case target::RuntimePhase::NoTarget: return "no_target";
            case target::RuntimePhase::Tracking: return "tracking";
            case target::RuntimePhase::OutputFailed: return "output_failed";
            case target::RuntimePhase::Reacting: return "reacting";
            default: return "unknown";
            }
        }

        nlohmann::json SubsystemJson(const esp::SubsystemHealthInfo& info)
        {
            return {
                {"state", SubsystemStateName(info.state)},
                {"failure_streak", info.failureStreak},
                {"last_good_age_us", info.lastGoodAgeUs}
            };
        }

        double Round2(double value) noexcept
        {
            if (!std::isfinite(value))
                return 0.0;
            return std::round(value * 100.0) / 100.0;
        }
    }

    void SetTargetStatusProvider(TargetStatusProvider provider)
    {
        std::lock_guard<std::mutex> lock(s_targetProviderMutex);
        s_targetProvider = std::move(provider);
    }

    std::string BuildDiagnosticsJson(const RuntimeStats& webStats, bool pretty)
    {
        const auto debug = esp::GetDebugStats();
        const auto infernoStage = [&](unsigned index) { return (debug.worldInfernoReads >> (index * 8)) & 0xFFu; };
        const auto offsets = runtime_offsets::Get();
        const auto saves = config::GetAsyncSaveStatus();
        const auto& slow = debug.slowCycles;
        const auto& menu = debug.overlay.menu;
        const auto& tabNames = ui::metrics::kTabs;
        nlohmann::json menuTabs = nlohmann::json::object();
        for (size_t i = 0; i < menu.tabs.size(); ++i) {
            const auto& t = menu.tabs[i];
            if (!t.visits)
                continue;
            menuTabs[std::string(tabNames[i])] = {
                {"visits", t.visits}, {"last_open_us", t.lastOpenUs}, {"max_open_us", t.maxOpenUs},
                {"steady_samples", t.samples}, {"p50_us", t.p50Us}, {"p95_us", t.p95Us},
                {"p99_us", t.p99Us}, {"max_us", t.maxUs}
            };
        }

        nlohmann::json slowLanes = nlohmann::json::object();
        for (size_t i = 0; i < slow.dominantCounts.size(); ++i) {
            slowLanes[esp::worker::kSlowCycleLaneNames[i]] = {
                {"dominant", slow.dominantCounts[i]},
                {"sum_us", slow.sumUs[i]},
                {"worst_cycle_us", slow.worst[i]}
            };
        }

        nlohmann::json stageStats = nlohmann::json::object();
        for (size_t i = 0; i < debug.stageWindow.lanes.size(); ++i) {
            const auto& lane = debug.stageWindow.lanes[i];
            stageStats[esp::worker::kSlowCycleLaneNames[i]] = {
                {"active_ticks", lane.activeCount},
                {"sum_us", lane.sumUs},
                {"avg_active_us", lane.avgActiveUs},
                {"p50_us", lane.p50Us},
                {"p95_us", lane.p95Us},
                {"p99_us", lane.p99Us},
                {"max_us", lane.maxUs},
                {"share_pct", Round2(static_cast<double>(lane.sharePermille) / 10.0)}
            };
        }

        const uint64_t pipelineBudgetUs = esp::DataCycleBudgetUs(debug.dataWorkerTargetHz);
        const auto sampleUs = debug.stageWindow.sampledAtUs;
        const auto ageUs = debug.uptimeUs > sampleUs ? debug.uptimeUs - sampleUs : 0;
        const bool live = debug.engineResolved && debug.engineInGame && !debug.engineMenu;
        const bool fresh = sampleUs != 0 && ageUs <= 3 * esp::worker::kSlowCycleSnapshotIntervalUs &&
            debug.stageWindow.display.scene == debug.sceneEpoch && debug.stageWindow.display.live == live &&
            debug.cycleSampleCount10s != 0;
        const double effectiveHz = fresh ? Round2(debug.cycleObservedHz) : 0.0;

        const auto& rq = debug.dma.readQualityInterval;
        const double rqCompletionPct = (rq.valid && rq.counts[0] > 0u)
            ? Round2((static_cast<double>(rq.counts[0] - (std::min)(rq.counts[0], rq.counts[1])) * 100.0) /
                     static_cast<double>(rq.counts[0]))
            : 100.0;
        const double coalesceRatio = debug.dma.scatterPhysicalRanges > 0u
            ? Round2(static_cast<double>(debug.dma.scatterRequests) /
                     static_cast<double>(debug.dma.scatterPhysicalRanges))
            : 1.0;

        nlohmann::json dmaEvents = nlohmann::json::array();
        const int dmaEventCount = std::clamp(debug.dmaHealth.eventCount, 0, esp::DmaHealthStats::kMaxEvents);
        for (int i = 0; i < dmaEventCount; ++i) {
            dmaEvents.push_back({
                {"action", debug.dmaHealth.events[i].action},
                {"reason", debug.dmaHealth.events[i].reason},
                {"age_ms", debug.dmaHealth.events[i].ageMs}
            });
        }

        nlohmann::json espEvents = nlohmann::json::array();
        const int espEventCount = std::clamp(debug.espEventCount, 0, esp::DebugStats::kMaxEspEvents);
        for (int i = 0; i < espEventCount; ++i) {
            espEvents.push_back({
                {"type", debug.espEvents[i].type},
                {"slot", debug.espEvents[i].slot},
                {"param", debug.espEvents[i].param},
                {"age_ms", debug.espEvents[i].ageMs}
            });
        }

        nlohmann::json targetJson = nlohmann::json::object();
        {
            TargetStatusProvider provider;
            {
                std::lock_guard<std::mutex> lock(s_targetProviderMutex);
                provider = s_targetProvider;
            }
            if (provider) {
                const auto ts = provider();
                targetJson = {
                    {"phase", TargetPhaseName(ts.phase)},
                    {"target_slot", ts.targetSlot},
                    {"target_distance_px", Round2(ts.targetDistancePx)},
                    {"work_us", ts.workUs},
                    {"recent_peak_work_us", ts.recentPeakWorkUs},
                    {"work_samples", ts.workSamples},
                    {"over_budget", ts.overBudgetSamples},
                    {"snapshot_age_us", ts.snapshotAgeUs},
                    {"view_age_us", ts.viewAgeUs},
                    {"eye_age_us", ts.eyeAgeUs},
                    {"fire_block", target::FireBlockReasonName(ts.fire.reason)},
                    {"aim_move_block", target::MoveBlockReasonName(ts.aimMove.reason)},
                    {"trigger_move_block", target::MoveBlockReasonName(ts.triggerMove.reason)},
                    {"output_latency", {
                        {"samples", ts.outputFeedback.latencySamples},
                        {"p50_us", ts.outputFeedback.latencyP50Us},
                        {"p95_us", ts.outputFeedback.latencyP95Us},
                        {"p99_us", ts.outputFeedback.latencyP99Us},
                        {"timeouts", ts.outputFeedback.timeouts},
                        {"rebases", ts.outputFeedback.rebases}
                    }}
                };
            }
        }

        nlohmann::json playerFrames = nlohmann::json::object();
        for (size_t i = 0; i < esp::render::playerFrames.size(); ++i)
            playerFrames[esp::render::kPlayerFrameNames[i]] =
                esp::render::playerFrames[i].load(std::memory_order_relaxed);

        const nlohmann::json body = {
            {"version", app::build_info::VersionTag()},
            {"build", app::build_info::DisplayStamp()},
            {"scene", debug.sceneEpoch},
            {"uptime_ms", debug.uptimeUs / 1000},
            {"async_saves", {{"queued", saves.queued}, {"failed", saves.failed}, {"writing", saves.writing}}},
            {"localization", {
                {"english", static_cast<int>(app::localization::GetCatalogState(app::localization::Language::English))},
                {"chinese", static_cast<int>(app::localization::GetCatalogState(app::localization::Language::SimplifiedChinese))}}},
            {"engine", {{"menu", debug.engineMenu}, {"ingame", debug.engineInGame},
                {"resolved", debug.engineResolved}, {"background_map", debug.engineBackgroundMap},
                {"signon", debug.engineSignOnState}, {"max_clients", debug.engineMaxClients}}},
            {"pipeline", {
                {"cycle_us", debug.cycleUs}, {"avg_us", debug.cycleAvgUs},
                {"p50_us", debug.cycleP50Us}, {"p95_us", debug.cycleP95Us},
                {"p99_us", debug.cycleP99Us}, {"p999_us", debug.cycleP999Us},
                {"budget_us", pipelineBudgetUs}, {"effective_hz", effectiveHz},
                {"fresh",fresh},{"age_us",ageUs},
                {"samples", debug.cycleSampleCount10s}, {"published", debug.publishCount},
                {"over_budget", debug.cycleOverBudgetCount10s},
                {"over_5ms", debug.cycleOver5msCount10s}, {"over_16ms", debug.cycleOver16msCount10s},
                {"deadline_misses", debug.deadlineMissCount},
                {"window_us", debug.cycleWindowAgeUs}, {"window_peak_us", debug.recentMaxCycleUs},
                {"max_cycle_us", debug.maxCycleUs},
                {"publication_drops", debug.publishDropCount},
                {"visibility_drops", debug.visibilityPublishDropCount},
                {"camera_drops", debug.cameraPublishDropCount},
                {"settings_reuses", debug.settingsSnapshotReuseCount},
                {"data_hz", debug.dataWorkerTargetHz}}},
            {"slow_cycles", {{"count", slow.count}, {"worst_us", slow.worstUs},
                {"window_us", slow.sampledAtUs >= slow.startUs ? slow.sampledAtUs - slow.startUs : 0u},
                {"lanes", std::move(slowLanes)}}},
            {"stages_us", {
                {"engine", debug.stages.engineUs}, {"base", debug.stages.baseReadsUs},
                {"players", debug.stages.playerReadsUs}, {"commit", debug.stages.commitStateUs},
                {"aux", debug.stages.playerAuxUs}, {"inventory", debug.stages.inventoryUs},
                {"bones", debug.stages.boneReadsUs}, {"world", debug.stages.worldScanUs},
                {"bomb", debug.stages.bombScanUs}, {"enrich", debug.stages.commitEnrichUs},
                {"sum", debug.stages.totalUs}, {"total_held", debug.stages.totalHeldUs},
                {"player_hierarchy", debug.stages.playerHierarchyUs},
                {"player_core", debug.stages.playerCoreUs},
                {"player_repair", debug.stages.playerRepairUs},
                {"weapon_telemetry", debug.stages.weaponTelemetryUs},
                {"helmet", debug.stages.helmetReadsUs},
                {"aux_last", debug.stages.playerAuxLastUs},
                {"inventory_last", debug.stages.inventoryLastUs},
                {"bones_last", debug.stages.boneReadsLastUs},
                {"world_last", debug.stages.worldScanLastUs},
                {"bone_pose_slots", debug.stages.bonePoseSlots},
                {"bone_pose_ranges", debug.stages.bonePoseRanges},
                {"bone_pose_bytes", debug.stages.bonePoseBytes}}},
            {"stage_stats", {
                {"samples", debug.stageWindow.samples},
                {"total_cycle_us", debug.stageWindow.totalCycleUs},
                {"window_us", debug.stageWindow.sampledAtUs >= debug.stageWindow.startUs
                    ? (debug.stageWindow.sampledAtUs - debug.stageWindow.startUs) : 0u},
                {"lanes", std::move(stageStats)}}},
            {"players", {{"active", debug.activePlayers}, {"controllers", debug.playerControllerSlots},
                {"resolved", debug.playerResolvedSlots}, {"plausible", debug.playerPlausibleCoreSlots},
                {"core_age_us", debug.playerCoreGenerationAgeUs},
                {"incomplete_mask", debug.playerCoreIncompleteMask},
                {"invalid_mask", debug.playerCoreInvalidMask},
                {"anomalies_10s", debug.playerCoreAnomalyCount10s},
                {"recovered_10s", debug.playerCoreRecoveredCount10s},
                {"batch_holds_10s", debug.playerCoreBatchHoldCount10s}}},
            {"spectators", {{"active", debug.spectatorListActive}, {"shown", debug.spectatorsShown},
                {"candidates", debug.spectatorCandidates}, {"resolved", debug.spectatorResolved},
                {"held", debug.spectatorHeld}, {"poll_us", debug.spectatorPollUs},
                {"age_us", debug.spectatorPollAgeUs == UINT64_MAX ? -1 : static_cast<int64_t>(debug.spectatorPollAgeUs)}}},
            {"camera", {{"view_fresh", debug.liveViewFresh}, {"eye_fresh", debug.liveLocalPosFresh},
                {"view_age_us", debug.cameraViewAgeUs}, {"eye_age_us", debug.cameraLocalPosAgeUs},
                {"reads_enabled", debug.cameraReadsEnabled}, {"target_hz", debug.cameraWorkerTargetHz},
                {"cycle_us", debug.camera.cycleUs}, {"avg_us", debug.camera.avgUs},
                {"p50_us", debug.camera.p50Us}, {"p95_us", debug.camera.p95Us},
                {"p99_us", debug.camera.p99Us}, {"p999_us", debug.camera.p999Us},
                {"peak_us", debug.camera.recentMaxCycleUs}, {"max_cycle_us", debug.camera.maxCycleUs},
                {"samples", debug.camera.sampleCount10s}, {"over_budget", debug.camera.overBudgetCount10s},
                {"over_5ms", debug.camera.over5msCount10s}, {"deadline_misses", debug.camera.deadlineMissCount}}},
            {"world", {{"scan_age_us", debug.worldScanAgeUs}, {"markers", debug.worldMarkerCount},
                {"timing", WorldTimingJson()},
                {"tracked", debug.worldTrackedEntityCount}, {"candidates", debug.worldCandidateCount},
                {"identity_pending", debug.worldIdentityPendingCount}, {"demand", debug.worldReadDemand},
                {"capacity_drops", debug.worldMarkerCapacityDrops}, {"gap_holds", debug.worldMarkerReadGapHolds},
                {"position_misses", debug.worldPositionReadMisses},
                {"highest_entity_idx", debug.highestEntityIdx},
                {"scheduling", {{"page_spans", debug.worldReadSchedule[0]}, {"slots_collapsed", debug.worldReadSchedule[1]},
                    {"slots_retried", debug.worldReadSchedule[2]}, {"deferred_cycles", debug.worldReadSchedule[3]},
                    {"reserved_scans", debug.worldReadSchedule[4]}, {"urgent_collisions", debug.worldReadSchedule[5]}}},
                {"inferno", {{"recognized", infernoStage(0)}, {"position", infernoStage(1)},
                    {"tick", infernoStage(2)}, {"count", infernoStage(3)}, {"burning_known", infernoStage(4)},
                    {"burning", infernoStage(5)}, {"emitted", infernoStage(6)}, {"field_mask", infernoStage(7)},
                    {"fallback_probed", debug.worldInfernoProbes & 0xFFFFu},
                    {"fallback_qualified", debug.worldInfernoProbes >> 16}}}}},
            {"bomb", {{"planted_global_rva", offsets.dwPlantedC4},
                {"entity_resolved", (debug.bombRawFlags & (1u << 2)) != 0u},
                {"planted", debug.bombPlanted}, {"ticking", debug.bombTicking},
                {"dropped", debug.bombDropped}, {"carried", debug.bombCarried},
                {"defusing", debug.bombBeingDefused}, {"raw_flags", debug.bombRawFlags},
                {"source_flags", debug.bombSourceFlags}, {"confidence", debug.bombConfidence},
                {"blow_left_ms", debug.bombBlowLeftMs}, {"defuse_left_ms", debug.bombDefuseLeftMs},
                {"position_valid", debug.bombPositionValid},
                {"position_age_us", debug.bombPositionAgeUs},
                {"drop_gate", debug.bombDropPublicationDebug & 0xFFu}}},
            {"overlay", {
                {"visible", debug.overlay.visible}, {"frame_id", debug.overlay.framesRecorded},
                {"player_frames", std::move(playerFrames)},
                {"rejected_projection_frames", esp::render::rejectedProjectionFrames.load(std::memory_order_relaxed)},
                {"frame_age_us", debug.overlay.lastFrameAgeUs},
                {"frame_us", debug.overlay.frameUs}, {"draw_us", debug.overlay.drawUs},
                {"present_us", debug.overlay.presentUs}, {"pacing_us", debug.overlay.pacingWaitUs},
                {"sync_us", debug.overlay.syncUs}, {"max_frame_us", debug.overlay.maxFrameUs},
                {"worst_frame_us", debug.overlay.worstFrameUs},
                {"menu_open", debug.overlay.menuOpen}, {"menu_build_us", debug.overlay.menuUs},
                {"menu_first_build_us", debug.overlay.menuFirstFrameUs},
                {"menu_tab", debug.overlay.menuOpen && menu.current < tabNames.size()
                    ? std::string(tabNames[menu.current]) : std::string{}},
                {"menu_tabs_since_start", std::move(menuTabs)},
                {"last_slow", {
                    {"frame_us", debug.overlay.lastSlowUs}, {"menu_build_us", debug.overlay.lastSlowMenuUs},
                    {"draw_us", debug.overlay.lastSlowDrawUs}, {"pacing_us", debug.overlay.lastSlowPacingUs},
                    {"present_us", debug.overlay.lastSlowPresentUs}, {"messages_us", debug.overlay.lastSlowMessagesUs}}},
                {"avg_frame_us", debug.overlay.avgFrameUs},
                {"p50_frame_us", debug.overlay.p50FrameUs}, {"p95_frame_us", debug.overlay.p95FrameUs},
                {"p99_frame_us", debug.overlay.p99FrameUs}, {"p95_draw_us", debug.overlay.p95DrawUs},
                {"samples_10s", debug.overlay.frameSamples10s},
                {"slow_frames", debug.overlay.slowFrames},
                {"pacing_timeouts", debug.overlay.pacingTimeouts},
                {"graphics_recoveries", debug.overlay.graphicsRecoveries},
                {"last_error", debug.overlay.graphicsLastError}}},
            {"dma", {
                {"requests", debug.dma.scatterRequests},
                {"incomplete_requests", debug.dma.scatterIncompleteRequests},
                {"setup_failures", debug.dma.scatterSetupFailures},
                {"partial_batches", debug.dma.scatterPartialBatches},
                {"requested_bytes", debug.dma.scatterRequestedBytes},
                {"completed_bytes", debug.dma.scatterCompletedBytes},
                {"direct_reads", debug.dma.directReadCount},
                {"total_bytes_read", debug.dma.totalBytesRead},
                {"background_reads", debug.dma.backgroundReadCount},
                {"background_deferred", debug.dma.backgroundDeferredCount},
                {"coalesced_merges", debug.dma.scatterCoalescedMerges},
                {"physical_ranges", debug.dma.scatterPhysicalRanges},
                {"coalesce_ratio", coalesceRatio},
                {"cached_batches", debug.dma.scatterCachedBatches},
                {"execute_count", debug.dma.executeScatterCount},
                {"avg_us", debug.dma.executeScatterAvgUs},
                {"p50_us", debug.dma.executeScatterP50Us},
                {"p95_us", debug.dma.executeScatterP95Us},
                {"p99_us", debug.dma.executeScatterP99Us},
                {"p999_us", debug.dma.executeScatterP999Us},
                {"peak_us", debug.dma.executeScatterPeakUs},
                {"recent_peak_us", debug.dma.executeScatterRecentPeakUs},
                {"recent_count", debug.dma.executeScatterRecentCount},
                {"budget_us", debug.dma.scatterBudgetUs},
                {"over_1ms", debug.dma.executeScatterOver1msRecentCount},
                {"over_budget", debug.dma.executeScatterOverBudgetRecentCount},
                {"over_5ms", debug.dma.executeScatterOver5msRecentCount},
                {"over_16ms", debug.dma.executeScatterOver16msRecentCount},
                {"read_quality_1s", {
                    {"valid", rq.valid}, {"age_us", debug.dma.readQualityIntervalAgeUs},
                    {"duration_us", rq.durationUs}, {"requests", rq.counts[0]},
                    {"incomplete", rq.counts[1]}, {"partial_batches", rq.counts[2]},
                    {"setup_failures", rq.counts[3]}, {"completion_pct", rqCompletionPct}}},
                {"cache_mode", esp::recovery::DmaCacheModeName(static_cast<esp::DmaCacheMode>(debug.dma.cacheMode))},
                {"cache_verified", debug.dma.cacheProfileVerified},
                {"bg_refresh", debug.dma.backgroundRefreshEnabled},
                {"session_generation", debug.dma.sessionGeneration},
                {"attached_pid", debug.dma.attachedProcessId},
                {"manual_refresh", {
                    {"in_progress", debug.dma.manualRefreshInProgress},
                    {"count", debug.dma.manualRefreshCount},
                    {"recent_count", debug.dma.manualRefreshRecentCount},
                    {"last_us", debug.dma.manualRefreshLastUs},
                    {"peak_us", debug.dma.manualRefreshPeakUs},
                    {"avoided", debug.dma.manualRefreshAvoidedCount},
                    {"suppressed", debug.dma.manualRefreshSuppressedCount}}},
                {"health", {
                    {"game_status", GameStatusName(debug.dmaHealth.gameStatus)},
                    {"worker_running", debug.dmaHealth.workerRunning},
                    {"camera_running", debug.dmaHealth.cameraWorkerRunning},
                    {"stalled", debug.dmaHealth.dataWorkerStalled},
                    {"recovering", debug.dmaHealth.recovering},
                    {"consecutive_failures", debug.dmaHealth.consecutiveFailures},
                    {"total_failures", debug.dmaHealth.totalFailures},
                    {"total_recoveries", debug.dmaHealth.totalRecoveries},
                    {"last_success_age_ms", debug.dmaHealth.lastSuccessAgeMs},
                    {"events", std::move(dmaEvents)}}}}},
            {"subsystems", {
                {"players_core", SubsystemJson(debug.playersCore)},
                {"camera_view", SubsystemJson(debug.cameraView)},
                {"gamerules_map", SubsystemJson(debug.gamerulesMap)},
                {"bones", SubsystemJson(debug.bones)},
                {"world", SubsystemJson(debug.world)}}},
            {"warmup", {
                {"state", WarmupStateName(debug.warmupState)},
                {"age_us", debug.warmupAgeUs},
                {"last_reset_kind", ResetKindName(debug.lastResetKind)},
                {"last_reset_reason", debug.lastResetReason},
                {"last_reset_age_us", debug.lastResetAgeUs}}},
            {"webradar", {
                {"enabled", webStats.enabled}, {"listening", webStats.serverListening},
                {"port", webStats.listenPort}, {"served_requests", webStats.servedRequests},
                {"live_poll_requests", webStats.livePollRequests}, {"failed_packets", webStats.failedPackets},
                {"sent_packets", webStats.sentPackets}, {"send_hz", Round2(webStats.sendHz)},
                {"bytes_out_per_sec", Round2(webStats.bytesOutPerSec)},
                {"serialize_avg_us", Round2(webStats.serializeUsAvg)},
                {"broadcast_avg_us", Round2(webStats.broadcastUsAvg)},
                {"dropped_slow_client", webStats.droppedFramesSlowClient},
                {"keep_alive_reuses", webStats.keepAliveReuses},
                {"active_http_connections", webStats.activeHttpConnections},
                {"active_diag_streams", webStats.activeDiagStreams}}},
            {"target", std::move(targetJson)},
            {"esp_events", std::move(espEvents)}
        };

        return pretty ? body.dump(2) : body.dump();
    }

    std::string_view DashboardHtml() noexcept
    {
        static constexpr std::string_view kHtml = R"HTML(<!doctype html>
<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>KevqDMA Live Diagnostics</title>
<style>
:root{--bg:#0b0f17;--card:#121926;--border:#1e293b;--text:#e2e8f0;--muted:#94a3b8;--ok:#22c55e;--warn:#f59e0b;--bad:#ef4444;--accent:#38bdf8;--violet:#a78bfa}
*{box-sizing:border-box}body{margin:0;background:var(--bg);color:var(--text);font:13px/1.45 ui-monospace,SFMono-Regular,Menlo,Consolas,monospace}
header{display:flex;align-items:center;justify-content:space-between;padding:12px 18px;border-bottom:1px solid var(--border);background:#0f1623;position:sticky;top:0;z-index:5;gap:12px;flex-wrap:wrap}
h1{margin:0;font-size:15px;font-weight:700;letter-spacing:.3px}.pill{display:inline-flex;align-items:center;gap:6px;padding:3px 9px;border-radius:999px;font-size:11px;border:1px solid var(--border);background:#0b1220}
.dot{width:8px;height:8px;border-radius:50%;background:var(--muted)}.ok .dot{background:var(--ok)}.warn .dot{background:var(--warn)}.bad .dot{background:var(--bad)}
.actions{display:flex;gap:8px;align-items:center}button{background:#172133;color:var(--text);border:1px solid var(--border);border-radius:6px;padding:5px 10px;cursor:pointer;font:inherit;font-size:12px}
button:hover{border-color:var(--accent)}main{padding:16px 18px;display:grid;gap:14px;max-width:1480px;margin:0 auto}
.grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(260px,1fr));gap:12px}.card{background:var(--card);border:1px solid var(--border);border-radius:10px;padding:12px 14px}
.card h2{margin:0 0 8px;font-size:12px;text-transform:uppercase;letter-spacing:.8px;color:var(--muted);display:flex;justify-content:space-between}
.kpi{font-size:22px;font-weight:700;margin-bottom:4px}.sub{color:var(--muted);font-size:11px;display:flex;flex-wrap:wrap;gap:8px 14px}
.sub b{color:var(--text);font-weight:600}canvas{width:100%;height:130px;display:block;background:#090d14;border-radius:6px;border:1px solid #162032}
table{width:100%;border-collapse:collapse;font-size:12px}th,td{padding:5px 8px;border-bottom:1px solid #182235;text-align:right;white-space:nowrap}
th:first-child,td:first-child{text-align:left}th{color:var(--muted);font-weight:600;font-size:11px}
.barwrap{width:110px;height:8px;background:#0a101b;border-radius:4px;overflow:hidden;display:inline-block;vertical-align:middle}
.bar{height:100%;background:linear-gradient(90deg,var(--accent),var(--violet))}
.row2{display:grid;grid-template-columns:1.5fr 1fr;gap:12px}@media(max-width:960px){.row2{grid-template-columns:1fr}}
.badges{display:flex;flex-wrap:wrap;gap:6px}pre{margin:0;max-height:280px;overflow:auto;background:#080c13;padding:10px;border-radius:6px;border:1px solid #162032;font-size:11px;color:#cbd5e1}
.c-ok{color:var(--ok)}.c-warn{color:var(--warn)}.c-bad{color:var(--bad)}
</style></head><body>
<header>
  <div style="display:flex;align-items:center;gap:10px;flex-wrap:wrap">
    <h1>KevqDMA Diagnostics</h1>
    <span id="conn" class="pill"><span class="dot"></span><span id="connTxt">Connecting...</span></span>
    <span id="meta" class="pill">--</span>
  </div>
  <div class="actions">
    <button id="btnPause">Pause</button>
    <button id="btnCopy">Copy JSON</button>
    <a href="/api/diagnostics?pretty=1" target="_blank"><button type="button">Raw JSON</button></a>
  </div>
</header>
<main>
  <section class="grid">
    <div class="card"><h2>Data Pipeline <span id="pHz">--</span></h2><div class="kpi" id="pKpi">--</div><div class="sub" id="pSub"></div></div>
    <div class="card"><h2>DMA Scatter <span id="dQual">--</span></h2><div class="kpi" id="dKpi">--</div><div class="sub" id="dSub"></div></div>
    <div class="card"><h2>Camera Worker <span id="cHz">--</span></h2><div class="kpi" id="cKpi">--</div><div class="sub" id="cSub"></div></div>
    <div class="card"><h2>Overlay & Target <span id="oFps">--</span></h2><div class="kpi" id="oKpi">--</div><div class="sub" id="oSub"></div></div>
  </section>
  <section class="card">
    <h2>Latency Trend (60s) <span><span style="color:var(--accent)">■ Pipeline p50</span> &nbsp;<span style="color:var(--warn)">■ Pipeline p95</span> &nbsp;<span style="color:var(--bad)">■ Pipeline p99</span> &nbsp;<span style="color:var(--ok)">■ DMA p95</span></span></h2>
    <canvas id="chart" width="1200" height="130"></canvas>
  </section>
  <section class="row2">
    <div class="card">
      <h2>Stage Breakdown (10s Sliding HDR) <span id="stMeta">--</span></h2>
      <div style="overflow-x:auto"><table><thead><tr><th>Stage</th><th>Share</th><th>Active</th><th>Avg</th><th>p50</th><th>p95</th><th>p99</th><th>Max</th><th>Slow Dom</th></tr></thead><tbody id="stBody"></tbody></table></div>
    </div>
    <div class="card" style="display:flex;flex-direction:column;gap:12px">
      <div><h2>Subsystems & Warmup</h2><div class="badges" id="subBadges"></div><div class="sub" id="warmSub" style="margin-top:8px"></div></div>
      <div><h2>DMA Coalescing & Cache</h2><div class="sub" id="dmaMore"></div></div>
      <div><h2>WebRadar & Scene</h2><div class="sub" id="wrSub"></div></div>
      <div><h2>Recent Events</h2><div class="sub" id="evSub"></div></div>
    </div>
  </section>
  <section class="card"><h2>Live JSON Snapshot</h2><pre id="raw">Waiting for data...</pre></section>
</main>
<script>
const $=id=>document.getElementById(id), valid=u=>Number.isFinite(u)&&u>=0;
const fmt=u=>!valid(u)?'--':u>=1000?(u/1000).toFixed(2)+' ms':u+' us';
let paused=false, lastData=null, hist=[], es=null, pollTimer=null, pollRequest=null;
$('btnPause').onclick=()=>{
  paused=!paused;
  $('btnPause').textContent=paused?'Resume':'Pause';
  if(window.parent!==window)window.parent.postMessage({type:'kevq-debug-pause',paused},'*');
  else setStreaming();
};
$('btnCopy').onclick=()=>{
  if(window.parent!==window)window.parent.postMessage({type:'kevq-debug-copy'},'*');
  else if(lastData)navigator.clipboard?.writeText(JSON.stringify(lastData,null,2));
};
function setConn(cls,txt){const el=$('conn');el.className='pill '+cls;$('connTxt').textContent=txt;}
function drawChart(){
  const c=$('chart'), ctx=c.getContext('2d'), w=c.width, h=c.height;
  ctx.clearRect(0,0,w,h);
  if(hist.length<2)return;
  let maxV=1000;
  for(const pt of hist)maxV=Math.max(maxV,pt.p50??0,pt.p99??0,pt.p95??0,pt.d95??0,pt.budget);
  maxV*=1.12;
  ctx.strokeStyle='#1b273b'; ctx.lineWidth=1;
  for(let i=1;i<=3;i++){const y=h*(i/4);ctx.beginPath();ctx.moveTo(0,y);ctx.lineTo(w,y);ctx.stroke();}
  const b=hist[hist.length-1].budget||4000, by=h-(b/maxV)*h;
  ctx.setLineDash([5,5]);ctx.strokeStyle='#475569';ctx.beginPath();ctx.moveTo(0,by);ctx.lineTo(w,by);ctx.stroke();ctx.setLineDash([]);
  const plot=(key,col)=>{ctx.strokeStyle=col;ctx.lineWidth=2;ctx.beginPath();
    const end=hist[hist.length-1].time;
    let previous=null;
    for(const pt of hist){
      if(pt[key]==null){previous=null;continue;}
      const x=w*(1-(end-pt.time)/60000),y=h-(pt[key]/maxV)*h;
      if(previous===null||pt.time-previous>2000)ctx.moveTo(x,y);else ctx.lineTo(x,y);
      previous=pt.time;
    }
    ctx.stroke();};
  plot('p50','#38bdf8');plot('d95','#22c55e');plot('p95','#f59e0b');plot('p99','#ef4444');
  ctx.fillStyle='#94a3b8';ctx.font='11px monospace';ctx.fillText('max '+fmt(Math.round(maxV))+' | budget '+fmt(b),8,14);
}
function render(d){
  if(paused||document.hidden||!d||typeof d!=='object')return;
  if(lastData && (lastData.scene!==d.scene || lastData.pipeline?.data_hz!==d.pipeline?.data_hz ||
      d.uptime_ms<lastData.uptime_ms))hist=[];
  lastData=d;
  $('meta').textContent=`${d.version||''} | scene #${d.scene} | ${d.engine?.ingame?'IN-GAME':d.engine?.menu?'MENU':'IDLE'} | up ${Math.floor((d.uptime_ms||0)/1000)}s`;
  const p=d.pipeline||{}, dm=d.dma||{}, cam=d.camera||{}, ov=d.overlay||{}, tg=d.target||{};
  const measured=p.fresh===true&&p.samples>0;
  const obPct=measured&&valid(p.over_budget)?((p.over_budget*100)/p.samples).toFixed(1):'--';
  $('pHz').textContent=`${!p.fresh?'Stale':p.samples>=2&&valid(p.effective_hz)?p.effective_hz:'--'} / ${p.data_hz||0} Hz`;
  if(measured){
    $('pKpi').innerHTML=`p50 ${fmt(p.p50_us)} <span class="${p.p99_us>(p.budget_us||4000)?'c-bad':'c-ok'}" style="font-size:14px">p99 ${fmt(p.p99_us)}</span>`;
    $('pSub').innerHTML=`<span>avg <b>${fmt(p.avg_us)}</b></span><span>p95 <b>${fmt(p.p95_us)}</b></span><span>p999 <b>${fmt(p.p999_us)}</b></span><span>peak <b>${fmt(p.window_peak_us)}</b></span><span>over <b>${p.over_budget} (${obPct}%)</b></span><span>miss <b>${p.deadline_misses}</b></span><span>drops <b>${p.publication_drops}</b></span>`;
  }else{
    $('pKpi').textContent='--';
    $('pSub').textContent='--';
  }
  const rq=dm.read_quality_1s||{};
  $('dQual').textContent=rq.valid && rq.requests && valid(rq.age_us) && rq.age_us<=2000000 && valid(rq.completion_pct)?`1s ok ${rq.completion_pct.toFixed(1)}%`:'1s --';
  $('dKpi').innerHTML=`p50 ${fmt(dm.p50_us)} <span class="${dm.p99_us>2500?'c-warn':'c-ok'}" style="font-size:14px">p99 ${fmt(dm.p99_us)}</span>`;
  $('dSub').innerHTML=`<span>avg <b>${fmt(dm.avg_us)}</b></span><span>p95 <b>${fmt(dm.p95_us)}</b></span><span>peak10s <b>${fmt(dm.recent_peak_us)}</b></span><span>direct <b>${dm.direct_reads}</b></span><span>incomp <b>${dm.incomplete_requests}</b></span><span>fail <b>${dm.setup_failures}</b></span>`;
  $('cHz').textContent=`${cam.target_hz||0} Hz ${cam.view_fresh?'FRESH':'STALE'}`;
  $('cKpi').innerHTML=`p50 ${fmt(cam.p50_us)} <span style="font-size:14px;color:var(--muted)">age ${fmt(cam.view_age_us)}</span>`;
  $('cSub').innerHTML=`<span>p95 <b>${fmt(cam.p95_us)}</b></span><span>p99 <b>${fmt(cam.p99_us)}</b></span><span>peak <b>${fmt(cam.peak_us)}</b></span><span>over <b>${cam.over_budget}</b></span><span>miss <b>${cam.deadline_misses}</b></span>`;
  const fps=ov.avg_frame_us?Math.round(1e6/ov.avg_frame_us):0;
  const hasFrames=ov.samples_10s>0 && valid(ov.frame_age_us) && ov.frame_age_us<10000000 && valid(ov.avg_frame_us) && ov.avg_frame_us>0;
  const liveFrames=ov.visible && hasFrames && ov.frame_age_us<1000000;
  const age=ov.frame_age_us>=0?fmt(ov.frame_age_us):'--';
  $('oFps').textContent=!ov.visible?'Hidden':liveFrames?`~${fps} FPS`:ov.frame_id?'Stale':'Waiting';
  $('oKpi').innerHTML=liveFrames?`draw p95 ${fmt(ov.p95_draw_us)} <span style="font-size:14px;color:var(--muted)">frame p95 ${fmt(ov.p95_frame_us)}</span>`:`Last frame age ${age}`;
  $('oSub').innerHTML=`<span>frame p50 <b>${hasFrames?fmt(ov.p50_frame_us):'--'}</b></span><span>p99 <b>${hasFrames?fmt(ov.p99_frame_us):'--'}</b></span><span>slow <b>${ov.slow_frames}</b></span><span>target <b>${tg.phase||'n/a'}</b></span><span>tWork <b>${fmt(tg.work_us)}</b></span>`;
  const time=valid(d.uptime_ms)?d.uptime_ms:performance.now();
  const latency=value=>measured&&valid(value)?value:null;
  if(hist.length&&time===hist[hist.length-1].time)hist.pop();
  hist.push({time,p50:latency(p.p50_us),p95:latency(p.p95_us),p99:latency(p.p99_us),
    d95:dm.recent_count>0&&valid(dm.p95_us)?dm.p95_us:null,budget:valid(p.budget_us)&&p.budget_us>0?p.budget_us:4000});
  while(hist.length && time-hist[0].time>60000)hist.shift();
  drawChart();
  const st=d.stage_stats?.lanes||{}, sl=d.slow_cycles?.lanes||{};
  $('stMeta').textContent=`${d.stage_stats?.samples||0} ticks | slow ${d.slow_cycles?.count||0} (worst ${fmt(d.slow_cycles?.worst_us)})`;
  const rows=Object.keys(st).map(k=>[k,st[k],sl[k]||{}]).sort((a,b)=>(b[1].share_pct||0)-(a[1].share_pct||0));
  $('stBody').innerHTML=rows.map(([k,v,sv])=>`<tr><td>${k}</td><td><span class="barwrap"><span class="bar" style="width:${Math.min(100,v.share_pct||0)}%"></span></span> ${(v.share_pct||0).toFixed(1)}%</td><td>${v.active_ticks}</td><td>${fmt(v.avg_active_us)}</td><td>${fmt(v.p50_us)}</td><td>${fmt(v.p95_us)}</td><td>${fmt(v.p99_us)}</td><td>${fmt(v.max_us)}</td><td>${sv.dominant||0}</td></tr>`).join('');
  const subs=d.subsystems||{};
  $('subBadges').innerHTML=Object.entries(subs).map(([k,v])=>{
    const cls=v.state==='healthy'?'ok':v.state==='degraded'?'warn':v.state==='failed'?'bad':'';
    return `<span class="pill ${cls}"><span class="dot"></span>${k}: ${v.state}</span>`;
  }).join('');
  $('warmSub').innerHTML=`<span>warmup <b>${d.warmup?.state}</b></span><span>reset <b>${d.warmup?.last_reset_reason||'none'}</b></span><span>DMA <b>${dm.health?.game_status}</b></span><span>recoveries <b>${dm.health?.total_recoveries||0}</b></span>`;
  $('dmaMore').innerHTML=`<span>coalesce <b>${dm.coalesce_ratio||1}x</b> (${dm.coalesced_merges||0} merged)</span><span>physRanges <b>${dm.physical_ranges||0}</b></span><span>cachedBatches <b>${dm.cached_batches||0}</b></span><span>cache <b>${dm.cache_mode}</b> (${dm.cache_verified?'ok':'unverified'})</span><span>bytes <b>${((dm.total_bytes_read||0)/1048576).toFixed(1)} MB</b></span>`;
  const wr=d.webradar||{}, pl=d.players||{}, wd=d.world||{};
  $('wrSub').innerHTML=`<span>req <b>${wr.served_requests||0}</b></span><span>ka <b>${wr.keep_alive_reuses||0}</b></span><span>conns <b>${wr.active_http_connections||0}h/${wr.active_diag_streams||0}s</b></span><span>sendHz <b>${wr.send_hz||0}</b></span><span>ser <b>${wr.serialize_avg_us||0} us</b></span><span>players <b>${pl.plausible||0}/${pl.resolved||0}</b></span><span>world <b>${wd.markers||0}m / ${wd.tracked||0}t</b></span>`;
  const evs=[...(dm.health?.events||[]).slice(0,3).map(e=>`DMA:${e.action}(${e.reason})`),...(d.esp_events||[]).slice(0,3).map(e=>`ESP:${e.type}#${e.slot}`)];
  $('evSub').textContent=evs.length?evs.join(' | '):'No recent anomalies';
  $('raw').textContent=JSON.stringify(d,null,2);
}
async function poll(){
  if(paused||document.hidden||pollRequest||es)return;
  const controller=pollRequest=new AbortController();
  const timeout=setTimeout(()=>controller.abort(),5000);
  try{
    const response=await fetch('/api/diagnostics',{signal:controller.signal,cache:'no-store'});
    if(!response.ok)throw Error();
    const data=await response.json();
    if(pollRequest===controller){setConn('ok','Polling OK');render(data);}
  }catch{if(pollRequest===controller)setConn('bad','Disconnected');}
  finally{
    clearTimeout(timeout);
    if(pollRequest===controller){pollRequest=null;pollTimer=setTimeout(poll,500);}
  }
}
function setStreaming(){
  clearTimeout(pollTimer);
  pollRequest?.abort();pollRequest=null;
  es?.close();es=null;
  if(paused||document.hidden)return;
  try{
    const stream=es=new EventSource('/api/diagnostics/stream?interval=300');
    stream.addEventListener('diagnostics',e=>{
      if(es!==stream)return;
      try{
        const snapshot=JSON.parse(e.data);
        if(!snapshot?.pipeline)throw Error();
        render(snapshot);
        setConn('ok','Live SSE');
      }catch{setConn('bad','Invalid snapshot');}
    });
    stream.onerror=()=>{if(es===stream){stream.close();es=null;poll();}};
  }catch{poll();}
}
if(window.parent===window){
  document.addEventListener('visibilitychange',setStreaming);
  setStreaming();
}
else{
  const rawLink=document.querySelector('a[href="/api/diagnostics?pretty=1"]');
  if(rawLink)rawLink.remove();
  window.addEventListener('message',event=>{
    if(event.source!==window.parent)return;
    if(event.data?.type==='kevq-debug-data'){setConn('ok','WebMenu');render(event.data.value);}
    if(event.data?.type==='kevq-debug-offline')setConn('bad','Disconnected');
  });
  window.parent.postMessage({type:'kevq-debug-ready'},'*');
}
</script></body></html>)HTML";
        return kHtml;
    }
}
