#include "Features/Settings/UI/settings_sections.h"
#include "Features/Settings/UI/debug_metric_animation.h"

#include "app/Core/globals.h"
#include "app/Core/build_info.h"
#include "app/UI/screen_mapping_controls.h"
#include "app/UI/MenuShell/menu_utils.h"
#include "app/UI/MenuShell/ui_widgets.h"
#include "app/UI/MenuShell/ui_icons.h"
#include "app/Config/config.h"
#include "app/Input/input_device.h"
#include "app/Localization/localization.h"
#include "Features/ESP/DataReader/bone_read_policy.h"
#include "Features/ESP/DataReader/bone_plausibility.h"
#include "Features/ESP/DataReader/bomb_policy.h"
#include "Features/ESP/DataReader/intervals.h"
#include "Features/ESP/DataReader/player_core_policy.h"
#include "Features/ESP/DataReader/visibility_policy.h"
#include "Features/ESP/esp.h"
#include "Features/ESP/Recovery/dma_cache_profile.h"
#include "app/Platform/overlay.h"
#include "Game/Offsets/runtime_offsets.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include <imgui.h>

namespace
{
    void SaveProfile(const char* profileName, ui::IStatusSink& statusSink)
    {
        if (::config::SaveNamed(profileName ? profileName : "default"))
            statusSink.SetStatus("Profile saved.");
        else
            statusSink.SetStatus("Profile could not be saved.");
    }

    void LoadProfile(const std::string& profileName, ui::MenuState& state, ui::IStatusSink& statusSink)
    {
        if (::config::LoadNamed(profileName)) {
            state.CancelControlCapture();
            ui::menu_utils::CopyToBuffer(state.profileName, sizeof(state.profileName), profileName);
            statusSink.SetStatus("Profile loaded.");
            esp::RequestCacheRefresh();
        }
        else
            statusSink.SetStatus("Failed to load profile.");
    }

    void StartMenuKeyCapture(ui::MenuState& state, ui::IStatusSink& statusSink)
    {
        state.CancelControlCapture();
        state.waitingForMenuKey = true;
        statusSink.SetStatus("Press any key to bind menu toggle.");
    }

    void CancelMenuKeyCapture(ui::MenuState& state, ui::IStatusSink& statusSink)
    {
        state.waitingForMenuKey = false;
        statusSink.SetStatus("Key capture canceled.");
    }

    void ResetMenuKey(ui::MenuState& state, ui::IStatusSink& statusSink)
    {
        g::menuToggleKey = 'P';
        state.waitingForMenuKey = false;
        statusSink.SetStatus("Menu key reset to P.");
    }

    void StartOverlayKeyCapture(ui::MenuState& state, ui::IStatusSink& statusSink)
    {
        state.CancelControlCapture();
        state.waitingForOverlayKey = true;
        statusSink.SetStatus("Press any key to bind overlay toggle.");
    }

    void CancelOverlayKeyCapture(ui::MenuState& state, ui::IStatusSink& statusSink)
    {
        state.waitingForOverlayKey = false;
        statusSink.SetStatus("Key capture canceled.");
    }

    void ResetOverlayKey(ui::MenuState& state, ui::IStatusSink& statusSink)
    {
        g::overlayToggleKey = 0x71; 
        state.waitingForOverlayKey = false;
        statusSink.SetStatus("Overlay key reset to F2.");
    }
}

void ui::tabs::settings_sections::RenderProfilesSection(MenuState& state, IStatusSink& statusSink)
{
    const float innerGap = 10.0f;
    const float contentWidth = ImGui::GetContentRegionAvail().x;
    const float fieldWidth = contentWidth;
    const float dualButtonWidth = (contentWidth - innerGap) * 0.5f;

    ui::widgets::SectionTitle("Profiles");
    ImGui::TextDisabled("%s", KEVQ_TR("Active Profile"));
    const auto activeProfile = config::GetActiveProfile();
    if (!state.editingProfileName && state.profileSource != activeProfile) {
        if (state.profileSource.empty() || state.profileSource == state.profileName)
            ui::menu_utils::CopyToBuffer(state.profileName, sizeof(state.profileName), activeProfile);
        state.profileSource = activeProfile;
    }
    ImGui::TextUnformatted(activeProfile.c_str());
    ImGui::Dummy(ImVec2(0.0f, 8.0f));

    ImGui::TextDisabled("%s", KEVQ_TR("Profile Name"));
    ImGui::SetNextItemWidth(fieldWidth);
    ImGui::InputText("##profile_name", state.profileName, sizeof(state.profileName));
    state.editingProfileName = ImGui::IsItemActive();

    ImGui::Dummy(ImVec2(0.0f, 8.0f));
    ImGui::TextDisabled("%s", KEVQ_TR("Saved Profiles"));
    ImGui::SetNextItemWidth(fieldWidth);
    if (ui::widgets::BeginMenuList("##saved_profiles", activeProfile.c_str())) {
        if (ImGui::IsWindowAppearing())
            state.profileChoices = config::ListProfiles();
        for (const std::string& profile : state.profileChoices) {
            const bool selected = (profile == activeProfile);
            if (ImGui::Selectable(profile.c_str(), selected))
                LoadProfile(profile, state, statusSink);
            if (selected)
                ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    }

    ImGui::Dummy(ImVec2(0.0f, 10.0f));
    if (ui::widgets::Button(KEVQ_TR("Save Profile"), ImVec2(dualButtonWidth, 32.0f))) {
        SaveProfile(state.profileName, statusSink);
    }
    ImGui::SameLine(0.0f, innerGap);
    if (ui::widgets::Button(KEVQ_TR("Load Profile"), ImVec2(dualButtonWidth, 32.0f))) {
        LoadProfile(state.profileName, state, statusSink);
    }
}

void ui::tabs::settings_sections::RenderControlsSection(MenuState& state, IStatusSink& statusSink)
{
    ui::widgets::SectionTitle("Keybinds");
    const auto line = [&](const char* id, const char* caption, int key, bool waiting, const char* resetLabel,
                          auto start, auto cancel, auto reset) {
        ImGui::PushID(id);
        const auto label = app::localization::Get(caption);
        const float w = ImGui::GetContentRegionAvail().x;
        const float control = (std::min)(102.0f, w-39);
        const float space = w-control-38;
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(label);
        if (space > ImGui::CalcTextSize(label).x+4)
            ImGui::SameLine(0, space-ImGui::CalcTextSize(label).x);
        const auto keyName = key_names::ToDisplayName(key);
        if (ui::widgets::Button(waiting ? "..." : keyName.c_str(), {(std::max)(50.0f,control),32}))
            (waiting ? cancel : start)(state,statusSink);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s",app::localization::Get(
            waiting ? "Cancel Key Capture" : std::strcmp(id,"menu")==0 ? "Change Menu Key" : "Change Overlay Key"));
        ImGui::SameLine(0,6);
        const auto p = ImGui::GetCursorScreenPos();
        if (ui::widgets::Button("##reset",{32,32}))
            reset(state,statusSink);
        if (!ui::icons::DrawOutline(ImGui::GetWindowDrawList(),ui::icons::Outline::ArrowRepeat,
                {p.x+16,p.y+16},16,ImGui::GetColorU32(ImGuiCol_TextDisabled)))
            ImGui::GetWindowDrawList()->AddText({p.x+11,p.y+7},IM_COL32_WHITE,"R");
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s",app::localization::Get(resetLabel));
        if (waiting) ImGui::TextDisabled("%s",KEVQ_TR("Waiting for key press..."));
        ImGui::PopID();
    };
    line("menu","Menu Toggle Key",g::menuToggleKey,state.waitingForMenuKey,"Reset to P",
        StartMenuKeyCapture,CancelMenuKeyCapture,ResetMenuKey);
    line("overlay","Overlay Toggle Key",g::overlayToggleKey,state.waitingForOverlayKey,"Reset to F2",
        StartOverlayKeyCapture,CancelOverlayKeyCapture,ResetOverlayKey);
}

