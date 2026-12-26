#include "Features/WebRadar/UI/webradar_sections.h"

#include "app/Core/globals.h"
#include "app/Core/fallback_log.h"
#include "app/Config/config.h"
#include "app/Localization/localization.h"
#include "app/UI/MenuShell/menu_utils.h"
#include "app/UI/MenuShell/ui_widgets.h"
#include "Features/WebRadar/webradar.h"
#include "Features/WebRadar/web_menu.h"
#include "Features/Radar/map_registry.h"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <exception>
#include <filesystem>
#include <functional>
#include <mutex>
#include <thread>
#include <utility>

#include <imgui.h>

namespace
{
    constexpr float kControlWidth = 320.0f;
    std::atomic_bool s_remoteTaskRunning{ false };
    bool s_localSettingsOpen = false;
    std::mutex s_remoteTaskStatusMutex;
    std::string s_remoteTaskStatus;

    void ContinueRowIfFits(float width)
    {
        const float right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
        if (ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x + width <= right)
            ImGui::SameLine();
    }

    void OpenRadarLink(const std::string& link, ui::IStatusSink& statusSink, const char* okStatus, const char* failStatus)
    {
        if (ui::menu_utils::OpenExternal(link))
            statusSink.SetStatus(okStatus);
        else
            statusSink.SetStatus(failStatus);
    }

    template<size_t Capacity>
    bool InputTextRow(const char* label, const char* id, std::string& value, ImGuiInputTextFlags flags = 0)
    {
        char local[Capacity];
        std::string extended;
        if (value.size() >= Capacity)
            extended.resize(value.size() + 1);
        char* buffer = extended.empty() ? local : extended.data();
        const size_t bufferSize = extended.empty() ? Capacity : extended.size();
        std::memcpy(buffer, value.c_str(), value.size() + 1);
        ImGui::PushID(id);
        ImGui::TextDisabled("%s", app::localization::Get(label));
        ImGui::SetNextItemWidth(std::clamp(ImGui::GetContentRegionAvail().x, 1.0f, kControlWidth));
        const bool changed = ImGui::InputText("##value", buffer, bufferSize, flags);
        ImGui::PopID();
        if (changed) {
            if (flags & ImGuiInputTextFlags_Password)
                g::SetWebRadarRemotePassword(buffer);
            else
                value.assign(buffer);
        }
        return changed;
    }

    void SaveRemoteSettings()
    {
        config::SaveAsync();
        webradar::remote::Configure(webradar::remote::CaptureSettingsFromGlobals(false));
    }

    void QueueRemoteTaskStatus(std::string status)
    {
        std::lock_guard<std::mutex> lock(s_remoteTaskStatusMutex);
        s_remoteTaskStatus = std::move(status);
    }

    void QueueRemoteTaskFailure(const char* detail) noexcept
    {
        try {
            std::string status = "Remote task failed";
            if (detail && *detail) {
                status += ": ";
                status += detail;
            } else {
                status += " unexpectedly";
            }
            status += '.';
            QueueRemoteTaskStatus(std::move(status));
        } catch (const std::exception& ex) {
            app::diagnostics::WriteFallbackError(
                "Unable to publish remote task failure",
                ex.what());
        } catch (...) {
            app::diagnostics::WriteFallbackError(
                "Unable to publish remote task failure");
        }
    }

    void FlushRemoteTaskStatus(ui::IStatusSink& statusSink)
    {
        std::string status;
        {
            std::lock_guard<std::mutex> lock(s_remoteTaskStatusMutex);
            status.swap(s_remoteTaskStatus);
        }
        if (!status.empty())
            statusSink.SetStatus(status);
    }

    std::jthread s_remoteTaskThread;
    using RemoteTask = std::function<std::string()>;