void ui::tabs::settings_sections::RenderLanguageSection(IStatusSink& statusSink)
{
    using app::localization::Language;

    ImGui::TextDisabled("%s", app::localization::Get("Interface Language"));

    const Language current = app::localization::GetLanguage();
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
    if (ui::widgets::BeginMenuList(
            "##interface_language",
            app::localization::NativeLanguageName(current))) {
        constexpr Language languages[] = {
            Language::English,
            Language::SimplifiedChinese
        };
        for (const Language language : languages) {
            const bool selected = language == current;
            if (ImGui::Selectable(
                    app::localization::NativeLanguageName(language),
                    selected)) {
                app::localization::SetLanguage(language);
                statusSink.SetStatus("Language updated.");
            }
            if (selected)
                ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    }
}

void ui::tabs::settings_sections::RenderInputDeviceSection(IStatusSink& statusSink)
{
    using app::input::ConnectionState;
    using app::input::DeviceError;
    using app::input::DeviceKind;

    DeviceKind selected = app::input::SanitizeSelectableDeviceKind(
        g::inputDeviceKind);
    g::inputDeviceKind = static_cast<int>(selected);
    static bool s_hasAppliedDevice = false;
    static DeviceKind s_lastAppliedDevice = DeviceKind::None;
    if (!s_hasAppliedDevice || s_lastAppliedDevice != selected) {
        app::input::SetSelectedDevice(selected);
        s_lastAppliedDevice = selected;
        s_hasAppliedDevice = true;
    }

    ui::widgets::SectionTitle("Input Device");
    ImGui::TextDisabled("%s", KEVQ_TR("Mouse Controller"));
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
    if (ui::widgets::BeginMenuList(
            "##input_device_kind",
            KEVQ_TR(app::input::DeviceKindLabel(selected)))) {
        constexpr DeviceKind devices[] = {
            DeviceKind::Makcu,
            DeviceKind::KmBox,
            DeviceKind::KmBoxNet,
            DeviceKind::FerrumOne,
        };
        for (const DeviceKind device : devices) {
            const bool isSelected = device == selected;
            if (ImGui::Selectable(
                    KEVQ_TR(app::input::DeviceKindLabel(device)),
                    isSelected)) {
                g::inputDeviceKind = static_cast<int>(device);
                app::input::SetSelectedDevice(device);
                selected = device;
                statusSink.SetStatus("Input device updated.");
            }
            if (isSelected)
                ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    }
    ImGui::Dummy(ImVec2(0.0f, 3.0f));
    ImGui::TextDisabled(
        "%s",
        KEVQ_TR(app::input::DeviceKindTransportLabel(selected)));
    if (selected == DeviceKind::FerrumOne && ImGui::IsItemHovered())
        ImGui::SetItemTooltip("%s", KEVQ_TR("Keep Ferrum App running. Copy IP, port, and UUID from its Net API tab. Network settings are shared with KMBox NET."));

    static std::array<char, 65> netHost = {};
    static std::array<char, 33> netKey = {};
    static std::string bufferedHost;
    static std::string bufferedKey;
    const auto syncBuffer = [](auto& buffer, std::string& buffered, const std::string& value) {
        if (buffered == value)
            return;
        std::snprintf(buffer.data(), buffer.size(), "%s", value.c_str());
        buffered = value;
    };
    syncBuffer(netHost, bufferedHost, g::inputDeviceNetHost);
    syncBuffer(netKey, bufferedKey, g::inputDeviceNetKey);

    const bool networkDevice = app::input::IsNetworkDeviceKind(selected);
    bool serialConfigValid = true;
    if (selected == DeviceKind::Makcu) {
        ImGui::TextDisabled("%s", KEVQ_TR("COM baud rate (0 = Auto)"));
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
        ImGui::InputInt("##makcu_baud", &g::inputDeviceMakcuBaud, 0, 0);
        serialConfigValid = g::inputDeviceMakcuBaud == 0 ||
            app::input::IsMakcuBaudRate(static_cast<uint32_t>(g::inputDeviceMakcuBaud));
        if (!serialConfigValid)
            ImGui::TextDisabled("%s", KEVQ_TR("Use 0 (Auto) or 115200–4000000 baud."));
    }
    if (networkDevice) {
        ImGui::Dummy(ImVec2(0.0f, 6.0f));
        if (ImGui::BeginTable(
                "##kmbox_network_endpoint",
                2,
                ImGuiTableFlags_SizingStretchProp)) {
            ImGui::TableSetupColumn("##host", ImGuiTableColumnFlags_WidthStretch, 3.0f);
            ImGui::TableSetupColumn("##port", ImGuiTableColumnFlags_WidthStretch, 1.0f);
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::TextDisabled("%s", KEVQ_TR("Device IP Address"));
            ImGui::TableSetColumnIndex(1);
            ImGui::TextDisabled("%s", KEVQ_TR("Device Port"));
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
            if (ImGui::InputTextWithHint(
                    "##kmbox_net_host",
                    "192.168.2.188",
                    netHost.data(),
                    netHost.size())) {
                g::inputDeviceNetHost = netHost.data();
                bufferedHost = g::inputDeviceNetHost;
            }
            ImGui::TableSetColumnIndex(1);
            ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
            if (ImGui::InputInt(
                    "##kmbox_net_port",
                    &g::inputDeviceNetPort,
                    0,
                    0)) {
                g::inputDeviceNetPort = std::clamp(
                    g::inputDeviceNetPort,
                    0,
                    65535);
            }
            ImGui::EndTable();
        }

        ImGui::TextDisabled("%s", KEVQ_TR("Device UUID"));
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
        if (ImGui::InputTextWithHint(
                "##kmbox_net_key",
                "A1B2C3D4",
                netKey.data(),
                netKey.size(),
                ImGuiInputTextFlags_CharsHexadecimal)) {
            g::inputDeviceNetKey = netKey.data();
            bufferedKey = g::inputDeviceNetKey;
        }
    }

    const uint16_t networkPort = static_cast<uint16_t>(
        std::clamp(g::inputDeviceNetPort, 0, 65535));
    const bool networkConfigValid =
        !networkDevice ||
        app::input::IsValidKmBoxNetworkConfig(
            g::inputDeviceNetHost,
            networkPort,
            g::inputDeviceNetKey);
    static bool s_hasAppliedNetConfig = false;
    static std::string s_lastAppliedNetHost;
    static uint16_t s_lastAppliedNetPort = 0;
    static std::string s_lastAppliedNetKey;
    if (!s_hasAppliedNetConfig ||
        s_lastAppliedNetHost != g::inputDeviceNetHost ||
        s_lastAppliedNetPort != networkPort ||
        s_lastAppliedNetKey != g::inputDeviceNetKey) {
        app::input::SetKmBoxNetConfig({
            g::inputDeviceNetHost,
            networkPort,
            g::inputDeviceNetKey
        });
        s_lastAppliedNetHost = g::inputDeviceNetHost;
        s_lastAppliedNetPort = networkPort;
        s_lastAppliedNetKey = g::inputDeviceNetKey;
        s_hasAppliedNetConfig = true;
    }

    if (networkDevice) {
        const ImVec4 validationColor = networkConfigValid
            ? ImVec4(0.82f, 0.82f, 0.84f, 1.0f)
            : ImVec4(0.96f, 0.36f, 0.31f, 1.0f);
        ImGui::Dummy(ImVec2(0.0f, 2.0f));
        ImGui::TextColored(
            validationColor,
            "%s",
            KEVQ_TR(networkConfigValid
                ? "Network settings ready"
                : "Enter a valid IP, port, and UUID"));
    }

    const app::input::DeviceStatus status = app::input::GetDeviceStatus();
    const char* stateText = "Not connected";
    ImVec4 stateColor(0.96f, 0.36f, 0.31f, 1.0f);
    switch (status.state) {
    case ConnectionState::Connecting:
        stateText = "Connecting...";
        stateColor = ImVec4(0.95f, 0.72f, 0.25f, 1.0f);
        break;
    case ConnectionState::Testing:
        stateText = "Testing movement...";
        stateColor = ImVec4(0.74f, 0.74f, 0.76f, 1.0f);
        break;
    case ConnectionState::Connected:
        stateText = "Connected";
        stateColor = ImVec4(0.82f, 0.82f, 0.84f, 1.0f);
        break;
    case ConnectionState::Error:
        stateColor = ImVec4(0.96f, 0.36f, 0.31f, 1.0f);
        switch (status.error) {
        case DeviceError::NotFound: stateText = "Input device was not found"; break;
        case DeviceError::PortUnavailable: stateText = "Serial port is unavailable"; break;
        case DeviceError::ConfigureFailed: stateText = "Serial port setup failed"; break;
        case DeviceError::HandshakeFailed: stateText = "Device handshake failed"; break;
        case DeviceError::IoFailure: stateText = "Device communication failed"; break;
        case DeviceError::Disconnected: stateText = "Device disconnected"; break;
        case DeviceError::InvalidConfiguration: stateText = "Invalid network settings"; break;
        case DeviceError::NetworkTimeout: stateText = "Network device did not respond"; break;
        case DeviceError::Unsupported: stateText = "Backend is not available yet"; break;
        default: stateText = "Connection failed"; break;
        }
        break;
    default:
        break;
    }

    ImGui::Dummy(ImVec2(0.0f, 3.0f));
    ImGui::TextDisabled("%s", KEVQ_TR("Status"));
    ImGui::SameLine();
    const ImVec2 dotCursor = ImGui::GetCursorScreenPos();
    const float dotRadius = 4.0f;
    ImGui::GetWindowDrawList()->AddCircleFilled(
        ImVec2(dotCursor.x + dotRadius, dotCursor.y + ImGui::GetTextLineHeight() * 0.5f),
        dotRadius,
        ImGui::GetColorU32(stateColor));
    ImGui::Dummy(ImVec2(dotRadius * 2.0f + 3.0f, ImGui::GetTextLineHeight()));
    ImGui::SameLine();
    ImGui::TextColored(stateColor, "%s", KEVQ_TR(stateText));

    if (!status.port.empty()) {
        ImGui::TextDisabled(
            "%s: %s",
            KEVQ_TR(networkDevice
                ? "Network Endpoint"
                : "Detected Port"),
            status.port.c_str());
    }
    if (status.systemError != 0) {
        ImGui::TextDisabled(
            "%s: %u",
            KEVQ_TR("System Error"),
            status.systemError);
    }
    if (selected == DeviceKind::Makcu && status.serialBaudRate != 0)
        ImGui::TextDisabled("COM: %u baud", status.serialBaudRate);

    ImGui::Dummy(ImVec2(0.0f, 5.0f));
    const float availableWidth = ImGui::GetContentRegionAvail().x;
    const bool busy =
        status.state == ConnectionState::Connecting ||
        status.state == ConnectionState::Testing;
    if (status.state == ConnectionState::Connected) {
        constexpr float kButtonGap = 8.0f;
        const float buttonWidth = (availableWidth - kButtonGap) * 0.5f;
        if (ui::widgets::Button(KEVQ_TR("Disconnect Device"), ImVec2(buttonWidth, 32.0f))) {
            if (app::input::RequestDisconnect())
                statusSink.SetStatus("Input device disconnected.");
        }
        ImGui::SameLine(0.0f, kButtonGap);
        if (ui::widgets::Button(KEVQ_TR("Test Movement"), ImVec2(buttonWidth, 32.0f))) {
            if (app::input::RequestMovementTest())
                statusSink.SetStatus("Movement test started.");
        }
    } else {
        ImGui::BeginDisabled(busy || !networkConfigValid || !serialConfigValid);
        const char* buttonText = busy ? "Please wait..." : "Connect";
        if (ui::widgets::Button(KEVQ_TR(buttonText), ImVec2(availableWidth, 32.0f))) {
            const uint32_t baud = selected == DeviceKind::Makcu
                ? static_cast<uint32_t>(g::inputDeviceMakcuBaud) : 0;
            if (app::input::RequestConnectAndTest(baud))
                statusSink.SetStatus("Input device connection requested.");
        }
        ImGui::EndDisabled();
    }
}

void ui::tabs::settings_sections::RenderScreenSection()
{
    ui::widgets::SectionTitle("Window & Display");
    ImGui::TextUnformatted(KEVQ_TR("Current Overlay Size"));
    const float space = ImGui::GetContentRegionAvail().x;
    if (space >= 235) ImGui::SameLine(ImGui::GetWindowWidth()-116);
    ImGui::TextDisabled("%d x %d", g::screenWidth, g::screenHeight);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s",KEVQ_TR("Output size follows the selected overlay monitor/window."));
    ImGui::Spacing();
    ImGui::TextDisabled("%s", KEVQ_TR("Overlay Monitor"));
    static std::vector<std::string> s_cachedMonitors;
    static double s_lastMonitorRefreshTime = -10.0;
    const double nowUiTime = ImGui::GetTime();
    if (s_cachedMonitors.empty() || nowUiTime < s_lastMonitorRefreshTime ||
        nowUiTime - s_lastMonitorRefreshTime >= 1.0) {
        s_cachedMonitors = overlay::GetMonitorNames();
        if (s_cachedMonitors.empty())
            s_cachedMonitors.push_back(KEVQ_TR("Primary Monitor (Default)"));
        s_lastMonitorRefreshTime = nowUiTime;
    }
    const std::vector<std::string>& monitors = s_cachedMonitors;
    const char* currentMonitorName = KEVQ_TR("Primary Monitor (Default)");
    if (g::overlayMonitorIndex >= 0 && g::overlayMonitorIndex < static_cast<int>(monitors.size())) {
        currentMonitorName = monitors[g::overlayMonitorIndex].c_str();
    }
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
    if (ui::widgets::BeginMenuList("##overlay_monitor", currentMonitorName)) {
        for (int i = 0; i < static_cast<int>(monitors.size()); ++i) {
            const bool selected = (i == g::overlayMonitorIndex);
            if (ImGui::Selectable(monitors[i].c_str(), selected)) {
                g::overlayMonitorIndex = i;
            }
            if (selected)
                ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    }


    ui::widgets::ToggleRow("vsync", "VSync", &g::vsyncEnabled);
    if (!g::vsyncEnabled) {
        ui::widgets::SliderIntRow("fps_limit", "FPS Limit", &g::fpsLimit, 0, 500, g::fpsLimit == 0 ? "Unlimited" : "%d");
    }
    if (ui::widgets::Disclosure(KEVQ_TR("Screen mapping")))
        ui::RenderScreenMappingControls();
}

void ui::tabs::settings_sections::RenderDebugWindow(bool* open)
{
    ImGui::SetNextWindowSize(ImVec2(430.0f, 500.0f), ImGuiCond_FirstUseEver);
    const ui::widgets::PanelStyle panelStyle;
    if (!ui::widgets::BeginPanel(KEVQ_TR("Debug Statistics"), open)) {
        ImGui::End();
        return;
    }

    using State = esp::SubsystemHealthState;
    const auto msFromUs = [](uint64_t us) { return static_cast<float>(us) / 1000.0f; };
    const auto percentOf = [](uint64_t value, uint64_t count) {
        return count == 0 ? 0.0 : 100.0 * static_cast<double>(value) / static_cast<double>(count);
    };
    const auto snapshotAge = [&](const esp::DebugStats& stats) {
        return stats.uptimeUs > stats.lastPublishUs && stats.lastPublishUs != 0
            ? msFromUs(stats.uptimeUs - stats.lastPublishUs) : 0.0f;
    };
    const auto subsystemStateLabel = [](State state) {
        switch (state) {
        case State::Healthy: return "healthy";
        case State::Degraded: return "degraded";
        case State::Failed: return "failed";
        default: return "unknown";
        }
    };
    const auto warmupStateLabel = [](esp::SceneWarmupState state) {
        switch (state) {
        case esp::SceneWarmupState::ColdAttach: return "cold_attach";
        case esp::SceneWarmupState::SceneTransition: return "scene_transition";
        case esp::SceneWarmupState::HierarchyWarming: return "hierarchy_warming";
        case esp::SceneWarmupState::Stable: return "stable";
        case esp::SceneWarmupState::Recovery: return "recovery";
        default: return "unknown";
        }
    };
    const auto gameStatusLabel = [](const esp::DmaHealthStats& health) {
        if (health.gameStatus == esp::GameStatus::WaitCs2) return "Waiting for CS2";
        return health.gameStatus == esp::GameStatus::Ok ? "OK" : "Unknown";
    };
    const auto bombLabel = [](const esp::DebugStats& debug) {
        if (debug.bombPlanted) return "Planted";
        if (debug.bombDropped) return "Dropped";
        if (debug.bombCarried) return "Carried";
        return "Hidden";
    };
    enum Metric : size_t {
        Cycle, SnapshotAge, CameraAge, WorldAge, Engine, Base, Player, Commit,
        Aux, Inventory, Bones, Bomb, World, Camera, MetricCount
    };
    static double s_lastCopyTime = 0.0;
    struct Display {
        esp::DebugStats debug;
        double sampledAt = -1.0;
        double readoutAt = -1.0;
        std::array<bool, MetricCount> available{};
        std::array<ui::debug_display::MetricAnimation, MetricCount> metrics{};
        std::array<float, MetricCount> readoutUs{};
    };
    static Display ui;
    const double now = ImGui::GetTime();
    const double sampleAge = now - ui.sampledAt;
    if (ui.sampledAt < 0.0 || sampleAge >= 0.05 || sampleAge < 0.0) {
        const auto debug = esp::GetDebugPanelStats();
        const bool active = debug.engineResolved && debug.engineInGame && !debug.engineMenu;
        const bool wasActive = ui.debug.engineResolved && ui.debug.engineInGame && !ui.debug.engineMenu;
        const auto& interval = debug.stageWindow.display;
        const bool validInterval = interval.samples != 0 && interval.scene == debug.sceneEpoch &&
            interval.live == active && debug.stageWindow.sampledAtUs != 0 &&
            (debug.uptimeUs <= debug.stageWindow.sampledAtUs ||
                debug.uptimeUs - debug.stageWindow.sampledAtUs <= 3 * esp::worker::kSlowCycleSnapshotIntervalUs);
        std::array<bool, MetricCount> available{};
        available.fill(validInterval);
        available[SnapshotAge] = active && debug.lastPublishUs != 0 && debug.lastPublishUs <= debug.uptimeUs;
        available[CameraAge] = active && debug.liveViewValid;
        available[WorldAge] = active && debug.worldScanAgeUs != 0;
        available[Camera] = active && debug.cameraReadsEnabled && debug.camera.sampleCount10s != 0;
        const bool reset = ui.sampledAt < 0.0 || sampleAge < 0.0 || sampleAge > 1.0 ||
            debug.sceneEpoch != ui.debug.sceneEpoch || active != wasActive ||
            debug.uptimeUs < ui.debug.uptimeUs || debug.dataWorkerTargetHz != ui.debug.dataWorkerTargetHz;
        std::array<float, MetricCount> sample{};
        if (validInterval) {
            const auto& [engine, base, players, commit, aux, inventory, bones, world,
                         bomb, enrichment, refresh, outside] = interval.lanes;
            sample[Cycle] = interval.Mean(interval.totalUs);
            sample[Engine] = interval.Mean(engine);
            if (active) {
                sample[Base] = interval.Mean(base);
                sample[Player] = interval.Mean(players);
                sample[Commit] = interval.Mean(commit + enrichment);
                sample[Aux] = interval.Mean(aux);
                sample[Inventory] = interval.Mean(inventory);
                sample[Bones] = interval.Mean(bones);
                sample[Bomb] = interval.Mean(bomb);
                sample[World] = interval.Mean(world);
            }
        }
        if (active) {
            sample[SnapshotAge] = debug.lastPublishUs > 0 && debug.uptimeUs > debug.lastPublishUs
                ? static_cast<float>(debug.uptimeUs - debug.lastPublishUs) : 0.0f;
            sample[CameraAge] = static_cast<float>(debug.cameraViewAgeUs);
            sample[WorldAge] = static_cast<float>(debug.worldScanAgeUs);
            sample[Camera] = debug.cameraReadsEnabled ? static_cast<float>(debug.camera.displayAvgUs) : 0.0f;
        }
        for (size_t i = 0; i < sample.size(); ++i) {
            const float target = sample[i];
            if (!available[i])
                continue;
            if (reset || !ui.available[i])
                ui.metrics[i].Reset(target);
            else
                ui.metrics[i].SetTarget(target);
        }
        if (reset || available != ui.available)
            ui.readoutAt = -1.0;
        ui.available = available;
        ui.debug = debug;
        ui.sampledAt = now;
    }
    const float dt = ImGui::GetIO().DeltaTime;
    for (size_t i = 0; i < ui.metrics.size(); ++i) {
        if (!ui.available[i]) continue;
        float tau = 0.50f;
        switch (i) {
        case Cycle: case Bomb: tau = 0.44f; break;
        case SnapshotAge: case CameraAge: tau = 1.25f; break;
        case WorldAge: tau = 0.55f; break;
        case World: tau = 0.52f; break;
        default: break;
        }
        ui.metrics[i].Advance(dt, tau);
    }
    const auto metricUs = [&](Metric metric) { return ui.metrics[metric].Value(); };
    if (ui.readoutAt < 0.0 || now - ui.readoutAt >= 0.10) {
        for (size_t i = 0; i < ui.metrics.size(); ++i)
            ui.readoutUs[i] = ui.metrics[i].Value();
        ui.readoutAt = now;
    }
    const auto metricMs = [&](Metric metric) { return ui.readoutUs[metric] / 1000.0f; };
    const auto& view = ui.debug;
    const float budgetUs = static_cast<float>(esp::DataCycleBudgetUs(view.dataWorkerTargetHz));
    const auto& state = view.dmaHealth;
    const ImVec4 good(0.82f, 0.82f, 0.84f, 1.0f);
    const ImVec4 warning(0.95f, 0.76f, 0.24f, 1.0f);
    const ImVec4 bad(1.0f, 0.40f, 0.30f, 1.0f);
    const ImVec4 unknown(0.62f, 0.62f, 0.66f, 1.0f);
    const auto subsystemColor = [&](State subsystem) {
        switch (subsystem) {
        case State::Healthy: return good;
        case State::Degraded: return warning;
        case State::Failed: return bad;
        default: return unknown;
        }
    };

    const float lineOriginX = ImGui::GetCursorPosX();
    const float lineWidth = ImGui::GetContentRegionAvail().x;
    const float right = ImGui::GetCursorScreenPos().x + lineWidth;
    const auto sameLineIfFits = [&](float width) {
        if (ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x + width <= right)
            ImGui::SameLine();
    };
    const auto inlineBadge = [&](const char* label, const char* text, const ImVec4& color) {
        ImGui::TextUnformatted(label);
        sameLineIfFits(ImGui::CalcTextSize(text).x);
        ImGui::TextColored(color, "%s", text);
    };
    const char* status = gameStatusLabel(state);
    const ImVec4 statusColor = state.gameStatus == esp::GameStatus::Ok ? good :
        state.gameStatus == esp::GameStatus::WaitCs2 ? warning : unknown;
    inlineBadge(KEVQ_TR("Status:"), app::localization::Get(status), statusColor);
    if (lineWidth >= 310.0f && ImGui::GetItemRectMax().x + 8.0f <= right - lineWidth + 102.0f)
        ImGui::SameLine(lineOriginX + 102.0f);
    inlineBadge(KEVQ_TR("Data:"), KEVQ_TR(state.workerRunning ? "Running" : "Stopped"),
        state.workerRunning ? good : bad);
    if (lineWidth >= 310.0f && ImGui::GetItemRectMax().x + 8.0f <= right - lineWidth + 197.0f)
        ImGui::SameLine(lineOriginX + 197.0f);
    inlineBadge(KEVQ_TR("Camera:"), KEVQ_TR(state.cameraWorkerRunning ? "Running" : "Stopped"),
        state.cameraWorkerRunning ? good : bad);
    ImGui::Separator();

    if (ui.available[Cycle]) {
        ImGui::Text(KEVQ_TR("Pipeline: %.2f / %.2f ms"), metricMs(Cycle), budgetUs / 1000.0f);
        const bool overBudget = ui.readoutUs[Cycle] > budgetUs;
        const char* budgetLabel = KEVQ_TR(overBudget ? "(over)" : "(ok)");
        sameLineIfFits(ImGui::CalcTextSize(budgetLabel).x);
        ImGui::TextColored(overBudget ? bad : ImVec4(0.82f, 0.82f, 0.84f, 1.0f), "%s", budgetLabel);
    } else {
        ImGui::TextDisabled(KEVQ_TR("Pipeline: -- / %.2f ms"), budgetUs / 1000.0f);
    }
    const auto ageText = [&](Metric metric) {
        std::array<char, 24> text{"--"};
        if (ui.available[metric])
            std::snprintf(text.data(), text.size(), "%.1f", metricMs(metric));
        return text;
    };
    ImGui::TextDisabled(KEVQ_TR("Freshness: Snap %s | Cam %s | World %s ms"),
        ageText(SnapshotAge).data(), ageText(CameraAge).data(), ageText(WorldAge).data());
    ImGui::TextUnformatted(KEVQ_TR("Subsystems:"));
    const auto renderSubsystem = [&](const char* prefix, State subsystem) {
        const char* label = app::localization::Get(subsystemStateLabel(subsystem));
        sameLineIfFits(ImGui::CalcTextSize(prefix).x + ImGui::GetStyle().ItemSpacing.x +
            ImGui::CalcTextSize(label).x);
        ImGui::TextDisabled("%s", prefix);
        sameLineIfFits(ImGui::CalcTextSize(label).x);
        ImGui::TextColored(subsystemColor(subsystem), "%s", label);
    };
    renderSubsystem("P", view.playersCore.state);
    renderSubsystem("C", view.cameraView.state);
    renderSubsystem("G", view.gamerulesMap.state);
    renderSubsystem("B", view.bones.state);
    renderSubsystem("W", view.world.state);
    ImGui::Separator();
    ImGui::Separator();
    ImGui::Dummy(ImVec2(0.0f, 2.0f));

    const auto blendColor = [](const ImVec4& from, const ImVec4& to, float weight) {
        return ImVec4(std::lerp(from.x, to.x, weight), std::lerp(from.y, to.y, weight),
            std::lerp(from.z, to.z, weight), std::lerp(from.w, to.w, weight));
    };
    const auto renderLane = [&](const char* label, float valueUs, float readoutMs, const char* detail,
                                bool available, bool bombStatus = false) {
        char value[32]{};
        if (available)
            std::snprintf(value, sizeof(value), "%6.2f ms", readoutMs);
        else {
            strcpy_s(value, "--");
            valueUs = 0.0f;
            if (!bombStatus) detail = "--";
        }
        const char* name = app::localization::Get(label);
        const float valueColumn = (std::max)(80.0f, ImGui::CalcTextSize(name).x + 8.0f);
        const float barColumn = (std::max)(160.0f, valueColumn + ImGui::CalcTextSize(value).x + 8.0f);
        ImGui::TextUnformatted(name);
        if (valueColumn + ImGui::CalcTextSize(value).x <= lineWidth)
            ImGui::SameLine(lineOriginX + valueColumn);
        ImGui::TextUnformatted(value);
        if (barColumn + 32.0f <= lineWidth)
            ImGui::SameLine(lineOriginX + barColumn);

        const float barWidth = (std::max)(0.0f, ImGui::GetContentRegionAvail().x - 12.0f);
        const float barHeight = (std::max)(1.0f, ImGui::GetTextLineHeight() - 2.0f);
        ImVec2 start = ImGui::GetCursorScreenPos();
        ImGui::Dummy(ImVec2(barWidth, barHeight));
        if (barWidth > 0.0f && ImGui::IsItemVisible()) {
            ImDrawList* dl = ImGui::GetWindowDrawList();
            const float inset = (std::min)(3.0f, barHeight * 0.2f);
            const ImVec2 end(start.x + barWidth, start.y + barHeight - inset);
            start.y += inset;
            const float rounding = (end.y - start.y) * 0.5f;
            const auto track = ImGui::GetColorU32(IM_COL32(40,40,43,255));
            dl->AddRectFilled(start, end, track, rounding);
            const float fillWidth = barWidth * std::clamp(valueUs / budgetUs, 0.0f, 1.0f);
            if (fillWidth > 0.0f) {
                const auto transition = [valueUs](float boundary, float halfWidth) {
                    const float t = std::clamp((valueUs - boundary + halfWidth) / (2.0f * halfWidth), 0.0f, 1.0f);
                    return t * t * (3.0f - 2.0f * t);
                };
                ImVec4 color = blendColor(ImVec4(0.82f, 0.82f, 0.84f, 0.92f),
                    ImVec4(0.86f, 0.76f, 0.24f, 0.92f), transition(500.0f, 120.0f));
                color = blendColor(color, ImVec4(0.95f, 0.62f, 0.24f, 0.92f), transition(1500.0f, 160.0f));
                color = blendColor(color, ImVec4(0.98f, 0.32f, 0.24f, 0.92f), transition(budgetUs, 160.0f));
                dl->AddRectFilled(start, ImVec2(start.x + fillWidth, end.y), ImGui::GetColorU32(color), rounding);
            }
            if (valueUs > budgetUs) {
                const float opacity = 0.95f * std::clamp((valueUs - budgetUs) / 180.0f, 0.0f, 1.0f);
                dl->AddRectFilled(ImVec2(end.x - (std::min)(6.0f, barWidth), start.y), end,
                    ImGui::GetColorU32(ImVec4(0.98f, 0.24f, 0.20f, opacity)), 2.0f);
            }
        }
        if (bombStatus) {
            ImGui::TextUnformatted(KEVQ_TR("Status:"));
            sameLineIfFits(ImGui::CalcTextSize(detail).x);
        }
        if (bombStatus && (view.bombPlanted || view.bombDropped || view.bombCarried))
            ImGui::TextColored(good, "%s", detail);
        else
            ImGui::TextDisabled("%s", detail);
    };
    char detail[192]{};
    std::snprintf(detail, sizeof(detail), KEVQ_TR("Engine %.2f | Base %.2f | Player %.2f | Commit %.2f"),
        metricMs(Engine), metricMs(Base), metricMs(Player), metricMs(Commit));
    renderLane("Core Data", metricUs(Engine) + metricUs(Base) + metricUs(Player) + metricUs(Commit),
        metricMs(Engine) + metricMs(Base) + metricMs(Player) + metricMs(Commit), detail, ui.available[Engine]);
    std::snprintf(detail, sizeof(detail), KEVQ_TR("Aux %.2f | Inv %.2f | Bones %.2f"),
        metricMs(Aux), metricMs(Inventory), metricMs(Bones));
    renderLane("Deferred", metricUs(Aux) + metricUs(Inventory) + metricUs(Bones),
        metricMs(Aux) + metricMs(Inventory) + metricMs(Bones), detail, ui.available[Aux]);
    std::snprintf(detail, sizeof(detail), KEVQ_TR("[ %s%s | src 0x%X | q %u ]"),
        app::localization::Get(view.bombPlanted && view.bombTicking ? "Ticking" : bombLabel(view)),
        view.bombBeingDefused ? KEVQ_TR(" | Defusing") : "",
        view.bombSourceFlags, static_cast<unsigned>(view.bombConfidence));
    renderLane("Bomb", metricUs(Bomb), metricMs(Bomb), detail, ui.available[Bomb], true);
    std::snprintf(detail, sizeof(detail), KEVQ_TR("Tick %.2f | Age %s ms | Markers %d"),
        metricMs(World), ageText(WorldAge).data(), view.worldMarkerCount);
    renderLane("World", metricUs(World), metricMs(World), detail, ui.available[World]);
    std::snprintf(detail, sizeof(detail), KEVQ_TR("Cycle %.2f"), metricMs(Camera));
    renderLane("Camera", metricUs(Camera), metricMs(Camera), detail, ui.available[Camera]);
    ImGui::Separator();

    ImGui::Text(KEVQ_TR("Players: %d | Budget: %d | Entities: %d"),
        view.activePlayers, view.playerSlotBudget, view.highestEntityIdx);
    if (state.dataWorkerStalled || state.recovering || state.recoveryRequested) {
        ImGui::Separator();
        ImGui::TextColored(warning, "%s", KEVQ_TR(state.dataWorkerStalled ? "Worker stalled" :
            state.recovering ? "DMA recovering" : "DMA recovery requested"));
    }
    ImGui::Dummy(ImVec2(0.0f, 8.0f));
    if (ui::widgets::Button(KEVQ_TR("Copy Diagnostics"), ImVec2(ImGui::GetContentRegionAvail().x, 30.0f))) {
        const auto debug = esp::GetDebugStats();
        const auto& health = debug.dmaHealth;
        const auto& st = debug.stages;
        const bool idleScene = debug.engineResolved && debug.engineMenu && !debug.engineInGame;
        const char* statusLabel = gameStatusLabel(health);
        const char* bombStateLabel = bombLabel(debug);
        const uint64_t sessionUptimeUs = debug.sessionUptimeUs > 0 ? debug.sessionUptimeUs : debug.uptimeUs;
        const float rawSnapshotAgeMs = snapshotAge(debug);
        const float rawCameraViewAgeMs = msFromUs(debug.cameraViewAgeUs);
        const float rawCameraLocalAgeMs = msFromUs(debug.cameraLocalPosAgeUs);
        const float rawWorldAgeMs = msFromUs(debug.worldScanAgeUs);
        const float workerLoopAgeMs = static_cast<float>(health.dataWorkerLoopAgeMs);
        const float workerInFlightAgeMs = static_cast<float>(health.dataWorkerInFlightAgeMs);
        const float worldTargetMs = msFromUs(debug.worldScanTargetIntervalUs);
        const float worldTickMs = msFromUs(st.worldScanUs);
        const float worldLastMs = msFromUs(st.worldScanLastUs);
        char line[1024] = {};
        std::string diagnostics;
        diagnostics.reserve(8192);
        std::snprintf(line, sizeof(line), "build version=%s stamp=%s overlay_px=%.0f/%.0f game_px=%d/%d\n",
            app::build_info::VersionTag().c_str(), app::build_info::DisplayStamp().c_str(),
            ImGui::GetIO().DisplaySize.x, ImGui::GetIO().DisplaySize.y,
            g::displaySettings.mapping.gameWidth, g::displaySettings.mapping.gameHeight);
        diagnostics += line;

        const char* dataQuality = "healthy";
        for (const auto* subsystem : { &debug.playersCore, &debug.cameraView,
                                      &debug.gamerulesMap, &debug.bones, &debug.world }) {
            if (subsystem->state == esp::SubsystemHealthState::Failed) {
                dataQuality = "failed";
                break;
            }
            if (subsystem->state == esp::SubsystemHealthState::Degraded)
                dataQuality = "degraded";
        }
        // Healthy reads of a single resolved pawn do not mean roster warmup
        // is complete. Idle scenes intentionally have no world/player data.
        if (debug.engineResolved && debug.engineMenu && !debug.engineInGame)
            dataQuality = "idle";
        else if (!debug.engineResolved)
            dataQuality = "unknown";
        else if (std::strcmp(dataQuality, "healthy") == 0 &&
                 debug.warmupState != esp::SceneWarmupState::Stable)
            dataQuality = "warming";

        std::snprintf(line, sizeof(line),
            "status=%s data_quality=%s data_worker=%s camera_worker=%s game_status=%d\n",
            statusLabel,
            dataQuality,
            health.workerRunning ? "running" : "stopped",
            health.cameraWorkerRunning ? "running" : "stopped",
            static_cast<int>(health.gameStatus));
        diagnostics += line;

        std::snprintf(line, sizeof(line),
            "worker loop_age_ms=%.1f in_flight=%d in_flight_age_ms=%.1f stalled=%d\n",
            workerLoopAgeMs,
            health.dataWorkerInFlight ? 1 : 0,
            workerInFlightAgeMs,
            health.dataWorkerStalled ? 1 : 0);
        diagnostics += line;

        std::snprintf(line, sizeof(line),
            "publishes=%llu snapshot_age_ms=%.1f camera_view=%s(%.1f) camera_local=%s(%.1f) snapshot_state=%s\n",
            static_cast<unsigned long long>(debug.publishCount),
            rawSnapshotAgeMs,
            idleScene ? "idle" : (debug.liveViewValid ? (debug.liveViewFresh ? "fresh" : "stale") : "invalid"),
            rawCameraViewAgeMs,
            idleScene ? "idle" : (debug.liveLocalPosValid ? (debug.liveLocalPosFresh ? "fresh" : "stale") : "invalid"),
            rawCameraLocalAgeMs,
            idleScene ? "idle_clear" : (!debug.engineResolved ? "unresolved" : "active"));
        diagnostics += line;

        std::snprintf(line, sizeof(line),
            "engine menu=%d ingame=%d max_clients=%d slot_budget=%d resolved=%d signon=%d background=%d\n",
            debug.engineMenu ? 1 : 0,
            debug.engineInGame ? 1 : 0,
            debug.engineMaxClients,
            debug.playerSlotBudget,
            debug.engineResolved ? 1 : 0,
            debug.engineSignOnState,
            debug.engineBackgroundMap ? 1 : 0);
        diagnostics += line;

        if (health.lastEngineReadFailure.action[0] != '\0') {
            std::snprintf(line, sizeof(line),
                "engine_last_read_failure age_ms=%llu stage=%s %s scope=historical\n",
                static_cast<unsigned long long>(health.lastEngineReadFailure.ageMs),
                health.lastEngineReadFailure.action, health.lastEngineReadFailure.reason);
            diagnostics += line;
        }

        std::snprintf(line, sizeof(line),
            "epochs scene=%llu map=%llu bomb=%llu warmup=%s warmup_age_ms=%.1f\n",
            static_cast<unsigned long long>(debug.sceneEpoch),
            static_cast<unsigned long long>(debug.mapEpoch),
            static_cast<unsigned long long>(debug.bombEpoch),
            warmupStateLabel(debug.warmupState),
            msFromUs(debug.warmupAgeUs));
        diagnostics += line;

        std::snprintf(line, sizeof(line),
            "publication_drops snapshot=%llu visibility=%llu camera=%llu settings_snapshot_reuse=%llu\n",
            static_cast<unsigned long long>(debug.publishDropCount),
            static_cast<unsigned long long>(debug.visibilityPublishDropCount),
            static_cast<unsigned long long>(debug.cameraPublishDropCount),
            static_cast<unsigned long long>(debug.settingsSnapshotReuseCount));
        diagnostics += line;

        auto resetKindLabel = [](esp::RuntimeResetKind kind) -> const char* {
            switch (kind) {
            case esp::RuntimeResetKind::None: return "none";
            case esp::RuntimeResetKind::Soft: return "soft";
            case esp::RuntimeResetKind::Hard: return "hard";
            default: return "unknown";
            }
        };

        std::snprintf(line, sizeof(line),
            "last_reset kind=%s published_clear=%d age_ms=%.1f reason=%s\n",
            resetKindLabel(debug.lastResetKind),
            debug.lastResetPublishedClearedSnapshot ? 1 : 0,
            msFromUs(debug.lastResetAgeUs),
            debug.lastResetReason[0] ? debug.lastResetReason : "none");
        diagnostics += line;

        double avgHandleCreateMs = 0.0;
        if (debug.dma.scatterHandleCreateCount > 0) {
            avgHandleCreateMs =
                (static_cast<double>(debug.dma.scatterHandleCreateTotalUs) / 1000.0) /
                static_cast<double>(debug.dma.scatterHandleCreateCount);
        }
        double avgHandleCloseMs = 0.0;
        if (debug.dma.scatterHandleCloseCount > 0) {
            avgHandleCloseMs =
                (static_cast<double>(debug.dma.scatterHandleCloseTotalUs) / 1000.0) /
                static_cast<double>(debug.dma.scatterHandleCloseCount);
        }
        std::snprintf(line, sizeof(line),
            "dma_handles session=%llu pid=%lu create_avg_ms=%.3f create_peak_ms=%.3f creates=%llu close_avg_ms=%.3f close_peak_ms=%.3f closes=%llu\n",
            static_cast<unsigned long long>(debug.dma.sessionGeneration),
            static_cast<unsigned long>(debug.dma.attachedProcessId),
            avgHandleCreateMs,
            static_cast<double>(debug.dma.scatterHandleCreatePeakUs) / 1000.0,
            static_cast<unsigned long long>(debug.dma.scatterHandleCreateCount),
            avgHandleCloseMs,
            static_cast<double>(debug.dma.scatterHandleClosePeakUs) / 1000.0,
            static_cast<unsigned long long>(debug.dma.scatterHandleCloseCount));
        diagnostics += line;

        std::snprintf(line, sizeof(line),
            "subsystems players=%s@%.1f/%u camera=%s@%.1f/%u gamerules=%s@%.1f/%u bones=%s@%.1f/%u world=%s@%.1f/%u mode=%s\n",
            subsystemStateLabel(debug.playersCore.state),
            msFromUs(debug.playersCore.lastGoodAgeUs),
            debug.playersCore.failureStreak,
            subsystemStateLabel(debug.cameraView.state),
            msFromUs(debug.cameraView.lastGoodAgeUs),
            debug.cameraView.failureStreak,
            subsystemStateLabel(debug.gamerulesMap.state),
            msFromUs(debug.gamerulesMap.lastGoodAgeUs),
            debug.gamerulesMap.failureStreak,
            subsystemStateLabel(debug.bones.state),
            msFromUs(debug.bones.lastGoodAgeUs),
            debug.bones.failureStreak,
            subsystemStateLabel(debug.world.state),
            msFromUs(debug.world.lastGoodAgeUs),
            debug.world.failureStreak,
            idleScene ? "idle" : (debug.engineResolved ? "active" : "unresolved"));
        diagnostics += line;

        std::snprintf(line, sizeof(line),
            "cycle_ms=%.2f recent_peak_ms=%.2f lifetime_peak_ms=%.2f schedule_skips_window=%llu current_stage_sum_ms=%.2f estimated_lane_peak_ms=%.2f budget_ms=%.2f data_hz=%d camera_hz=%d camera_reads=%d budget_kind=worker_target\n",
            msFromUs(debug.cycleUs),
            msFromUs(debug.recentMaxCycleUs),
            msFromUs(debug.maxCycleUs),
            static_cast<unsigned long long>(debug.deadlineMissCount),
            msFromUs(st.totalUs),
            msFromUs(st.totalHeldUs),
            msFromUs(esp::DataCycleBudgetUs(debug.dataWorkerTargetHz)),
            debug.dataWorkerTargetHz,
            debug.cameraWorkerTargetHz,
            debug.cameraReadsEnabled ? 1 : 0);
        diagnostics += line;

        std::snprintf(line, sizeof(line),
            "cycle_freq window_ms=%.0f samples=%llu p50_ms=%.2f p95_ms=%.2f p99_ms=%.2f over_budget=%llu(%.1f%%) over_5ms=%llu(%.1f%%) over_16ms=%llu(%.1f%%) percentiles=hdr_midpoints observed_hz=%.1f\n",
            msFromUs(debug.cycleWindowAgeUs),
            static_cast<unsigned long long>(debug.cycleSampleCount10s),
            msFromUs(debug.cycleP50Us),
            msFromUs(debug.cycleP95Us),
            msFromUs(debug.cycleP99Us),
            static_cast<unsigned long long>(debug.cycleOverBudgetCount10s),
            percentOf(debug.cycleOverBudgetCount10s, debug.cycleSampleCount10s),
            static_cast<unsigned long long>(debug.cycleOver5msCount10s),
            percentOf(debug.cycleOver5msCount10s, debug.cycleSampleCount10s),
            static_cast<unsigned long long>(debug.cycleOver16msCount10s),
            percentOf(debug.cycleOver16msCount10s, debug.cycleSampleCount10s),
            debug.cycleObservedHz);
        diagnostics += line;

        const auto& slow = debug.slowCycles;
        if (slow.count != 0) {
            std::snprintf(line, sizeof(line), "slow_cycles count=%llu window_ms=%.1f worst_ms=%.2f dominant_counts",
                static_cast<unsigned long long>(slow.count),
                msFromUs(slow.sampledAtUs >= slow.startUs ? slow.sampledAtUs - slow.startUs : 0u),
                msFromUs(slow.worstUs));
            diagnostics += line;
            for (size_t i = 0; i < slow.dominantCounts.size(); ++i) {
                if (slow.dominantCounts[i] == 0) continue;
                std::snprintf(line, sizeof(line), " %s=%llu", esp::worker::kSlowCycleLaneNames[i],
                    static_cast<unsigned long long>(slow.dominantCounts[i]));
                diagnostics += line;
            }
            diagnostics += '\n';
        }

        const char* playerCoreBatchQuality =
            debug.playerCoreBatchQuality == static_cast<uint8_t>(
                esp::data::PlayerCoreBatchDecision::Coherent)
                ? "coherent"
                : (debug.playerCoreBatchQuality == static_cast<uint8_t>(
                       esp::data::PlayerCoreBatchDecision::Degraded)
                       ? "degraded"
                       : "none");
        std::snprintf(line, sizeof(line),
            "player_pipeline controller_candidates=%d resolved=%d core_plausible=%d core_gen=%llu core_age_ms=%.1f core_batch=%s batch_holds_window=%llu identity_dedup=%d backlink_mismatch=%d stride=0x%X held_hierarchy=%d held_zero_pawn=%d held_core=%d core_anomaly_window=%llu recovered_window=%llu global_refresh_avoided_window=%llu unexpected_evictions_window=%llu expected_evictions_window=%llu\n",
            debug.playerControllerSlots,
            debug.playerResolvedSlots,
            debug.playerPlausibleCoreSlots,
            static_cast<unsigned long long>(debug.playerCoreGeneration),
            msFromUs(debug.playerCoreGenerationAgeUs),
            playerCoreBatchQuality,
            static_cast<unsigned long long>(debug.playerCoreBatchHoldCount10s),
            debug.playerDuplicateIdentityFiltered,
            debug.playerBacklinkMismatchCount,
            debug.entitySlotStride,
            debug.playerHierarchyHeldSlots,
            debug.playerZeroPawnHeldSlots,
            debug.playerCoreHeldSlots,
            static_cast<unsigned long long>(debug.playerCoreAnomalyCount10s),
            static_cast<unsigned long long>(debug.playerCoreRecoveredCount10s),
            static_cast<unsigned long long>(debug.playerCoreGlobalRefreshAvoidedCount10s),
            static_cast<unsigned long long>(debug.playerUnexpectedEvictionCount10s),
            static_cast<unsigned long long>(debug.playerExpectedEvictionCount10s));
        diagnostics += line;

        std::snprintf(line, sizeof(line),
            "stages_ms engine=%.2f base=%.2f player_hierarchy=%.2f player_core=%.2f player_repair=%.2f player_total=%.2f commit=%.2f player_aux=%.2f inventory=%.2f bones=%.2f bomb=%.2f world_tick=%.2f world_last=%.2f enrich=%.2f\n",
            msFromUs(st.engineUs),
            msFromUs(st.baseReadsUs),
            msFromUs(st.playerHierarchyUs),
            msFromUs(st.playerCoreUs),
            msFromUs(st.playerRepairUs),
            msFromUs(st.playerReadsUs),
            msFromUs(st.commitStateUs),
            msFromUs(st.playerAuxUs),
            msFromUs(st.inventoryUs),
            msFromUs(st.boneReadsUs),
            msFromUs(st.bombScanUs),
            worldTickMs,
            worldLastMs,
            msFromUs(st.commitEnrichUs));
        diagnostics += line;
        std::snprintf(line, sizeof(line), "enrichment_ms weapon=%.2f helmets=%.2f\n",
            msFromUs(st.weaponTelemetryUs), msFromUs(st.helmetReadsUs));
        diagnostics += line;

        std::snprintf(line, sizeof(line),
            "lane_last_ms player_aux=%.2f@%.1f inventory=%.2f@%.1f bones=%.2f@%.1f\n",
            msFromUs(st.playerAuxLastUs), msFromUs(st.playerAuxAgeUs),
            msFromUs(st.inventoryLastUs), msFromUs(st.inventoryAgeUs),
            msFromUs(st.boneReadsLastUs), msFromUs(st.boneReadsAgeUs));
        diagnostics += line;

        std::snprintf(line, sizeof(line),
            "bone_batch slots=%u pointer_slots=%u pointer_validate_ms=%.1f pose_ranges=%u bytes=%u joints=%d target_ms=%.1f spread_ticks=%d\n",
            st.bonePoseSlots,
            st.bonePointerValidationSlots,
            static_cast<double>(esp::data::kBonePointerValidationUs) / 1000.0,
            st.bonePoseRanges,
            st.bonePoseBytes,
            esp::data::kBoneReadTransformCount,
            static_cast<double>(esp::intervals::kBoneReadsUs) / 1000.0,
            esp::data::kBoneReadSpreadTicks);
        diagnostics += line;

        std::snprintf(line, sizeof(line),
            "world_scan age_ms=%.1f target_ms=%.1f markers=%d tracked=%d candidates=%d utility=%d classified=%d identity_pending=%d active_players=%d entity_range=%d\n",
            rawWorldAgeMs,
            worldTargetMs,
            debug.worldMarkerCount,
            debug.worldTrackedEntityCount,
            debug.worldCandidateCount,
            debug.worldUtilityCandidateCount,
            debug.worldClassifiedCandidateCount,
            debug.worldIdentityPendingCount,
            debug.activePlayers,
            debug.highestEntityIdx);
        diagnostics += line;

        std::snprintf(line, sizeof(line),
            "world_quality totals_since_reset capacity_drops=%llu read_gap_holds=%llu position_read_misses=%llu\n",
            static_cast<unsigned long long>(debug.worldMarkerCapacityDrops),
            static_cast<unsigned long long>(debug.worldMarkerReadGapHolds),
            static_cast<unsigned long long>(debug.worldPositionReadMisses));
        diagnostics += line;

        std::snprintf(line, sizeof(line),
            "world_reads last_scan entities=%u details=%u identities=%u names=%u esp=%d webradar=%d utility=%d due=%d offsets_identity/smoke/inferno=%d/%d/%d\n",
            static_cast<unsigned>(debug.worldReadCounts & 0xFFFFu),
            static_cast<unsigned>((debug.worldReadCounts >> 16) & 0xFFFFu),
            static_cast<unsigned>((debug.worldReadCounts >> 32) & 0xFFFFu),
            static_cast<unsigned>((debug.worldReadCounts >> 48) & 0xFFFFu),
            (debug.worldReadDemand & 1u) != 0u, (debug.worldReadDemand & 2u) != 0u,
            (debug.worldReadDemand & 4u) != 0u, (debug.worldReadDemand & 8u) != 0u,
            (debug.worldReadDemand & 16u) != 0u, (debug.worldReadDemand & 32u) != 0u,
            (debug.worldReadDemand & 64u) != 0u);
        diagnostics += line;

        std::snprintf(line, sizeof(line),
            "world_inferno last_utility_scan classified=%u positioned=%u tick=%u count=%u burning_read=%u burning=%u emitted=%u offsets_tick/life/count/positions/burning/post=0x%02X fallback_probed=%u fallback_qualified=%u\n",
            static_cast<unsigned>(debug.worldInfernoReads & 0xFFu),
            static_cast<unsigned>((debug.worldInfernoReads >> 8) & 0xFFu),
            static_cast<unsigned>((debug.worldInfernoReads >> 16) & 0xFFu),
            static_cast<unsigned>((debug.worldInfernoReads >> 24) & 0xFFu),
            static_cast<unsigned>((debug.worldInfernoReads >> 32) & 0xFFu),
            static_cast<unsigned>((debug.worldInfernoReads >> 40) & 0xFFu),
            static_cast<unsigned>((debug.worldInfernoReads >> 48) & 0xFFu),
            static_cast<unsigned>((debug.worldInfernoReads >> 56) & 0xFFu),
            static_cast<unsigned>(debug.worldInfernoProbes & 0xFFFFu),
            static_cast<unsigned>(debug.worldInfernoProbes >> 16));
        diagnostics += line;

        std::snprintf(line, sizeof(line),
            "player_core_rejections incomplete_mask=0x%llX invalid_values_mask=0x%llX\n",
            static_cast<unsigned long long>(debug.playerCoreIncompleteMask),
            static_cast<unsigned long long>(debug.playerCoreInvalidMask));
        diagnostics += line;

        const auto& flags = debug.playerFlags;
        const auto flagNowUs = esp::GetSnapshotTimeUs();
        const double flagAgeMs = flags.sampledAtUs && flagNowUs >= flags.sampledAtUs
            ? static_cast<double>(flagNowUs - flags.sampledAtUs) / 1000.0 : -1.0;
        std::snprintf(line, sizeof(line),
            "player_flags requested_mask=0x%X order=scope/defuse/blind fresh=%d/%d/%d active=%d/%d/%d published=%d/%d/%d age_ms=%.1f flash_slot=%d bang=%.3f duration=%.3f game_time=%.3f clock_fresh=%d\n",
            flags.requestedMask, flags.fresh[0], flags.fresh[1], flags.fresh[2],
            flags.active[0], flags.active[1], flags.active[2],
            flags.published[0], flags.published[1], flags.published[2], flagAgeMs,
            flags.flashSlot, flags.flashBangTime, flags.flashDuration, flags.gameTime,
            flags.gameTimeFresh ? 1 : 0);
        diagnostics += line;

        const auto visibilityState = esp::data::ResolveVisibilityDiagnosticState(
            debug.visibilityEnabled,
            debug.activePlayers,
            debug.visibilityLocalMaskResolved,
            debug.visibilityFreshSlots,
            debug.visibilityCommitAgeUs);
        const char* visibilityStateName =
            visibilityState == esp::data::VisibilityDiagnosticState::Disabled ? "disabled" :
            visibilityState == esp::data::VisibilityDiagnosticState::Healthy ? "healthy" :
            visibilityState == esp::data::VisibilityDiagnosticState::Unavailable ? "unavailable" :
            visibilityState == esp::data::VisibilityDiagnosticState::Stale ? "stale" :
            "waiting";
        std::snprintf(line, sizeof(line),
            "visibility state=%s fresh=%d visible=%d mask=%d crosshair=%d age_ms=%.1f local_mask=%d\n",
            visibilityStateName,
            debug.visibilityFreshSlots,
            debug.visibilityVisibleSlots,
            debug.visibilityMaskSlots,
            debug.visibilityCrosshairSlot,
            msFromUs(debug.visibilityCommitAgeUs),
            debug.visibilityLocalMaskResolved ? 1 : 0);
        diagnostics += line;

        std::snprintf(line, sizeof(line),
            "camera_ms cycle=%.2f recent_peak=%.2f lifetime_peak=%.2f window_ms=%.0f p50=%.2f p95=%.2f p99=%.2f schedule_skips_window=%llu samples_window=%llu over_budget=%llu(%.1f%%) over_5ms=%llu(%.1f%%) over_16ms=%llu(%.1f%%) overlay_ms frame=%.2f lifetime_peak=%.2f sync=%.2f draw=%.2f present=%.2f pacing_wait=%.2f\n",
            msFromUs(debug.camera.cycleUs),
            msFromUs(debug.camera.recentMaxCycleUs),
            msFromUs(debug.camera.maxCycleUs),
            msFromUs(debug.camera.recentWindowAgeUs),
            msFromUs(debug.camera.p50Us),
            msFromUs(debug.camera.p95Us),
            msFromUs(debug.camera.p99Us),
            static_cast<unsigned long long>(debug.camera.deadlineMissCount),
            static_cast<unsigned long long>(debug.camera.sampleCount10s),
            static_cast<unsigned long long>(debug.camera.overBudgetCount10s),
            percentOf(debug.camera.overBudgetCount10s, debug.camera.sampleCount10s),
            static_cast<unsigned long long>(debug.camera.over5msCount10s),
            percentOf(debug.camera.over5msCount10s, debug.camera.sampleCount10s),
            static_cast<unsigned long long>(debug.camera.over16msCount10s),
            percentOf(debug.camera.over16msCount10s, debug.camera.sampleCount10s),
            msFromUs(debug.overlay.frameUs),
            msFromUs(debug.overlay.maxFrameUs),
            msFromUs(debug.overlay.syncUs),
            msFromUs(debug.overlay.drawUs),
            msFromUs(debug.overlay.presentUs),
            msFromUs(debug.overlay.pacingWaitUs));
        diagnostics += line;
        std::snprintf(line, sizeof(line),
            "graphics recoveries=%llu last_error=0x%08X\n",
            static_cast<unsigned long long>(debug.overlay.graphicsRecoveries),
            static_cast<unsigned>(debug.overlay.graphicsLastError));
        diagnostics += line;
        if (debug.spectatorListActive) {
            std::snprintf(line, sizeof(line),
                "spectator_list shown=%u candidates=%u resolved=%u held=%u poll_age_ms=%.1f poll_ms=%.2f\n",
                debug.spectatorsShown, debug.spectatorCandidates, debug.spectatorResolved, debug.spectatorHeld,
                debug.spectatorPollAgeUs == UINT64_MAX ? -1.0f : msFromUs(debug.spectatorPollAgeUs),
                msFromUs(debug.spectatorPollUs));
            diagnostics += line;
        }
        const auto overlayHistory = overlay::GetPerfStats();
        std::snprintf(line, sizeof(line), "menu_cpu_us visible=%d frame=%llu age_ms=%.1f open/p50/p95/p99/max",
            overlayHistory.visible ? 1 : 0, static_cast<unsigned long long>(overlayHistory.history.framesRecorded),
            overlayHistory.LastFrameAgeUs() < 0 ? -1.0 : static_cast<double>(overlayHistory.LastFrameAgeUs()) / 1000.0);
        diagnostics += line;
        for (size_t i = 0; i < overlayHistory.menu.tabs.size(); ++i) {
            const auto& tab = overlayHistory.menu.tabs[i];
            if (!tab.visits)
                continue;
            std::snprintf(line, sizeof(line), " %s=%llu/%llu/%llu/%llu/%llu(n=%llu)",
                ::ui::metrics::kTabs[i].data(), static_cast<unsigned long long>(tab.lastOpenUs),
                static_cast<unsigned long long>(tab.p50Us), static_cast<unsigned long long>(tab.p95Us),
                static_cast<unsigned long long>(tab.p99Us), static_cast<unsigned long long>(tab.maxUs),
                static_cast<unsigned long long>(tab.samples));
            diagnostics += line;
        }
        diagnostics += '\n';
        for (const auto& entry : {std::pair{"worst", overlayHistory.history.worst},
                                  std::pair{"last_slow", overlayHistory.history.lastSlow}}) {
            const auto& timing = entry.second;
            if (timing.timestampUs == 0)
                continue;
            std::snprintf(line, sizeof(line),
                "overlay_%s age_ms=%.1f frame_ms=%.2f messages_ms=%.2f sync_ms=%.2f draw_ms=%.2f present_ms=%.2f pacing_ms=%.2f other_ms=%.2f menu_build_ms=%.3f slow_frames=%llu pacing_timeouts=%llu scope=historical\n",
                entry.first,
                overlayHistory.sampledAtUs >= timing.timestampUs
                    ? msFromUs(overlayHistory.sampledAtUs - timing.timestampUs) : -1.0,
                msFromUs(timing.frameUs), msFromUs(timing.messagesUs), msFromUs(timing.syncUs),
                msFromUs(timing.drawUs), msFromUs(timing.presentUs), msFromUs(timing.pacingWaitUs),
                msFromUs(timing.unaccountedUs), msFromUs(timing.menuUs),
                static_cast<unsigned long long>(overlayHistory.history.slowFrames),
                static_cast<unsigned long long>(overlayHistory.history.pacingTimeouts));
            diagnostics += line;
        }

        std::snprintf(line, sizeof(line),
            "bomb state=%s planted=%d ticking=%d dropped=%d drop_confirmed=%d carried=%d defusing=%d bounds=%d source=0x%X raw=0x%X meta_due=%d meta_ok=%d meta_fresh=%d confidence=%u defuser_slot=%d blow_left_ms=%d defuse_left_ms=%d\n",
            bombStateLabel,
            debug.bombPlanted ? 1 : 0,
            debug.bombTicking ? 1 : 0,
            debug.bombDropped ? 1 : 0,
            debug.bombDropped &&
                    debug.bombConfidence >=
                        esp::data::kDroppedC4ConfirmedScore
                ? 1
                : 0,
            debug.bombCarried ? 1 : 0,
            debug.bombBeingDefused ? 1 : 0,
            debug.bombBoundsValid ? 1 : 0,
            debug.bombSourceFlags,
            debug.bombRawFlags,
            (debug.bombRawFlags & (1u << 11)) != 0u ? 1 : 0,
            (debug.bombRawFlags & (1u << 12)) != 0u ? 1 : 0,
            (debug.bombRawFlags & (1u << 18)) != 0u ? 1 : 0,
            static_cast<unsigned>(debug.bombConfidence),
            debug.bombDefuserSlot,
            debug.bombBlowLeftMs,
            debug.bombDefuseLeftMs);
        diagnostics += line;

        std::snprintf(line, sizeof(line),
            "bomb_inputs planted_global_rva=0x%llX entity_resolved=%d render_enabled=%d time_enabled=%d menu_open=%d show_with_menu=%d\n",
            static_cast<unsigned long long>(runtime_offsets::Get().dwPlantedC4),
            (debug.bombRawFlags & (1u << 2)) != 0u ? 1 : 0,
            g::espBombInfo ? 1 : 0,
            g::espBombTime ? 1 : 0,
            g::menuOpen ? 1 : 0,
            g::espBombTimerShowWithMenu ? 1 : 0);
        diagnostics += line;

        std::snprintf(line, sizeof(line),
            "bomb_position valid=%d age_ms=%.1f cached=%d\n",
            debug.bombPositionValid ? 1 : 0,
            debug.bombPositionValid ? msFromUs(debug.bombPositionAgeUs) : -1.0,
            (debug.bombSourceFlags & esp::data::kBombCachedPositionSources) != 0u ? 1 : 0);
        diagnostics += line;

        const uint64_t dropPublication = debug.bombDropPublicationDebug;
        std::snprintf(line, sizeof(line),
            "bomb_drop_gate reason=%s samples=%u/%d lookup=%u ordinal=%u candidate_valid=%d identity_valid=%d sample_fresh=%d\n",
            esp::data::DroppedC4PublicationStatusName(
                static_cast<esp::data::DroppedC4PublicationStatus>(dropPublication & 0xFFu)),
            static_cast<unsigned>((dropPublication >> 8) & 0xFFu),
            esp::data::kWeaponC4CandidateConfirmSamples,
            static_cast<unsigned>((dropPublication >> 16) & 0xFFu),
            static_cast<unsigned>(dropPublication >> 32),
            (dropPublication & (1ull << 24)) != 0 ? 1 : 0,
            (dropPublication & (1ull << 25)) != 0 ? 1 : 0,
            (dropPublication & (1ull << 26)) != 0 ? 1 : 0);
        diagnostics += line;

        std::snprintf(line, sizeof(line),
            "dma ok=%llu degraded=%llu fail=%llu consec_degraded=%u consec_fail=%u recoveries=%llu recovering=%d recovery_requested=%d recovery_age_ms=%llu last_success_age_ms=%llu\n",
            static_cast<unsigned long long>(health.totalSuccesses),
            static_cast<unsigned long long>(health.totalDegraded),
            static_cast<unsigned long long>(health.totalFailures),
            health.consecutiveDegraded,
            health.consecutiveFailures,
            static_cast<unsigned long long>(health.totalRecoveries),
            health.recovering ? 1 : 0,
            health.recoveryRequested ? 1 : 0,
            static_cast<unsigned long long>(health.recoveryRequestAgeMs),
            static_cast<unsigned long long>(health.lastSuccessAgeMs));
        diagnostics += line;

        std::snprintf(line, sizeof(line),
            "dma_cache mode=%s verified=%d background_refresh=%d nocache_reads=1 library_read_cache_ms=%llu tlb_ms=%llu process_partial_ms=%llu process_full_ms=%llu slow_estimate_ms=%llu\n",
            esp::recovery::DmaCacheModeName(static_cast<esp::DmaCacheMode>(debug.dma.cacheMode)),
            debug.dma.cacheProfileVerified ? 1 : 0,
            debug.dma.backgroundRefreshEnabled ? 1 : 0,
            static_cast<unsigned long long>(debug.dma.readCacheIntervalMs),
            static_cast<unsigned long long>(debug.dma.tlbCacheIntervalMs),
            static_cast<unsigned long long>(debug.dma.processPartialIntervalMs),
            static_cast<unsigned long long>(debug.dma.processFullIntervalMs),
            static_cast<unsigned long long>(debug.dma.estimatedSlowIntervalMs));
        diagnostics += line;

        double avgScatterMs = 0.0;
        if (debug.dma.executeScatterCount > 0) {
            avgScatterMs = (static_cast<double>(debug.dma.executeScatterTotalUs) / 1000.0) / static_cast<double>(debug.dma.executeScatterCount);
        }
        std::snprintf(line, sizeof(line),
            "dma_scatter_api avg_ms=%.3f recent_peak_ms=%.3f lifetime_peak_ms=%.3f count=%llu window_ms=%.0f samples_window=%llu over_1ms=%llu(%.1f%%) over_budget=%llu(%.1f%%) over_5ms=%llu(%.1f%%) over_16ms=%llu(%.1f%%) budget_ms=%.2f\n",
            avgScatterMs,
            static_cast<double>(debug.dma.executeScatterRecentPeakUs) / 1000.0,
            static_cast<double>(debug.dma.executeScatterPeakUs) / 1000.0,
            static_cast<unsigned long long>(debug.dma.executeScatterCount),
            msFromUs(debug.dma.executeScatterRecentWindowAgeUs),
            static_cast<unsigned long long>(debug.dma.executeScatterRecentCount),
            static_cast<unsigned long long>(debug.dma.executeScatterOver1msRecentCount),
            percentOf(debug.dma.executeScatterOver1msRecentCount, debug.dma.executeScatterRecentCount),
            static_cast<unsigned long long>(debug.dma.executeScatterOverBudgetRecentCount),
            percentOf(debug.dma.executeScatterOverBudgetRecentCount, debug.dma.executeScatterRecentCount),
            static_cast<unsigned long long>(debug.dma.executeScatterOver5msRecentCount),
            percentOf(debug.dma.executeScatterOver5msRecentCount, debug.dma.executeScatterRecentCount),
            static_cast<unsigned long long>(debug.dma.executeScatterOver16msRecentCount),
            percentOf(debug.dma.executeScatterOver16msRecentCount, debug.dma.executeScatterRecentCount),
            msFromUs(debug.dma.scatterBudgetUs));
        diagnostics += line;

        std::snprintf(line, sizeof(line),
            "dma_read_quality totals_since_start requests=%llu requested_bytes=%llu completed_bytes=%llu incomplete_requests=%llu partial_batches=%llu setup_failures=%llu\n",
            static_cast<unsigned long long>(debug.dma.scatterRequests),
            static_cast<unsigned long long>(debug.dma.scatterRequestedBytes),
            static_cast<unsigned long long>(debug.dma.scatterCompletedBytes),
            static_cast<unsigned long long>(debug.dma.scatterIncompleteRequests),
            static_cast<unsigned long long>(debug.dma.scatterPartialBatches),
            static_cast<unsigned long long>(debug.dma.scatterSetupFailures));
        diagnostics += line;

        std::snprintf(line, sizeof(line),
            "geometry_io totals_since_start reads=%llu bytes=%llu deferred=%llu foreground_active=%u pressure=%d\n",
            static_cast<unsigned long long>(debug.dma.backgroundReadCount),
            static_cast<unsigned long long>(debug.dma.backgroundBytes),
            static_cast<unsigned long long>(debug.dma.backgroundDeferredCount),
            debug.dma.foregroundCount, debug.dma.foregroundPressure ? 1 : 0);
        diagnostics += line;

        const auto& qualityInterval = debug.dma.readQualityInterval;
        std::snprintf(line, sizeof(line),
            "dma_read_quality_interval ready=%d window_ms=%.1f sample_age_ms=%.1f requests=%llu incomplete_requests=%llu partial_batches=%llu setup_failures=%llu scope=all_scatter_threads boundary=approximate\n",
            qualityInterval.valid ? 1 : 0,
            msFromUs(qualityInterval.durationUs),
            msFromUs(debug.dma.readQualityIntervalAgeUs),
            static_cast<unsigned long long>(qualityInterval.counts[0]),
            static_cast<unsigned long long>(qualityInterval.counts[1]),
            static_cast<unsigned long long>(qualityInterval.counts[2]),
            static_cast<unsigned long long>(qualityInterval.counts[3]));
        diagnostics += line;

        std::snprintf(line, sizeof(line),
            "dma_manual_refresh active=%d window_ms=%.0f last_ms=%.3f recent_peak_ms=%.3f lifetime_peak_ms=%.3f executed=%llu executed_window=%llu queued=%llu queued_window=%llu suppressed=%llu suppressed_window=%llu avoided=%llu avoided_window=%llu coalesced=%llu camera_pause=%u paused=%d admin=%d orphan_recovered=%llu release_imbalances=%llu\n",
            debug.dma.manualRefreshInProgress ? 1 : 0,
            msFromUs(debug.cycleWindowAgeUs),
            static_cast<double>(debug.dma.manualRefreshLastUs) / 1000.0,
            static_cast<double>(debug.dma.manualRefreshRecentPeakUs) / 1000.0,
            static_cast<double>(debug.dma.manualRefreshPeakUs) / 1000.0,
            static_cast<unsigned long long>(debug.dma.manualRefreshCount),
            static_cast<unsigned long long>(debug.dma.manualRefreshRecentCount),
            static_cast<unsigned long long>(debug.dma.manualRefreshQueuedCount),
            static_cast<unsigned long long>(debug.dma.manualRefreshQueuedRecentCount),
            static_cast<unsigned long long>(debug.dma.manualRefreshSuppressedCount),
            static_cast<unsigned long long>(debug.dma.manualRefreshSuppressedRecentCount),
            static_cast<unsigned long long>(debug.dma.manualRefreshAvoidedCount),
            static_cast<unsigned long long>(debug.dma.manualRefreshAvoidedRecentCount),
            static_cast<unsigned long long>(debug.dma.manualRefreshCoalescedCount),
            debug.dma.cameraPauseRequests,
            debug.dma.cameraWorkerPaused ? 1 : 0,
            debug.dma.adminPauseActive ? 1 : 0,
            static_cast<unsigned long long>(debug.dma.cameraPauseOrphanRecoveryCount),
            static_cast<unsigned long long>(debug.dma.cameraPauseReleaseImbalanceCount));
        diagnostics += line;

        if (health.eventCount > 0) {
            diagnostics += "dma_events";
            for (int i = 0; i < health.eventCount; ++i) {
                const auto& event = health.events[i];
                std::snprintf(line, sizeof(line),
                    " [%d]=%s:%s@%llums",
                    i,
                    event.action,
                    event.reason,
                    static_cast<unsigned long long>(event.ageMs));
                diagnostics += line;
            }
            diagnostics += "\n";
        }

        if (debug.espEventCount > 0) {
            diagnostics += "esp_trace";
            for (int i = 0; i < debug.espEventCount; ++i) {
                const auto& event = debug.espEvents[i];
                if (std::strcmp(event.type, "bone_rejected") == 0) {
                    const auto reason = static_cast<esp::data::BonePlausibilityRejectReason>(event.param);
                    std::snprintf(line, sizeof(line),
                        " [%d]=%s:slot=%u:reason=%s@%llums",
                        i,
                        event.type,
                        static_cast<unsigned>(event.slot),
                        esp::data::BonePlausibilityRejectReasonName(reason),
                        static_cast<unsigned long long>(event.ageMs));
                }
                else {
                    std::snprintf(line, sizeof(line),
                        " [%d]=%s:slot=%u:param=%u@%llums",
                        i,
                        event.type,
                        static_cast<unsigned>(event.slot),
                        static_cast<unsigned>(event.param),
                        static_cast<unsigned long long>(event.ageMs));
                }
                diagnostics += line;
            }
            diagnostics += "\n";
        }

        const uint64_t uptimeSec = sessionUptimeUs / 1000000u;
        std::snprintf(line, sizeof(line),
            "uptime=%02d:%02d:%02d",
            static_cast<int>(uptimeSec / 3600),
            static_cast<int>((uptimeSec % 3600) / 60),
            static_cast<int>(uptimeSec % 60));
        diagnostics += line;
        ImGui::SetClipboardText(diagnostics.c_str());
        s_lastCopyTime = ImGui::GetTime();
    }
    if (s_lastCopyTime > 0.0 && (ImGui::GetTime() - s_lastCopyTime) < 1.5)
        ImGui::TextColored(
            ImVec4(0.82f, 0.82f, 0.84f, 1.0f),
            "%s",
            KEVQ_TR("Diagnostics copied to clipboard."));

    ImGui::Dummy(ImVec2(0.0f, 8.0f));
    if (ui::widgets::Button(
            KEVQ_TR("Refresh Cache Data"),
            ImVec2(ImGui::GetContentRegionAvail().x, 30.0f))) {
        esp::RequestCacheRefresh();
    }

    ImGui::End();
}