    void RunRemoteTask(
        const std::stop_token& stopToken,
        RemoteTask&& worker) noexcept
    {
        struct RunningReset final
        {
            ~RunningReset() noexcept
            {
                s_remoteTaskRunning.store(false, std::memory_order_release);
            }
        } runningReset;

        if (stopToken.stop_requested())
            return;

        try {
            QueueRemoteTaskStatus(worker());
        } catch (const std::exception& ex) {
            QueueRemoteTaskFailure(ex.what());
        } catch (...) {
            QueueRemoteTaskFailure(nullptr);
        }
    }

    void StopRemoteTaskThread()
    {
        if (s_remoteTaskThread.joinable()) {
            s_remoteTaskThread.request_stop();
            s_remoteTaskThread.join();
        }
    }

    void StartRemoteTask(
        ui::IStatusSink& statusSink,
        const char* startedStatus,
        RemoteTask worker)
    {
        bool expected = false;
        if (!s_remoteTaskRunning.compare_exchange_strong(expected, true)) {
            statusSink.SetStatus("Remote task is already running.");
            return;
        }

        try {
            StopRemoteTaskThread();

            statusSink.SetStatus(startedStatus);
            s_remoteTaskThread =
                std::jthread(RunRemoteTask, std::move(worker));
        } catch (const std::exception& ex) {
            s_remoteTaskRunning.store(false, std::memory_order_release);
            app::diagnostics::WriteFallbackError(
                "Unable to start remote task",
                ex.what());
            QueueRemoteTaskFailure("unable to start worker thread");
        } catch (...) {
            s_remoteTaskRunning.store(false, std::memory_order_release);
            app::diagnostics::WriteFallbackError(
                "Unable to start remote task");
            QueueRemoteTaskFailure("unable to start worker thread");
        }
    }
}

void ui::tabs::webradar_sections::RenderConnectionSection(const std::string& localLink, const std::string& webLink, IStatusSink& statusSink)
{
    ui::widgets::SectionTitle("Connection");
    if (ui::widgets::ToggleRow("enable_local_webradar", "Enable LocalWebRadar", &g::webRadarEnabled))
        webradar::ApplySettingsFromGlobals();
    if (ui::widgets::ToggleRow("enable_web_remote", "Enable WebRadar", &g::webRadarRemoteEnabled))
        SaveRemoteSettings();

    if (ui::widgets::CompactButton("Settings LocalWebRadar", 190.0f, 32.0f))
        s_localSettingsOpen = !s_localSettingsOpen;
    ContinueRowIfFits(170.0f);
    if (ui::widgets::CompactButton("Settings WebRadar", 170.0f, 32.0f)) {
        g::webRadarRemoteSettingsOpen = !g::webRadarRemoteSettingsOpen;
        SaveRemoteSettings();
    }

    if (s_localSettingsOpen) {
        ImGui::Dummy(ImVec2(0.0f, 4.0f));
        const bool portChanged = ui::widgets::CompactInputIntRowAt(
            "local_web_port",
            "Local Port",
            &g::webRadarPort,
            kControlWidth,
            100.0f);
        g::webRadarPort = std::clamp(g::webRadarPort, 1025, 65535);
        if (portChanged)
            webradar::ApplySettingsFromGlobals();

        const int prevIntervalMs = g::webRadarIntervalMs;
        ui::widgets::SliderIntRow(
            "local_web_send_rate",
            "Send Interval (ms)",
            &g::webRadarIntervalMs,
            webradar::cfg::kMinRealtimeIntervalMs,
            webradar::cfg::kMaxRealtimeIntervalMs,
            "%d ms");
        g::webRadarIntervalMs = std::clamp(
            g::webRadarIntervalMs,
            webradar::cfg::kMinRealtimeIntervalMs,
            webradar::cfg::kMaxRealtimeIntervalMs);
        if (prevIntervalMs != g::webRadarIntervalMs)
            webradar::ApplySettingsFromGlobals();

        const bool prevBindLan = g::webRadarBindLan;
        ui::widgets::ToggleRow("local_web_bind_lan", "Allow LAN access (bind 0.0.0.0)", &g::webRadarBindLan);
        if (prevBindLan != g::webRadarBindLan)
            webradar::ApplySettingsFromGlobals();

        if (g::webRadarEnabled && g::webRadarBindLan) {
            namespace menu = webradar::menu;
            using Mode = menu::AccessMode;
            auto access = menu::Access();
            bool sharing = access.mode != Mode::Off;
            const auto setMode = [&](Mode mode) {
                if (!menu::SetAccess(mode)) statusSink.SetStatus("WebMenu access unavailable.");
                access = menu::Access();
            };
            if (ui::widgets::ToggleRow("local_web_menu", "WebMenu on trusted LAN", &sharing))
                setMode(sharing ? Mode::Approval : Mode::Off);
            if (access.mode != Mode::Off) {
                bool requireCode = access.mode == Mode::Code;
                if (ui::widgets::ToggleRow("local_web_code", "Require WebMenu code", &requireCode))
                    setMode(requireCode ? Mode::Code : Mode::Approval);
                if (access.mode == Mode::Code) {
                    ImGui::Text("%s: %s", KEVQ_TR("WebMenu code"), access.code.c_str());
                    if (ui::widgets::FullButton("New WebMenu code", 30.0f)) setMode(Mode::Code);
                } else {
                    ImGui::Text("%s: %zu", KEVQ_TR("Trusted browsers"), access.trusted);
                    if (!access.challenge.empty()) {
                        ImGui::TextWrapped("%s: %s", KEVQ_TR("Compare with the browser"), access.challenge.c_str());
                        const bool approve = ui::widgets::Button(KEVQ_TR("Approve"), ImVec2(110, 30));
                        ImGui::SameLine();
                        const bool reject = ui::widgets::Button(KEVQ_TR("Reject"), ImVec2(110, 30));
                        if ((approve || reject) && !menu::Decide(access.challenge, approve))
                            statusSink.SetStatus("WebMenu access unavailable.");
                    }
                    if (access.trusted && ui::widgets::FullButton("Revoke all browsers", 30.0f))
                        setMode(Mode::Approval);
                }
                ImGui::TextWrapped("%s", KEVQ_TR("HTTP is not encrypted. Turn off WebMenu to revoke access."));
            }
        }

    }

    ImGui::TextDisabled("%s", KEVQ_TR("Map Override"));
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
    bool mapChanged = false;
    auto& overrideName = g::webRadarMapOverride;
    const auto* selectedMap = overrideName.empty() ? nullptr : radar::FindMapByName(overrideName);
    const char* mapOverrideLabel = overrideName.empty() ? KEVQ_TR("Auto (Detect)") :
        selectedMap ? selectedMap->displayName.c_str() : overrideName.c_str();
    if (ui::widgets::BeginMenuList("##map_override", mapOverrideLabel)) {
        if (ImGui::Selectable(KEVQ_TR("Auto (Detect)"), overrideName.empty()) && !overrideName.empty()) {
            overrideName.clear();
            mapChanged = true;
        }
        if (overrideName.empty()) ImGui::SetItemDefaultFocus();
        for (const auto& map : radar::GetMapDefinitions()) {
            const bool selected = _stricmp(overrideName.c_str(), map.name.c_str()) == 0;
            ImGui::PushID(map.name.c_str());
            if (ImGui::Selectable(map.displayName.c_str(), selected) && !selected) {
                overrideName = map.name;
                mapChanged = true;
            }
            if (selected)
                ImGui::SetItemDefaultFocus();
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }

    if (mapChanged)
        webradar::ApplySettingsFromGlobals();

    ImGui::Dummy(ImVec2(0.0f, 8.0f));
    ImGui::BeginDisabled(localLink.empty());
    if (ui::widgets::CompactButton("Open LocalRadar", 170.0f, 34.0f))
        OpenRadarLink(localLink, statusSink, "Local WEBRadar opened.", "Cannot open Local WEBRadar.");
    ImGui::EndDisabled();
    ContinueRowIfFits(150.0f);
    ImGui::BeginDisabled(webLink.empty());
    if (ui::widgets::CompactButton("Open WebRadar", 150.0f, 34.0f))
        OpenRadarLink(webLink, statusSink, "Remote WEBRadar opened.", "Cannot open remote WEBRadar.");
    ImGui::EndDisabled();
    ContinueRowIfFits(180.0f);
    ImGui::BeginDisabled(webLink.empty());
    if (ui::widgets::CompactButton("Copy WebRadar link", 180.0f, 34.0f)) {
        ImGui::SetClipboardText(webLink.c_str());
        statusSink.SetStatus("WebRadar link copied.");
    }
    ImGui::EndDisabled();
}

void ui::tabs::webradar_sections::RenderRemoteSection(IStatusSink& statusSink)
{
    FlushRemoteTaskStatus(statusSink);

    if (!g::webRadarRemoteSettingsOpen)
        return;

    ImGui::Dummy(ImVec2(0.0f, 4.0f));
    InputTextRow<128>("Host / IP", "web_host", g::webRadarRemoteHost);
    ui::widgets::CompactInputIntRowAt("web_port", "Web Port", &g::webRadarRemoteWebPort, kControlWidth, 120.0f);
    ui::widgets::CompactInputIntRowAt("ssh_port", "SSH Port", &g::webRadarRemoteSshPort, kControlWidth, 120.0f);
    InputTextRow<64>("Login", "web_login", g::webRadarRemoteLogin);
    InputTextRow<128>("Password", "web_password", g::webRadarRemotePassword, ImGuiInputTextFlags_Password);
    InputTextRow<256>("Remote Path", "web_remote_path", g::webRadarRemotePath);

    g::webRadarRemoteWebPort = std::clamp(g::webRadarRemoteWebPort, 1, 65535);
    g::webRadarRemoteSshPort = std::clamp(g::webRadarRemoteSshPort, 1, 65535);

    ImGui::Dummy(ImVec2(0.0f, 6.0f));
    if (ui::widgets::CompactButton("Save", 100.0f, 32.0f)) {
        SaveRemoteSettings();
        statusSink.SetStatus("Web settings saved.");
    }
    ContinueRowIfFits(140.0f);
    const bool taskRunning = s_remoteTaskRunning.load(std::memory_order_relaxed);
    ImGui::BeginDisabled(taskRunning);
    if (ui::widgets::CompactButton("Test Ping", 140.0f, 32.0f)) {
        const webradar::remote::Settings settings = webradar::remote::CaptureSettingsFromGlobals();
        StartRemoteTask(statusSink, "Testing SSH port...", [settings] { // NOLINT(bugprone-exception-escape): RunRemoteTask contains callback exceptions.
            int pingMs = -1;
            std::string error;
            if (webradar::remote::TestPing(settings, &pingMs, &error))
                return std::string("SSH port ping: ") + std::to_string(pingMs) + " ms.";
            return error.empty() ? std::string("SSH port ping failed.") : error;
        });
    }
    ImGui::EndDisabled();
    ContinueRowIfFits(170.0f);
    ImGui::BeginDisabled(taskRunning);
    if (ui::widgets::CompactButton("Test Connection", 170.0f, 32.0f)) {
        const webradar::remote::Settings settings = webradar::remote::CaptureSettingsFromGlobals();
        StartRemoteTask(statusSink, "Testing SSH connection...", [settings] { // NOLINT(bugprone-exception-escape): RunRemoteTask contains callback exceptions.
            std::string error;
            if (webradar::remote::TestSshConnection(settings, &error))
                return std::string("SSH connection is OK.");
            return error.empty() ? std::string("SSH connection failed.") : error;
        });
    }
    ImGui::EndDisabled();
    ImGui::Dummy(ImVec2(0.0f, 4.0f));
    ImGui::BeginDisabled(s_remoteTaskRunning.load(std::memory_order_relaxed));
    if (ui::widgets::CompactButton("Check Server Ready", 190.0f, 32.0f)) {
        const webradar::remote::Settings settings = webradar::remote::CaptureSettingsFromGlobals();
        StartRemoteTask(statusSink, "Checking WebRadar server...", [settings] { // NOLINT(bugprone-exception-escape): RunRemoteTask contains callback exceptions.
            std::string error;
            if (webradar::remote::CheckServerReady(settings, &error))
                return std::string("WebRadar server is ready.");
            return error.empty() ? std::string("WebRadar server is not ready.") : error;
        });
    }
    ContinueRowIfFits(180.0f);
    if (ui::widgets::CompactButton("Deploy Web Files", 180.0f, 32.0f)) {
        const webradar::remote::Settings settings = webradar::remote::CaptureSettingsFromGlobals();
        StartRemoteTask(statusSink, "Deploying WebRadar to VDS...", [settings] { // NOLINT(bugprone-exception-escape): RunRemoteTask contains callback exceptions.
            std::filesystem::path outPath;
            std::string error;
            if (webradar::remote::DeployToServer(settings, &outPath, &error, [](std::string_view progress) {
                QueueRemoteTaskStatus(std::string(progress));
            }))
                return std::string("WebRadar deployed and reachable.");
            return error.empty() ? std::string("WebRadar deploy failed.") : error;
        });
    }
    ImGui::EndDisabled();
    if (s_remoteTaskRunning.load(std::memory_order_relaxed))
        ImGui::TextDisabled("%s", KEVQ_TR("Remote task is running..."));
}

void ui::tabs::webradar_sections::RenderQrSection(const std::string& localLink, const std::string& webLink)
{
    ui::widgets::ToggleRow("qr_code", "QR Code", &g::webRadarQrOpen);
    if (!g::webRadarQrOpen)
        return;

    constexpr float kQrMaxSize = 184.0f;
    constexpr float kQrPadding = 12.0f;
    const ImGuiStyle& style = ImGui::GetStyle();
    const ImVec4 childBg = style.Colors[ImGuiCol_ChildBg];
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(childBg.x, childBg.y, childBg.z, 1.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(kQrPadding, kQrPadding));
    const float inner = ImGui::GetContentRegionAvail().x - 2.0f * (kQrPadding + style.ChildBorderSize);
    const bool stacked = !webLink.empty() && inner < kQrMaxSize * 2.0f + 28.0f;
    const float qrSize = std::clamp(inner, 1.0f, kQrMaxSize);
    const float heading = ImGui::GetTextLineHeightWithSpacing();
    const float extra = stacked ? heading + style.ItemSpacing.y + (localLink.empty() ? 0.0f : qrSize) : 0.0f;
    const float height = heading + qrSize + extra + 2.0f * (kQrPadding + style.ChildBorderSize) + 4.0f;
    if (ImGui::BeginChild("##webradar_qr_panel", ImVec2(0.0f, height), ImGuiChildFlags_Borders)) {
        if (!localLink.empty()) {
            ImGui::BeginGroup();
            ImGui::TextDisabled("%s", KEVQ_TR("Local WebRadar"));
            ui::menu_utils::RenderQrCode(localLink, qrSize);
            ImGui::EndGroup();
        } else {
            ImGui::TextDisabled("%s", KEVQ_TR("Local link not detected."));
        }
        if (!webLink.empty()) {
            if (!stacked)
                ImGui::SameLine(0.0f, 28.0f);
            ImGui::BeginGroup();
            ImGui::TextDisabled("%s", KEVQ_TR("WebRadar"));
            ui::menu_utils::RenderQrCode(webLink, qrSize);
            ImGui::EndGroup();
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
}

void ui::tabs::webradar_sections::RenderDebugSection(const webradar::RuntimeStats& runtimeStats, uint16_t effectivePort)
{
    ui::widgets::ToggleRow("debug", "Debug", &g::webRadarDebugOpen);
    if (!g::webRadarDebugOpen)
        return;

        ImGui::Text(
            KEVQ_TR("Status: %s"),
            runtimeStats.statusText.empty()
                ? KEVQ_TR("Idle")
                : runtimeStats.statusText.c_str());
        ImGui::Text(
            KEVQ_TR("HTTP Server: %s"),
            KEVQ_TR(runtimeStats.serverListening ? "listening" : "offline"));
        ImGui::Text(
            KEVQ_TR("Listen Port: %u"),
            static_cast<unsigned>(effectivePort));
        ImGui::Text(
            KEVQ_TR("Active Map: %s"),
            runtimeStats.activeMap.empty() ? "-" : runtimeStats.activeMap.c_str());
        ImGui::Text(
            KEVQ_TR("Snapshots Published: %llu"),
            static_cast<unsigned long long>(runtimeStats.sentPackets));
        ImGui::Text(
            KEVQ_TR("HTTP Requests Served: %llu"),
            static_cast<unsigned long long>(runtimeStats.servedRequests));
        ImGui::Text(
            KEVQ_TR("Server Errors: %llu"),
            static_cast<unsigned long long>(runtimeStats.failedPackets));
        ImGui::Text(
            KEVQ_TR("Entities in Last Snapshot: %zu"),
            runtimeStats.lastPayloadRows);
    ImGui::Separator();
        ImGui::Text(KEVQ_TR("Payload: %zu B | legacy %zu B | avg %.0f B | max %zu B"),
        runtimeStats.lastPayloadBytes,
        runtimeStats.lastLegacyPayloadBytes,
        runtimeStats.avgPayloadBytes,
        runtimeStats.maxPayloadBytes);
        ImGui::Text(KEVQ_TR("Send: %.1f / %.1f Hz | Out %.1f KB/s"),
        runtimeStats.sendHz,
        runtimeStats.targetHz,
        runtimeStats.bytesOutPerSec / 1024.0);
        ImGui::Text(KEVQ_TR("Serialize: avg %.0f us | peak %llu us"),
        runtimeStats.serializeUsAvg,
        static_cast<unsigned long long>(runtimeStats.serializeUsPeak));
        ImGui::Text(KEVQ_TR("Coalesced: %llu | Poll: %llu"),
        static_cast<unsigned long long>(runtimeStats.coalescedFrames),
        static_cast<unsigned long long>(runtimeStats.livePollRequests));
        ImGui::Text(
            KEVQ_TR("Last Update: %s"),
            ui::menu_utils::FormatUnixMs(runtimeStats.lastUpdateUnixMs).c_str());
        ImGui::Text(
            KEVQ_TR("Last Request: %s"),
            ui::menu_utils::FormatUnixMs(runtimeStats.lastRequestUnixMs).c_str());
}

void ui::tabs::webradar_sections::RenderRemoteDebugSection(const webradar::remote::Stats& runtimeStats)
{
    if (!g::webRadarDebugOpen)
        return;

    ImGui::Separator();
        ImGui::Text(
            KEVQ_TR("Web Remote: %s"),
            KEVQ_TR(runtimeStats.connected
                ? "connected"
                : (runtimeStats.enabled ? "offline" : "disabled")));
        ImGui::Text(KEVQ_TR("Remote Packets: %llu | Drops: %llu"),
        static_cast<unsigned long long>(runtimeStats.sentPackets),
        static_cast<unsigned long long>(runtimeStats.queueDrops));
        ImGui::Text(KEVQ_TR("Remote Out: %.1f KB | Last Ping: %d ms"),
        static_cast<double>(runtimeStats.sentBytes) / 1024.0,
        runtimeStats.lastPingMs);
    if (!runtimeStats.lastError.empty())
            ImGui::TextDisabled(
                KEVQ_TR("Remote Error: %s"),
                runtimeStats.lastError.c_str());
}

void ui::tabs::webradar_sections::ShutdownRemoteTasks()
{
    StopRemoteTaskThread();
}
