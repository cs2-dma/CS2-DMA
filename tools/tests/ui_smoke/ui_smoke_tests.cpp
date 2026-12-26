#include "Features/ESP/Render/player_labels.h"
#include "Features/ESP/Render/skeleton_projection.h"
#include <imgui.h>
#include <imgui_internal.h>
#include "app/UI/viewport_draw_scope.h"
#include "app/UI/screen_mapping_controls.h"
#include "app/UI/MenuShell/ui_widgets.h"
#include "app/Platform/overlay.h"
#include "app/Platform/window_wait.h"
#include "app/Platform/font_files.h"
#include <psapi.h>
#include "app/Platform/win_handle.h"
#include "Features/Settings/UI/settings_sections.h"
#include "Features/Settings/UI/settings_tab.h"
#include "Features/WebRadar/UI/webradar_tab.h"
#include "Features/Radar/UI/radar_tab.h"
#include "Features/WebRadar/web_menu.h"
#include "Features/WebRadar/webradar.h"
#include "Features/WebRadar/UI/webradar_sections.h"
#include "app/Config/profile_name_utils.h"
#include "Features/WebRadar/web_remote.h"
#include "Game/Offsets/runtime_offsets.h"

#include "app/Localization/localization.h"
#include "app/UI/MenuShell/ui_icons.h"
#include "Features/ESP/UI/esp_sections.h"
#include "Features/ESP/UI/esp_tab.h"
#include "Features/ESP/esp.h"
#include "Features/ESP/weapon_catalog.h"
#include "../../../src/Features/ESP/esp_local_state.h"
#include "Features/ESP/Render/weapon_icon_atlas.h"
#include "Features/ESP/Render/bar_labels.h"
#include "Features/ESP/Render/draw_policy.h"
#include "Features/ESP/DataReader/player_commit_policy.h"
#include "Features/ESP/Render/visual_style_policy.h"
#include "Features/Radar/map_registry.h"
#include "Features/Radar/UI/radar_sections.h"
#include "Features/Target/UI/target_tab.h"
#include "Features/Target/physics_bvh.h"
#include "Features/Target/target.h"
#include "Features/World/UI/world_tab.h"
#include "Features/World/grenade_helper.h"
#include "app/Core/globals.h"
#include "app/Config/config.h"
#include "../../../src/Features/ESP/Render/style.h"
#include "app/Input/input_device.h"
#include "app/Input/primary_keyboard.h"
#include "app/UI/MenuShell/menu_state.h"
#include "app/UI/MenuShell/tab_page.h"
#include "app/UI/MenuShell/version_notice.h"

#include <Windows.h>
#include <d3d11.h>
#include <wrl/client.h>
#include <backends/imgui_impl_dx11.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <limits>
#include <numbers>
#include <string>

#include "../../../src/Features/ESP/Helpers/draw_corner_box.inl"
#include "../../../src/app/UI/MenuShell/ui_style.cpp"

esp::DmaHealthStats esp::GetDmaHealthStats() { return {}; }
namespace webradar::menu {
    AccessStatus Access() { return {}; }
    bool SetAccess(AccessMode) { return false; }
    bool Decide(std::string_view, bool) { return false; }
}
void webradar::ApplySettingsFromGlobals() {}
webradar::RuntimeStats webradar::GetRuntimeStats() { return {}; }
namespace webradar::remote {
    Stats GetStats() { return {}; }
    Settings CaptureSettingsFromGlobals(bool) { return {}; }
    void Configure(const Settings&) {}
    bool TestPing(const Settings&, int*, std::string*) { return false; }
    bool CheckServerReady(const Settings&, std::string*) { return false; }
    bool TestSshConnection(const Settings&, std::string*) { return false; }
    bool DeployToServer(const Settings&, std::filesystem::path*, std::string*, const DeployProgressCallback&) { return false; }
}
const radar::MapDefinition* radar::FindMapByName(std::string_view) { return nullptr; }
const std::vector<radar::MapDefinition>& radar::GetMapDefinitions()
{
    static const std::vector<radar::MapDefinition> maps;
    return maps;
}
void config::SaveAsync() {}
static int profileReads = 0;
static int debugReads = 0;
static int fullReports = 0;
static esp::DebugStats panelStats{};
static std::string activeProfileFixture = "Default";
std::string config::GetActiveProfile() { return activeProfileFixture; }
std::vector<std::string> config::ListProfiles() { ++profileReads; return {"Default", "Other"}; }
bool config::SaveNamed(const std::string&) { return false; }
bool config::LoadNamed(const std::string&) { return false; }
void esp::RequestCacheRefresh() {}
uint64_t esp::GetSnapshotTimeUs() { return 0; }
esp::DebugStats esp::GetDebugPanelStats() { ++debugReads; return panelStats; }
esp::DebugStats esp::GetDebugStats() { ++fullReports; return panelStats; }
overlay::PerfStats overlay::GetPerfStats() { return {}; }
std::vector<std::string> overlay::GetMonitorNames() { return {"Test display"}; }
void app::input::SetSelectedDevice(DeviceKind) {}
void app::input::SetKmBoxNetConfig(KmBoxNetConfig) {}
bool app::input::RequestConnectAndTest(uint32_t) { return false; }
bool app::input::RequestDisconnect() { return false; }
bool app::input::RequestMovementTest() { return false; }
runtime_offsets::Values runtime_offsets::Get() { return {}; }

namespace ui::tabs::testing { void OpenTargetSettings(const char* id); }
namespace ui::tabs::testing { void OpenTargetDiagnostics(bool open); }
namespace ui::tabs::testing { void OpenTargetTuning(bool open); }
namespace ui::tabs::testing { void OpenTargetPage(int page); }
namespace ui::tabs::testing { void FollowTargetWeapon(bool follow); }
namespace ui::tabs::testing { bool TargetTooltipRow(const char* id, ImVec4& rectangle, bool& disabled); }
namespace ui::tabs::esp_sections::testing { void OpenSettings(const char* id); }
namespace ui { void RenderEspPreview(); }
const radar::MapDefinition* radar::FindMapForPosition(std::string_view, double, double, double, std::string_view) { return nullptr; }
const radar::MapDefinition* radar::ResolveMapByBounds(double, double, double, double, bool) { return nullptr; }
// No GPU resources in this headless suite: exercise the missing-atlas fallback.
bool esp::render::weapon_icons::CalculateDrawSize(uint16_t, float, ImVec2*) noexcept { return false; }
bool esp::render::weapon_icons::Draw(ImDrawList*, uint16_t, const ImVec2&, float, ImU32, bool) noexcept { return false; }

app::input::DeviceStatus app::input::GetDeviceStatus()
{
    DeviceStatus status;
    status.selected = DeviceKind::Makcu;
    status.state = ConnectionState::Connected;
    status.port = "COM_TEST";
    status.physicalButtonsAvailable = true;
    return status;
}

bool app::input::IsHardwareKeyDown(int)
{
    return false;
}

bool app::input::IsActivationKeyDown(int)
{
    return false;
}

app::input::KeyState app::input::ReadActivationKeyState(int) { return {}; }
app::input::KeyState app::input::ReadPrimaryKeyState(int) { return {}; }
app::input::ControlKeySnapshot targetControlKeysFixture = {};
app::input::ControlKeySnapshot app::input::ReadControlKeySnapshot() { return targetControlKeysFixture; }

bool app::input::IsControlKeyDown(int)
{
    return false;
}

app::input::PrimaryKeyboardStatus app::input::GetPrimaryKeyboardStatus()
{
    return {};
}

bool targetMenuPausedFixture = false;
bool targetGeometryReadyFixture = true;
bool targetWeaponAvailableFixture = true;

target::RuntimeStatus target::GetRuntimeStatus()
{
    RuntimeStatus status;
    status.phase = RuntimePhase::WaitingForKey;
    status.weaponId = targetWeaponAvailableFixture ? 7 : 0;
    status.weaponProfile = targetWeaponAvailableFixture ? 1 : -1;
    status.pausedByMenu = targetMenuPausedFixture;
    status.aimSelection = {10, 1, 2, 3, 4, 0};
    status.triggerSelection = {10, 1, 2, 3, 0, 4};
    status.shot = {1, 100, 35, true, 2};
    status.fire.reason = target::FireBlockReason::Hitchance;
    status.fire.hitchancePercent = 78.1f;
    status.fire.centeredHitchancePercent = 79.0f;
    status.fire.requiredHitchancePercent = 80.0f;
    status.fire.requiredDamage = 30;
    status.geometry = {true, targetGeometryReadyFixture, !targetGeometryReadyFixture,
        !targetGeometryReadyFixture, !targetGeometryReadyFixture, targetGeometryReadyFixture, targetGeometryReadyFixture};
    return status;
}

target::physics::Stats target::physics::GetStats()
{
    Stats stats;
    stats.state = targetGeometryReadyFixture ? BuildState::Ready : BuildState::Building;
    stats.triangles = 1024;
    stats.buildTimeUs = 12500;
    return stats;
}

namespace
{
    int g_failedChecks = 0;
    int g_framesTested = 0;

    void Check(bool condition, const char* expression, int line)
    {
        if (condition)
            return;
        ++g_failedChecks;
        std::cerr << "ui_smoke_tests.cpp:" << line << ": CHECK failed: " << expression << '\n';
    }

#define CHECK(expression) Check((expression), #expression, __LINE__)

    void TestFontMemory(bool shared)
    {
        auto usage = [] {
            PROCESS_MEMORY_COUNTERS_EX counters{};
            counters.cb = sizeof(counters);
            CHECK(GetProcessMemoryInfo(GetCurrentProcess(),
                reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters), sizeof(counters)) != FALSE);
            return counters;
        };
        ImGui::CreateContext();
        auto& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
        io.DisplaySize = ImVec2(1920, 1080);
        app::platform::FontFiles files(*io.Fonts);
        const auto before = usage();
        const auto load = [&](auto& loader) {
            wchar_t windows[MAX_PATH]{};
            const UINT length = GetWindowsDirectoryW(windows, MAX_PATH);
            CHECK(length > 0 && length < MAX_PATH);
            if (!length || length >= MAX_PATH) return;
            const auto path = [&](const char* name) { return (std::filesystem::path(windows) / "Fonts" / name).string(); };
            const auto regular = path("segoeui.ttf");
            const auto semi = path("seguisb.ttf");
            const auto bold = path("segoeuib.ttf");
            const auto zh = path("msyh.ttc");
            const auto zhBold = path("msyhbd.ttc");
            static constexpr ImWchar text[] = {32,255,0x400,0x52f,0};
            static constexpr ImWchar symbols[] = {0x4e2d,0x4e2d,0x6587,0x6587,0};
            ImFontConfig overlay{};
            overlay.OversampleH = overlay.OversampleV = 2;
            const std::array<ImFont*,5> faces{
                loader.AddFontFromFileTTF(regular.c_str(),16,nullptr,text),
                loader.AddFontFromFileTTF(semi.c_str(),16,nullptr,text),
                loader.AddFontFromFileTTF(semi.c_str(),21,nullptr,text),
                loader.AddFontFromFileTTF(bold.c_str(),14,nullptr,text),
                loader.AddFontFromFileTTF(regular.c_str(),18,&overlay,text)
            };
            ImFont* numbers = esp::render::LoadBarValueFont(loader,bold.c_str());
            CHECK(numbers != nullptr);
            if (!numbers || std::find(faces.begin(),faces.end(),nullptr) != faces.end()) {
                CHECK(false);
                return;
            }
            for (size_t i=0;i<faces.size();++i) {
                auto* font = faces[i];
                const auto& file = i == 0 || i == 4 ? zh : zhBold;
                if (!std::filesystem::exists(file)) continue;
                ImFontConfig config{};
                config.MergeMode = true;
                config.DstFont = font;
                config.OversampleH = config.OversampleV = 1;
                config.PixelSnapH = true;
                CHECK(loader.AddFontFromFileTTF(file.c_str(),font->LegacySize,&config,symbols) == font);
            }
            if (shared) {
                CHECK(faces[0]->Sources[0]->FontData == faces[4]->Sources[0]->FontData);
                CHECK(faces[1]->Sources[0]->FontData == faces[2]->Sources[0]->FontData);
                CHECK(faces[3]->Sources[0]->FontData == numbers->Sources[0]->FontData);
                CHECK(!files.AddFontFromFileTTF("",16,nullptr,text));
                CHECK(!files.AddFontFromFileTTF("missing-test-font.ttf",16,nullptr,text));
            }
            ImGui::NewFrame();
            for (auto* font : faces) {
                auto* baked = font->GetFontBaked(font->LegacySize);
                CHECK(baked->FindGlyphNoFallback('A') != nullptr);
                CHECK(baked->FindGlyphNoFallback(0x42f) != nullptr);
                if (font->Sources.Size > 1) {
                    CHECK(baked->FindGlyphNoFallback(0x4e2d) != nullptr);
                    CHECK(baked->FindGlyphNoFallback(0x6587) != nullptr);
                }
            }
            CHECK(numbers->GetFontBaked(12)->FindGlyphNoFallback('9') != nullptr);
            ImGui::Render();
        };
        if (shared) load(files);
        else load(*io.Fonts);

        const auto after = usage();
        const auto* tex = io.Fonts->TexData;
        if (!tex || !tex->Pixels) {
            CHECK(false);
            ImGui::DestroyContext();
            return;
        }
        uint64_t signature = 14695981039346656037ull;
        for (int i=0; i<tex->GetSizeInBytes(); ++i)
            signature = (signature ^ tex->Pixels[i]) * 1099511628211ull;
        std::cout << "mode=" << (shared ? "mapped" : "copy")
            << " private_delta=" << static_cast<int64_t>(after.PrivateUsage) - static_cast<int64_t>(before.PrivateUsage)
            << " working_delta=" << static_cast<int64_t>(after.WorkingSetSize) - static_cast<int64_t>(before.WorkingSetSize)
            << " atlas=" << signature << " sources=" << io.Fonts->Sources.Size << '\n';
        ImGui::DestroyContext();
    }

    void TestWindowWait()
    {
        using namespace app::platform;
        using namespace std::chrono_literals;
        using Clock = std::chrono::steady_clock;
        constexpr auto scheduled = Clock::time_point{} + 1s;
        CHECK(NextFrameDeadline(scheduled, scheduled, 4ms) == scheduled + 4ms);
        CHECK(NextFrameDeadline(scheduled, scheduled + 100us, 4ms) == scheduled + 4ms);
        CHECK(NextFrameDeadline(scheduled, scheduled + 3900us, 4ms) == scheduled + 7900us);
        CHECK(NextFrameDeadline(scheduled, scheduled + 4ms, 4ms) == scheduled + 8ms);
        CHECK(NextFrameDeadline(scheduled, scheduled + 75ms, 4ms) == scheduled + 79ms);
        for (const int hz : {30, 60, 120, 144, 165, 240, 250, 360, 500}) {
            const auto interval = std::chrono::duration_cast<Clock::duration>(1s) / hz;
            for (int i = 0; i < 300; ++i) {
                const auto started = scheduled + interval * i / 100;
                const auto delay = NextFrameDeadline(scheduled, started, interval) - started;
                CHECK(delay >= interval - interval / 20 && delay <= interval);
            }
        }
        UniqueWinHandle ready(CreateEventW(nullptr, FALSE, FALSE, nullptr));
        CHECK(static_cast<bool>(ready));
        if (!ready) return;
        MSG msg{};
        constexpr UINT signal = WM_APP + 13;
        PeekMessageW(&msg, nullptr, 0, 0, PM_NOREMOVE);
        auto post = [&] { CHECK(PostThreadMessageW(GetCurrentThreadId(), signal, 0, 0)); };
        int consumed = 0;
        auto pump = [&] {
            if (PeekMessageW(&msg, nullptr, signal, signal, PM_REMOVE)) {
                ++consumed;
                SetEvent(ready.Get());
            }
            return true;
        };
        post();
        CHECK(PeekMessageW(&msg, nullptr, signal, signal, PM_NOREMOVE));
        CHECK(WaitWithMessages(ready.Get(), Clock::now() + 100ms, pump) == WindowWait::Ready);
        CHECK(consumed == 1);
        CHECK(WaitForSingleObject(ready.Get(), 0) == WAIT_TIMEOUT);
        CHECK(WaitWithMessages(ready.Get(), Clock::now() + 2ms, pump) == WindowWait::Timeout);
        post();
        CHECK(WaitWithMessages(nullptr, Clock::now() + 100ms, [&] {
            PeekMessageW(&msg, nullptr, signal, signal, PM_REMOVE);
            return false;
        }) == WindowWait::Stopped);
        CHECK(WaitWithMessages(nullptr, Clock::now() + 2ms, pump) == WindowWait::Timeout);
        CHECK(WaitWithMessages(INVALID_HANDLE_VALUE, Clock::now() + 2ms, pump) == WindowWait::Failed);
        post();
        const auto deadline = Clock::now() + 5ms;
        CHECK(WaitWithMessages(ready.Get(), deadline, [&] {
            PeekMessageW(&msg, nullptr, signal, signal, PM_REMOVE);
            post();
            return true;
        }) == WindowWait::Timeout);
        CHECK(Clock::now() >= deadline);
        PeekMessageW(&msg, nullptr, signal, signal, PM_REMOVE);
    }

    #include "world_timer_render.inl"

    void TestHeldGrenadeFilter()
    {
        using namespace world::grenade_helper;
        for (uint16_t item = 0; item < 100; ++item) {
            CHECK(MatchesHeldGrenade(GrenadeType::Flash, item) == (item == 43));
            CHECK(MatchesHeldGrenade(GrenadeType::He, item) == (item == 44));
            CHECK(MatchesHeldGrenade(GrenadeType::Smoke, item) == (item == 45));
            CHECK(MatchesHeldGrenade(GrenadeType::Molotov, item) == (item == 46 || item == 48));
        }
        CHECK(FreshHeldItem(43, true, 1, 0x10000, 100000, 100001) == 43);
        CHECK(FreshHeldItem(43, false, 1, 0x10000, 100000, 100001) == 0);
        CHECK(FreshHeldItem(43, true, 0, 0x10000, 100000, 100001) == 0);
        CHECK(FreshHeldItem(43, true, 0xFFFFFFFFu, 0x10000, 100000, 100001) == 0);
        CHECK(FreshHeldItem(43, true, 1, 0, 100000, 100001) == 0);
        CHECK(FreshHeldItem(43, true, 1, 0x10000, 0, 100001) == 0);
        CHECK(FreshHeldItem(43, true, 1, 0x10000, 100000, 99999) == 0);
        CHECK(FreshHeldItem(43, true, 1, 0x10000, 100000, 200001) == 0);
    }

    class StatusSink final : public ui::IStatusSink {
    public:
        void SetStatus(const std::string& text) override
        {
            lastStatus = text;
        }

        std::string lastStatus;
    };

    void DrawRuntimeFlagsFixture()
    {
        auto* drawList=ImGui::GetWindowDrawList();
        esp::PlayerData p;
        std::snprintf(p.name,sizeof(p.name),"%s","Test player");
        p.flashed=p.scoped=p.defusing=p.hasDefuser=true;
        p.money=4200; p.moneyKnown=true; p.team=3; p.flashUpdatedUs=1000000;
        p.flashDuration=1.0f; p.scopedUpdatedUs=p.defusingUpdatedUs=1000000;
        esp::render::BarLayout layout{100,220,80,140};
        esp::render::DrawPlayerName(*drawList,ImGui::GetFont(),p,ImVec2(80,100),ImVec2(140,220),
            ImVec2(0,0),ImGui::GetIO().DisplaySize,g::espSettings,layout);
        esp::render::DrawPlayerFlags(*drawList,ImGui::GetFont(),g::fontUiIcons,p,Vector3(100,100,100),
            Vector3(),5,1000000,ImVec2(80,100),ImVec2(0,0),ImGui::GetIO().DisplaySize,g::espSettings,layout);
    }

    void TestFlagExpiryRendering()
    {
        auto* draw = ImGui::GetBackgroundDrawList();
        app::state::EspSettings settings{};
        settings.flags=true; settings.distance=false;
        settings.flagBlind=true; settings.flagScoped=false; settings.flagDefusing=false;
        settings.flagKit=false; settings.flagMoney=false;
        settings.presentation.flagReload=false; settings.presentation.flagBomb=false;
        esp::PlayerData p;
        p.flashed=true; p.flashDuration=0.015625f; p.flashUpdatedUs=1000000;
        const esp::render::BarLayout layout{100,220,80,140};
        const auto visibleAt = [&](uint64_t time) {
            const int before=draw->VtxBuffer.Size;
            esp::render::DrawPlayerFlags(*draw,ImGui::GetFont(),g::fontUiIcons,p,{}, {},-1,time,
                ImVec2(80,100),ImVec2(0,0),ImGui::GetIO().DisplaySize,settings,layout);
            return draw->VtxBuffer.Size>before;
        };
        CHECK(visibleAt(1000000));
        CHECK(visibleAt(1015624));
        CHECK(!visibleAt(1015625));
        p.flashDuration=5.0f;
        CHECK(!visibleAt(1050001));
        settings.flagBlind=false; settings.flagScoped=true;
        p.scoped=true; p.scopedUpdatedUs=1000000;
        CHECK(visibleAt(1000000));
        CHECK(!visibleAt(1050001));
        settings.flagScoped=false; settings.flagDefusing=true;
        p.defusing=true; p.defusingUpdatedUs=1000000;
        CHECK(visibleAt(1000000));
        p.defusing=false;
        CHECK(!visibleAt(1000001));
    }

    void TestPlayerFlagReadCommitRender()
    {
        using namespace esp::data;
        auto* draw = ImGui::GetBackgroundDrawList();
        app::state::EspSettings settings{};
        settings.flags = true;
        settings.distance = settings.flagBlind = settings.flagScoped = settings.flagDefusing = false;
        settings.flagKit = settings.flagMoney = false;
        settings.presentation.flagReload = settings.presentation.flagBomb = false;
        esp::PlayerData p;
        p.valid = true;
        p.pawn = 0x10000;
        p.health = 100;
        PlayerFlagFilterState scope, defuse;
        BlindFlashState flash;
        UpdatePlayerFlagFilter(scope, true, IsBinaryPlayerFlagReadComplete(true, 1, 1), true, 1000000);
        UpdatePlayerFlagFilter(defuse, true, IsBinaryPlayerFlagReadComplete(true, 1, 1), true, 1000000);
        const bool flashRead = IsBlindFlashReadComplete(true, true, sizeof(float), sizeof(float), 105, 5, 100);
        CHECK(flashRead);
        flash.Update(true, flashRead ? EvaluateBlindFlashSample(105, 5, 100) : BlindFlashSample{}, 1000000, 1002000);
        CommitPlayerFlags(p, scope, defuse, flash, 1004000);
        CHECK(p.scoped && p.defusing && p.flashed);
        CHECK(p.flashUpdatedUs == 1000000 && p.flashDuration == 5.0f);
        const esp::render::BarLayout layout{100, 220, 80, 140};
        const auto rendered = [&](uint64_t time) {
            const int before = draw->VtxBuffer.Size;
            esp::render::DrawPlayerFlags(*draw, ImGui::GetFont(), g::fontUiIcons, p, {}, {}, -1, time,
                ImVec2(80, 100), ImVec2(), ImGui::GetIO().DisplaySize, settings, layout);
            return draw->VtxBuffer.Size > before;
        };
        for (int flag = 0; flag < 3; ++flag) {
            settings.flagScoped = flag == 0;
            settings.flagDefusing = flag == 1;
            settings.flagBlind = flag == 2;
            CHECK(rendered(1008000));
        }
        settings.flagBlind = false;
        settings.flagScoped = true;
        UpdatePlayerFlagFilter(scope, true, true, false, 1009000);
        CommitPlayerFlags(p, scope, defuse, flash, 1010000);
        CHECK(!rendered(1010000));
        CHECK(p.flashed && p.defusing);
        UpdatePlayerFlagFilter(scope, true, true, true, 1011000);
        UpdatePlayerFlagFilter(scope, true, false, false, 1015000);
        flash.Update(true, {}, 0, 1015000);
        CommitPlayerFlags(p, scope, defuse, flash, 1016000);
        CHECK(rendered(1016000));
        CHECK(p.scopedUpdatedUs == 1011000 && p.flashUpdatedUs == 1000000);
        settings.flagBlind = true;
        settings.flagScoped = false;
        CHECK(rendered(1016000));
        CHECK(!rendered(1050001));
        flash.Update(true, EvaluateBlindFlashSample(105, 5, 105), 1020000, 1020000);
        CommitPlayerFlags(p, scope, defuse, flash, 1021000);
        CHECK(!rendered(1021000));
        CHECK(p.scoped && p.defusing);
        p.health = 0;
        CommitPlayerFlags(p, scope, defuse, flash, 1022000);
        CHECK(!p.scoped && !p.defusing && !p.flashed);
        p.health = 100;
        p.pawn = 0x20000;
        CommitPlayerFlags(p, {}, {}, {}, 1023000);
        CHECK(!p.scoped && !p.defusing && !p.flashed);
    }

void TestHeadContour()
    {
        auto* draw=ImGui::GetBackgroundDrawList();
        esp::PlayerData p;
        const auto display=ImGui::GetIO().DisplaySize;
        view_matrix_t matrix{};
        matrix[0][0]=matrix[1][1]=0.01f; matrix[3][3]=1;
        int before=draw->VtxBuffer.Size;
        esp::render::DrawHeadContour(*draw,p,{},Vector3(),1000000,matrix,
            display.x,display.y,1,1,IM_COL32_WHITE);
        CHECK(draw->VtxBuffer.Size>before);
        p.hasHitboxes=true; p.hitboxCount=1; p.hitboxesUpdatedAtUs=p.bonesUpdatedAtUs=1000000;
        p.hitboxes[0].valid=true; p.hitboxes[0].hitgroup=1;
        p.hitboxes[0].start={0,-2,0}; p.hitboxes[0].end={0,2,0}; p.hitboxes[0].radius=4;
        before=draw->VtxBuffer.Size;
        esp::render::DrawHeadContour(*draw,p,{},Vector3(),1000000,matrix,
            display.x,display.y,1,1,IM_COL32_WHITE);
        CHECK(draw->VtxBuffer.Size>before);
        for(int i=before;i<draw->VtxBuffer.Size;++i) {
            CHECK(std::isfinite(draw->VtxBuffer[i].pos.x));
            CHECK(std::isfinite(draw->VtxBuffer[i].pos.y));
            CHECK(std::fabs(draw->VtxBuffer[i].pos.x-display.x*0.5f)<display.x*0.05f+3);
        }
        p.hitboxes[0].start={100000,100000,100000};
        before=draw->VtxBuffer.Size;
        esp::render::DrawHeadContour(*draw,p,{},Vector3(),1000000,matrix,
            display.x,display.y,1,1,IM_COL32_WHITE);
        CHECK(draw->VtxBuffer.Size>before);
        for(int i=before;i<draw->VtxBuffer.Size;++i)
            CHECK(std::fabs(draw->VtxBuffer[i].pos.x-display.x*0.5f)<display.x*0.04f+3);
    }

    void TestBarValueLayout()
    {
        using namespace esp::render;
        CHECK(g::fontBarValues != nullptr);
        CHECK(g::fontBarValues->LegacySize == kBarValueFontSize);
        for (int i = 0; i < 10; ++i)
            CHECK(g::fontBarValues->IsGlyphInFont(static_cast<ImWchar>('0' + i)));
        CHECK(!MakeBarValueLabel(nullptr, 74, IM_COL32_WHITE).active);
        CHECK(!MakeBarValueLabel(g::fontBarValues, -1, IM_COL32_WHITE).active);
        ImDrawList draw(ImGui::GetDrawListSharedData());
        auto settings = g::espSettings;
        settings.health = settings.armor = settings.healthText = settings.armorText = true;
        settings.presentation.healthValueMode = settings.presentation.armorValueMode = 0;
        for (const int hp : {0, 9, 74, 100}) for (const int ap : {0, 9, 45, 100})
        for (const float width : {20.0f, 40.0f, 640.0f, 1920.0f})
        for (const float x : {-20.5f, 0.0f, 22.2f, width * 0.5f, width - 1.0f})
        for (const float y : {0.0f, 15.5f, 125.25f, 1079.5f})
        for (int side = 0; side < 4; ++side) {
            draw._ResetForNewFrame();
            draw.PushClipRect(ImVec2(0,0), ImVec2(width,1080));
            draw.PushTexture(g::fontBarValues->OwnerAtlas->TexRef);
            settings.presentation.healthSide = side;
            settings.presentation.armorSide = (side + ap % 3) % 4;
            std::array<BarValueLabel,2> labels;
            const auto layout = DrawPlayerBars(draw, g::fontBarValues, g::fontUiIcons,
                ImVec2(x,y), ImVec2(x+25,y+60), ImVec2(0,0), ImVec2(width,1080),
                hp, ap, 0.8f, settings, &labels);
            CHECK(std::isfinite(layout.top) && std::isfinite(layout.left));
            CHECK(!BarLabelsOverlap(labels[0], labels[1]));
            for (const auto& label : labels) if (label.active) {
                CHECK(label.bgMin.x >= 2 && label.bgMax.x <= width-2);
                CHECK(label.bgMin.y >= 2 && label.bgMax.y <= 1078);
            }
        }
    }

    void DrawRuntimeBarsFixture(float x,float y,float height,int hp,int ap)
    {
        auto* drawList=ImGui::GetBackgroundDrawList();
        esp::PlayerData p;
        p.health=hp; p.armor=ap;
        std::snprintf(p.name,sizeof(p.name),"%s","Player");
        const ImVec2 lo(x,y),hi(x+height*0.5f,y+height);
        const int before=drawList->VtxBuffer.Size;
        auto layout=esp::render::DrawPlayerBars(*drawList,g::fontBarValues,g::fontUiIcons,
            lo,hi,ImVec2(0,0),ImGui::GetIO().DisplaySize,hp,ap,
            std::min(1.0f,hp/100.0f+0.15f),g::espSettings);
        CHECK(std::isfinite(layout.top) && std::isfinite(layout.bottom));
        CHECK(layout.left<=lo.x && layout.right>=hi.x);
        if(g::espHealth || g::espArmor) CHECK(drawList->VtxBuffer.Size>before);
        esp::render::DrawPlayerName(*drawList,ImGui::GetFont(),p,lo,hi,
            ImVec2(0,0),ImGui::GetIO().DisplaySize,g::espSettings,layout);
        const int verticesBeforeBox=drawList->VtxBuffer.Size;
        DrawStyledBox(drawList,x,y,height*0.5f,height,IM_COL32_WHITE,IM_COL32_BLACK,0,25,1);
        CHECK(drawList->VtxBuffer.Size>verticesBeforeBox);
    }

    bool SaveBarPreview(const std::filesystem::path& path, const std::function<void()>& renderFrame = {}, int frames = 2)
    {
        using Microsoft::WRL::ComPtr;
        ComPtr<ID3D11Device> device;
        ComPtr<ID3D11DeviceContext> context;
        if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0,
            D3D11_SDK_VERSION, &device, nullptr, &context)))
            return false;
        D3D11_TEXTURE2D_DESC desc = {};
        desc.Width = static_cast<UINT>(ImGui::GetIO().DisplaySize.x);
        desc.Height = static_cast<UINT>(ImGui::GetIO().DisplaySize.y);
        desc.MipLevels = desc.ArraySize = desc.SampleDesc.Count = 1;
        desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        desc.BindFlags = D3D11_BIND_RENDER_TARGET;
        ComPtr<ID3D11Texture2D> texture;
        ComPtr<ID3D11RenderTargetView> view;
        if (FAILED(device->CreateTexture2D(&desc, nullptr, &texture)) ||
            FAILED(device->CreateRenderTargetView(texture.Get(), nullptr, &view)))
            return false;
        desc.BindFlags = 0;
        desc.Usage = D3D11_USAGE_STAGING;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        ComPtr<ID3D11Texture2D> staging;
        if (FAILED(device->CreateTexture2D(&desc, nullptr, &staging)))
            return false;
        if (!ImGui_ImplDX11_Init(device.Get(), context.Get()))
            return false;
        const bool objectsReady = ImGui_ImplDX11_CreateDeviceObjects();
        if (objectsReady) {
            const float black[4] = {0, 0, 0, 1};
            if (renderFrame) {
                for (int frame=0;frame<frames;++frame) {
                    ImGui_ImplDX11_NewFrame();
                    ImGui::NewFrame();
                    renderFrame();
                    ImGui::Render();
                    context->ClearRenderTargetView(view.Get(),black);
                    context->OMSetRenderTargets(1,view.GetAddressOf(),nullptr);
                    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
                }
            } else {
                auto* atlasTexture = ImGui::GetIO().Fonts->TexData;
                atlasTexture->SetTexID(ImTextureID_Invalid);
                atlasTexture->SetStatus(ImTextureStatus_WantCreate);
                ImGui_ImplDX11_UpdateTexture(atlasTexture);
                context->ClearRenderTargetView(view.Get(),black);
                context->OMSetRenderTargets(1,view.GetAddressOf(),nullptr);
                ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
            }
        }
        ImGui_ImplDX11_Shutdown();
        if (!objectsReady)
            return false;
        context->CopyResource(staging.Get(), texture.Get());
        D3D11_MAPPED_SUBRESOURCE mapped = {};
        if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)))
            return false;
        BITMAPFILEHEADER file = {};
        BITMAPINFOHEADER info = {};
        file.bfType = 0x4D42;
        file.bfOffBits = sizeof(file) + sizeof(info);
        file.bfSize = file.bfOffBits + desc.Width * desc.Height * 4;
        info.biSize = sizeof(info);
        info.biWidth = static_cast<LONG>(desc.Width);
        info.biHeight = -static_cast<LONG>(desc.Height);
        info.biPlanes = 1;
        info.biBitCount = 32;
        std::ofstream output(path, std::ios::binary);
        output.write(reinterpret_cast<const char*>(&file), sizeof(file));
        output.write(reinterpret_cast<const char*>(&info), sizeof(info));
        for (UINT y = 0; y < desc.Height; ++y)
            output.write(static_cast<const char*>(mapped.pData) + y * mapped.RowPitch, desc.Width * 4);
        const bool saved = output.good();
        context->Unmap(staging.Get(), 0);
        return saved;
    }

    ImFont* LoadUiIconFont(ImGuiIO& io);

    void RunFlagSettingsPreview(const std::filesystem::path& path)
    {
        ImGui::CreateContext();
        auto& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.DisplaySize = ImVec2(1280, 720);
        g::fontDefault = io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\segoeui.ttf", 16.0f);
        g::fontUiSemibold = g::fontUiTitle = g::fontDefault;
        g::fontUiIcons = LoadUiIconFont(io);
        io.FontDefault = g::fontDefault;
        ui::ApplyStyle();
        g::espFlags = true;
        ui::tabs::esp_sections::testing::OpenSettings("flags");
        CHECK(SaveBarPreview(path, [] {
            const ui::theme::Scope appearance(false);
            ImGui::SetNextWindowPos(ImVec2(40, 540));
            ImGui::SetNextWindowSize(ImVec2(1200, 150));
            ImGui::Begin("ESP", nullptr, ImGuiWindowFlags_NoSavedSettings);
            ui::tabs::esp_sections::RenderOptionsGrid();
            ImGui::End();
        }));
        ImGui::DestroyContext();
        g::fontState = {};
    }

    void RunBarPreview(const std::filesystem::path& path)
    {
        ImGui::CreateContext();
        auto& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.DisplaySize = ImVec2(1920, 1080);
        io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\segoeui.ttf", 16.0f);
        g::fontBarValues = esp::render::LoadBarValueFont(*io.Fonts, "C:\\Windows\\Fonts\\segoeuib.ttf");
        g::fontUiIcons=LoadUiIconFont(io);
        g::espHealth = g::espHealthText = g::espArmor = g::espArmorText = true;
        g::espFlags = g::espName = true;
        const auto renderFrame = [&] {
            g::espSettings.presentation={};
            TestBarValueLayout();
            DrawRuntimeBarsFixture(80.5f, 90.25f, 120, 74, 45);
            DrawRuntimeBarsFixture(210.5f, 90.25f, 90, 9, 99);
            DrawRuntimeBarsFixture(330.5f, 90.25f, 60, 99, 1);
            DrawRuntimeBarsFixture(460.5f, 90.25f, 40, 74, 100);
            DrawRuntimeBarsFixture(580.5f, 90.25f, 80, 100, 45);
            DrawRuntimeBarsFixture(2.5f, 310.25f, 60, 74, 45);
            DrawRuntimeBarsFixture(1840.5f, 90.25f, 80, 74, 45);
            auto& options=g::espSettings.presentation;
            options.healthValueMode=options.armorValueMode=0;
            for(int side=0;side<4;++side) {
                options.healthSide=side;
                options.armorSide=(side+1)%4;
                options.healthWidth=3; options.armorWidth=3;
                DrawRuntimeBarsFixture(170.0f+side*360.0f,420,140,74,45);
                options.armorStyle=1;
                DrawRuntimeBarsFixture(170.0f+side*360.0f,760,90,99,100);
                options.armorStyle=0;
            }
        };
        CHECK(SaveBarPreview(path,renderFrame));
        ImGui::DestroyContext();
        g::fontState = {};
    }

    ImFont* LoadUiIconFont(ImGuiIO& io)
    {
        auto* overlayIcons = ui::icons::LoadFont(io, ui::icons::kFontResourceName, ui::icons::kGlyphRanges);
        g::fontState.fontMenuOutline = ui::icons::LoadFont(io, ui::icons::kOutlineResourceName, ui::icons::kOutlineRanges);
        g::fontState.menuLogoRect = ui::icons::LoadBrand(io);
        CHECK(g::fontState.menuLogoRect >= 0);
        CHECK(g::fontState.fontMenuOutline != nullptr);
        return overlayIcons;
    }

    void RunTargetPreview(const std::filesystem::path& path, int page, bool trigger)
    {
        ImGui::CreateContext();
        auto& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.DisplaySize = ImVec2(1024, 720);
        g::fontDefault = io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\segoeui.ttf", 16.0f);
        g::fontUiSemibold = g::fontUiTitle = g::fontDefault;
        g::fontUiIcons = LoadUiIconFont(io);
        io.FontDefault = g::fontDefault;
        io.Fonts->Build();
        io.Fonts->SetTexID(static_cast<ImTextureID>(1));
        ui::ApplyStyle();
        g::targetEnabled = g::targetAimbotEnabled = g::targetTriggerbotEnabled = true;
        g::targetAimBone = g::targetTriggerAimBone = 5;
        g::targetAimRecoilControl = true;
        g::targetWeaponProfiles[1].aimMotionStyle = 2;
        g::targetWeaponProfiles[1].aimSoftAssist = true;
        ui::tabs::testing::OpenTargetSettings(trigger ? "target_triggerbot" : "target_aimbot");
        ui::tabs::testing::OpenTargetPage(std::clamp(page, 0, 2));
        ui::tabs::testing::FollowTargetWeapon(true);
        ui::tabs::testing::OpenTargetTuning(false);
        ui::tabs::testing::OpenTargetDiagnostics(false);
        for (int frame = 0; frame < 3; ++frame) {
            ImGui::NewFrame();
            const ui::theme::Scope appearance(false);
            ImGui::SetNextWindowPos(ImVec2(90, 120));
            ImGui::SetNextWindowSize(ImVec2(844, 480));
            ImGui::Begin("Target", nullptr, ImGuiWindowFlags_NoSavedSettings);
            StatusSink status;
            ui::MenuState state;
            ui::tabs::TargetTab::Render(state, status);
            ImGui::End();
            ImGui::Render();
        }
        CHECK(SaveBarPreview(path));
        ImGui::DestroyContext();
        g::fontState = {};
    }

    std::filesystem::path FindCjkFont()
    {
        wchar_t configured[MAX_PATH] = {};
        const DWORD configuredLength = GetEnvironmentVariableW(L"KEVQ_TEST_CJK_FONT", configured, MAX_PATH);
        if (configuredLength > 0 && configuredLength < MAX_PATH && std::filesystem::is_regular_file(configured))
            return configured;
        wchar_t windowsDirectory[MAX_PATH] = {};
        const UINT length =
            GetWindowsDirectoryW(windowsDirectory, MAX_PATH);
        if (length == 0 || length >= MAX_PATH)
            return {};

        const std::filesystem::path fonts =
            std::filesystem::path(windowsDirectory) / L"Fonts";
        constexpr const wchar_t* candidates[] = {
            L"msyh.ttc",
            L"msyhl.ttc",
            L"simsun.ttc"
        };
        for (const wchar_t* fileName : candidates) {
            const std::filesystem::path candidate = fonts / fileName;
            if (std::filesystem::exists(candidate))
                return candidate;
        }
        return {};
    }

    void RunTargetControlRegression()
    {
        const auto savedTarget = g::targetSettings;
        const auto savedLanguage = app::localization::GetLanguage();
        app::localization::SetLanguage(app::localization::Language::English, false);
        ImGui::CreateContext();
        auto& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.DisplaySize = ImVec2(1920, 1080);
        io.DeltaTime = 1.0f / 60.0f;
        io.Fonts->AddFontDefault();
        io.Fonts->Build();
        io.Fonts->SetTexID(static_cast<ImTextureID>(1));
        g::targetEnabled = true;
        targetWeaponAvailableFixture = false;
        ui::tabs::testing::FollowTargetWeapon(true);
        ui::tabs::testing::OpenTargetDiagnostics(false);
        ui::tabs::testing::OpenTargetSettings("target_aimbot");
        ui::tabs::testing::OpenTargetPage(2);
        for (auto& profile : g::targetWeaponProfiles)
            profile.aimDamageCheck = false;
        const auto frame = [&] {
            ImGui::NewFrame();
            ImGui::SetNextWindowPos(ImVec2(20, 20), ImGuiCond_Always);
            ImGui::SetNextWindowSize(ImVec2(800, 600), ImGuiCond_Always);
            ImGui::Begin("Target interaction regression");
            ui::MenuState state;
            StatusSink sink;
            ui::tabs::TargetTab::Render(state, sink);
            ImGui::End();
            ImGui::Render();
            ++g_framesTested;
        };
        const auto row = [&](const char* id, bool expectedDisabled) {
            ImVec4 rectangle{};
            bool disabled = !expectedDisabled;
            CHECK(ui::tabs::testing::TargetTooltipRow(id, rectangle, disabled));
            CHECK(disabled == expectedDisabled);
            CHECK(rectangle.z > rectangle.x && rectangle.w > rectangle.y);
            return rectangle;
        };
        const auto click = [&](const ImVec4& rectangle) {
            io.AddMousePosEvent(rectangle.z - 33.0f, (rectangle.y + rectangle.w) * 0.5f);
            frame();
            io.AddMouseButtonEvent(0, true);
            frame();
            io.AddMouseButtonEvent(0, false);
            frame();
        };
        const auto hasTooltip = [&] {
            for (const auto* window : ImGui::GetCurrentContext()->Windows)
                if (window->Active && (window->Flags & ImGuiWindowFlags_Tooltip) != 0)
                    return true;
            return false;
        };
        frame();
        frame();
        const ImVec4 visibleRow = row("aim_visible", false);
        const bool previousVisible = g::targetAimVisibleOnly;
        click(visibleRow);
        CHECK(g::targetAimVisibleOnly != previousVisible);
        click(row("aim_damage_check", true));
        CHECK(!g::targetWeaponProfiles[1].aimDamageCheck);
        io.AddMousePosEvent(visibleRow.x + 24.0f, (visibleRow.y + visibleRow.w) * 0.5f);
        for (int index = 0; index < 40; ++index)
            frame();
        CHECK(hasTooltip());
        io.AddMousePosEvent(0.0f, 0.0f);
        frame();
        CHECK(!hasTooltip());
        ui::tabs::testing::FollowTargetWeapon(false);
        frame();
        click(row("aim_damage_check", false));
        CHECK(g::targetWeaponProfiles[1].aimDamageCheck);
        ui::tabs::testing::FollowTargetWeapon(true);
        ui::tabs::testing::OpenTargetSettings("target_triggerbot");
        ui::tabs::testing::OpenTargetPage(0);
        frame();
        frame();
        const bool previousRepeat = g::targetTriggerAutoShot;
        click(row("trigger_auto_shot", false));
        CHECK(g::targetTriggerAutoShot != previousRepeat);
        row("trigger_force_center", true);
        ui::tabs::testing::OpenTargetSettings("target_aimbot");
        ui::tabs::testing::OpenTargetPage(0);
        g::targetAimKey = 6;
        targetControlKeysFixture = {};
        targetControlKeysFixture[1][2] = {true, true};
        targetControlKeysFixture[0][2] = {true, false};
        frame();
        frame();
        click(row("aim_key", false));
        CHECK(g::targetKeyCaptureUntilMs.load() > GetTickCount64() + 1000);
        const auto* captureWindow = ImGui::FindWindowByName("target_aimbot_settings_win");
        CHECK(captureWindow != nullptr);
        ImGuiID captureButtonId = 0;
        if (captureWindow) captureButtonId = captureWindow->NavLastIds[0];
        frame();
        if (captureWindow) CHECK(captureWindow->NavLastIds[0] == captureButtonId);
        targetControlKeysFixture[0][2].down = true;
        frame();
        CHECK(g::targetAimKey == 2 && g::targetKeyCaptureUntilMs.load() == 0);
        targetControlKeysFixture = {};
        click(row("aim_key", false));
        targetControlKeysFixture[2][VK_ESCAPE] = {true, true};
        frame();
        CHECK(g::targetAimKey == 2 && g::targetKeyCaptureUntilMs.load() == 0);
        for (int source = 0; source < 3; ++source) {
            targetControlKeysFixture = {};
            click(row("aim_key", false));
            targetControlKeysFixture[source][0x75] = {true, true};
            frame();
            CHECK(g::targetAimKey == 0x75 && g::targetKeyCaptureUntilMs.load() == 0);
        }
        targetControlKeysFixture = {};
        click(row("aim_key", false));
        ui::tabs::testing::OpenTargetSettings("target_triggerbot");
        CHECK(g::targetKeyCaptureUntilMs.load() == 0);
        frame();
        frame();
        click(row("trigger_key", false));
        targetControlKeysFixture[0][4] = {true, true};
        frame();
        CHECK(g::targetTriggerKey == 4 && g::targetKeyCaptureUntilMs.load() == 0);
        targetControlKeysFixture = {};
        click(row("trigger_key", false));
        ui::tabs::TargetTab::CancelKeyCapture();
        frame();
        CHECK(g::targetKeyCaptureUntilMs.load() == 0);
        ui::tabs::testing::OpenTargetSettings("");
        frame();
        CHECK(g::targetAimKey == 0x75);
        ui::tabs::testing::OpenTargetSettings("");
        ui::tabs::testing::FollowTargetWeapon(false);
        targetWeaponAvailableFixture = true;
        ImGui::DestroyContext();
        g::fontState = {};
        g::targetSettings = savedTarget;
        app::localization::SetLanguage(savedLanguage, false);
    }

    ImVec2 MenuPoint(int page)
    {
        const auto* window = ImGui::FindWindowByName("###main_menu");
        CHECK(window != nullptr);
        if (!window) return {};
        const bool rail = window->Size.x < 855 || window->Size.y < 568;
        const bool shortWindow = window->Size.y < 510;
        const float top = shortWindow ? 60.f : 100.f;
        const float stride = (std::min)(40.f,(window->Size.y-(shortWindow ? 118.f : 194.f))/(rail ? 8.f : 10.f));
        constexpr int normal[] = {3,8,4,7,5,0,1,9};
        constexpr int compact[] = {2,6,3,5,4,0,1,7};
        return {window->Pos.x+(rail?40.f:100.f),window->Pos.y+top+stride*((rail?compact[page]:normal[page])+0.5f)-2};
    }

    void RunMenuPreview(const std::filesystem::path& path, int page, int width, int frames = 20)
    {
        ImGui::CreateContext();
        auto& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.DisplaySize = {static_cast<float>(width),744};
        io.FontDefault = g::fontDefault = io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\segoeui.ttf",16.0f);
        g::fontUiSemibold = g::fontUiTitle = io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\seguisb.ttf",16.0f);
        g::fontUiIcons = LoadUiIconFont(io);
        g::uiSettings.menuMotion = true;
        g::menuOpen = true;
        ui::ApplyStyle();
        ui::MenuController controller;
        const int example = page;
        const char* options[] = {"box","skeleton","health","teammates","armor","flags",
            "vis","weapon","bomb","snap","arrows"};
        if (example >= 8 && example <= 19) {
            page = 0;
            g::espEnabled = g::espFlags = g::espBox = g::espSkeleton = true;
            g::espPreviewOpen = example == 8;
            g::espVisibilityColoring = true;
            g::espSettings.flagBlind = g::espSettings.flagScoped = true;
            g::espSettings.flagDefusing = g::espSettings.flagKit = true;
            if (example > 8)
                ui::tabs::esp_sections::testing::OpenSettings(options[example-9]);
        } else if (example >= 20 && example <= 22) {
            page = 1;
            g::targetEnabled = true;
            ui::tabs::testing::OpenTargetSettings(example == 20 ? "target_fov" :
                example == 21 ? "target_aimbot" : "target_triggerbot");
        } else if (example >= 23 && example <= 25) {
            page = 4;
        }
        int index = 0;
        CHECK(SaveBarPreview(path, [&] {
            controller.Render();
            if (example == 8 && index == 7) {
                if (auto* preview = ImGui::FindWindowByName("ESP Preview")) {
                    ImGui::SetWindowSize(preview,{480,320});
                    ImGui::SetWindowPos(preview,{io.DisplaySize.x-492,32});
                    ImGui::SetWindowPos(ImGui::FindWindowByName("###main_menu"),{12,22});
                } else CHECK(false);
            }
            if (example >= 23 && example <= 25) {
                if (index == 10) {
                    for (auto* child : ImGui::GetCurrentContext()->Windows) {
                        if (!child->Active || !std::strstr(child->Name,"##worldchild")) continue;
                        const auto& area = child->WorkRect;
                        const bool wide = area.GetWidth() >= 540;
                        const float column = wide && example != 24 ? 0.5f : 1.f;
                        const int row = wide ? (example==25 ? 1 : 0) : example-23;
                        io.AddMousePosEvent(area.Min.x+area.GetWidth()*column-(column<1 ? 32 : 26),
                            area.Min.y+25+row*58.f);
                    }
                }
                if (index == 11 || index == 12) io.AddMouseButtonEvent(0,index == 11);
            }
            if (index == 4 || index == 13) io.AddMousePosEvent(-100,-100);
            if (index == 19 && example >= 9 && example <= 25) {
                constexpr const char* other[] = {"target_fov","target_aimbot","target_triggerbot",
                    "world_esp","dropped_items","grenade_helper"};
                const std::string windowId = std::string("###") +
                    (example < 20 ? options[example-9] : other[example-20]) +
                    (example < 23 ? "_settings_win" : "_settings_window");
                const auto* dialog = ImGui::FindWindowByName(windowId.c_str());
                CHECK(dialog && dialog->Active);
                if (dialog) {
                    CHECK(dialog->Pos.x >= 0 && dialog->Pos.y >= 0);
                    CHECK(dialog->Pos.x + dialog->Size.x <= io.DisplaySize.x);
                    CHECK(dialog->Pos.y + dialog->Size.y <= io.DisplaySize.y);
                }
            }
            if (page >= 0 && page < 8 && index==0) {
                const auto p = MenuPoint(page);
                io.AddMousePosEvent(p.x,p.y);
            }
            if (index==1 || index==2) io.AddMouseButtonEvent(0,index==1);
            ++index;
        }, frames));
        ImGui::DestroyContext();
        g::fontState = {};
    }

    void RunMenuNavigationRegression(bool profile = false, bool motion = true)
    {
        const auto previousMotion = g::uiSettings.menuMotion;
        g::uiSettings.menuMotion = motion;
        using app::localization::Language;
        const auto language = app::localization::GetLanguage();
        const bool menuOpen = g::menuOpen.load();
        app::localization::SetLanguage(Language::English, false);
        ImGui::CreateContext();
        auto& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.DisplaySize = ImVec2(1920, 1080);
        io.DeltaTime = 1.0f / 240.0f;
        app::platform::FontFiles fontFiles(*io.Fonts);
        g::fontDefault = fontFiles.AddFontFromFileTTF("C:\\Windows\\Fonts\\segoeui.ttf", 16.0f, nullptr, nullptr);
        g::fontUiSemibold = g::fontUiTitle = g::fontDefault;
        g::fontUiIcons = LoadUiIconFont(io);
        io.FontDefault = g::fontDefault;
        io.Fonts->Build();
        io.Fonts->SetTexID(static_cast<ImTextureID>(1));
        ui::ApplyStyle();
        ImGui::GetCurrentContext()->ErrorCallback = [](ImGuiContext*, void*, const char* error) {
            std::cerr << "Menu: " << error << '\n';
            CHECK(false);
        };
        ui::MenuController controller;
        g::menuOpen = true;
        ui::metrics::MenuHistory timing;
        const auto background = ImGui::GetColorU32(ImGuiCol_WindowBg);
        std::string_view selected;
        const auto frame = [&] {
            ImGui::NewFrame();
            const auto start = std::chrono::steady_clock::now();
            selected = controller.Render();
            const auto elapsed = std::chrono::duration_cast<std::chrono::microseconds>(
                std::chrono::steady_clock::now() - start).count();
            timing.Record(selected, static_cast<uint64_t>(elapsed));
            CHECK(!ui::theme::InMenu() && ui::theme::Motion());
            CHECK(ImGui::GetColorU32(ImGuiCol_WindowBg) == background);
            ImGui::Render();
            ++g_framesTested;
            CHECK(ImGui::GetCurrentContext()->CurrentWindowStack.empty());
        };
        frame();
        frame();
        CHECK(selected == "Settings");
        const auto originalMap = g::webRadarMapOverride;
        g::webRadarMapOverride = "profile_b_map";
        const auto switchTo = [&](int page) {
            const auto point = MenuPoint(page);
            io.AddMousePosEvent(point.x,point.y);
            frame();
            io.AddMouseButtonEvent(0, true);
            frame();
            io.AddMouseButtonEvent(0, false);
            frame();
            CHECK(selected == ui::metrics::kTabs[page]);
        };
        for (int visit = 0; visit < (profile ? 10 : 1); ++visit) {
            for (const int page : {1, 2, 3, 4, 0, 6, 7, 5}) {
                switchTo(page);
                for (int i = 0; i < (profile ? 250 : 2); ++i)
                    frame();
            }
        }
        const auto timings = timing.Read();
        for (size_t i = 0; i < timings.tabs.size(); ++i) {
            const auto& t = timings.tabs[i];
            CHECK(t.visits == (profile ? 10u : 1u) + (i == 5 ? 1u : 0u) && t.samples >= 2);
            CHECK(t.p50Us <= t.p95Us && t.p95Us <= t.p99Us && t.p99Us <= t.maxUs);
            if (profile)
                std::cout << ui::metrics::kTabs[i] << " visits=" << t.visits
                    << " open_max_us=" << t.maxOpenUs << " steady=" << t.samples
                    << " p50_us=" << t.p50Us << " p95_us=" << t.p95Us
                    << " p99_us=" << t.p99Us << " max_us=" << t.maxUs << '\n';
        }
        CHECK(g::webRadarMapOverride == "profile_b_map");
        g::webRadarMapOverride = originalMap;
        if (!profile) {
            const auto clickAt = [&](ImVec2 point) {
                io.AddMousePosEvent(point.x,point.y);
                frame();
                io.AddMouseButtonEvent(0,true);
                frame();
                io.AddMouseButtonEvent(0,false);
                frame();
                frame();
            };
            const auto* mainWindow = ImGui::FindWindowByName("###main_menu");
            CHECK(mainWindow != nullptr);
            if (mainWindow) {
                const auto pos = mainWindow->Pos;
                const auto width = mainWindow->Size.x;
                const auto activePage = [](const char* suffix) {
                    for (auto* child : ImGui::GetCurrentContext()->Windows)
                        if (child->Active && std::strstr(child->Name,suffix))
                            return child;
                    return static_cast<ImGuiWindow*>(nullptr);
                };
                const auto settle = [&] {
                    if (motion) for (int i=0;i<68;++i) frame();
                };
                const ImVec2 visualsHeader(pos.x+100,pos.y+198);
                const ImVec2 featuresHeader(pos.x+100,pos.y+358);
                for (const auto header : {visualsHeader,featuresHeader}) {
                    clickAt(header);
                    settle();
                    CHECK(selected == "Settings");
                    clickAt(header);
                    settle();
                    CHECK(selected == "Settings");
                }
                const auto branchEnd = [&](bool straight = false) {
                    const auto* list = mainWindow->DrawList;
                    int branches = 0;
                    float end = -1.f;
                    for (const auto& cmd : list->CmdBuffer) {
                        if (!cmd.ElemCount || std::abs(cmd.ClipRect.x-pos.x-37.5f) > 1.f ||
                            std::abs(cmd.ClipRect.z-pos.x-55.5f) > 1.f) continue;
                        ++branches;
                        float right = 0.f;
                        for (unsigned i=0; i<cmd.ElemCount; ++i) {
                            const auto& v = list->VtxBuffer[cmd.VtxOffset+list->IdxBuffer[cmd.IdxOffset+i]];
                            if (v.pos.x > right || (v.pos.x == right && v.pos.y > end)) {
                                right = v.pos.x;
                                end = v.pos.y;
                            }
                        }
                        if (straight) CHECK(right < pos.x + 43.f);
                    }
                    CHECK(branches <= 1);
                    return end;
                };
                CHECK(branchEnd() < 0);
                switchTo(4);
                if (motion) {
                    for (int i=0; i<7; ++i) frame();
                    CHECK(branchEnd(true) > visualsHeader.y+12.f);
                }
                settle();
                CHECK(std::abs(branchEnd()-MenuPoint(4).y) < 3.f);
                switchTo(0);
                settle();
                CHECK(std::abs(branchEnd()-MenuPoint(0).y) < 3.f);
                switchTo(4);
                float last = branchEnd();
                if (motion) {
                    for (int step=0; step<52; ++step) {
                        frame();
                        const float tip = branchEnd();
                        CHECK(tip >= last-0.5f && tip <= MenuPoint(4).y+3.f);
                        last = tip;
                    }
                }
                CHECK(std::abs(branchEnd()-MenuPoint(4).y) < 3.f);
                switchTo(0);
                switchTo(2);
                settle();
                CHECK(std::abs(branchEnd()-MenuPoint(2).y) < 3.f);
                for (int page : {3,1}) {
                    switchTo(page);
                    settle();
                    CHECK(std::abs(branchEnd()-MenuPoint(page).y) < 3.f);
                }
                clickAt(featuresHeader);
                settle();
                CHECK(branchEnd() < 0);
                clickAt(featuresHeader);
                settle();
                CHECK(std::abs(branchEnd()-MenuPoint(1).y) < 3.f);
                switchTo(5);
                CHECK(branchEnd() < 0);
                settle();
                CHECK(activePage("##interface"));
                if (auto* section = activePage("##interface")) {
                    const auto area = section->WorkRect;
                    const ImVec2 togglePoint{area.Max.x - 24, area.Max.y - 21};
                    clickAt(togglePoint);
                    CHECK(g::uiSettings.menuMotion != motion);
                    clickAt(togglePoint);
                    CHECK(g::uiSettings.menuMotion == motion);
                }
                clickAt({pos.x + width-84,pos.y+41});
                CHECK(ImGui::GetCurrentContext()->OpenPopupStack.Size == 1);
                io.AddInputCharactersUTF8("world");
                frame();
                io.AddKeyEvent(ImGuiKey_Enter,true);
                frame();
                io.AddKeyEvent(ImGuiKey_Enter,false);
                frame();
                CHECK(selected == "World");
                clickAt({pos.x+208,pos.y+44});
                CHECK(selected == "World");
                CHECK(branchEnd() < 0);
                clickAt({pos.x+40,pos.y+118});
                CHECK(selected == "Settings");
                clickAt({pos.x+40,pos.y+44});
                switchTo(6);
                CHECK(activePage("##profiles"));
                switchTo(7);
                CHECK(activePage("##devices"));
                switchTo(5);
            }
        }
        {
            const auto oldVisits = timing.Read().tabs[5].visits;
            g::menuOpen = false;
            frame();
            CHECK(selected.empty() && timing.Read().current == ui::metrics::kTabs.size());
            g::menuOpen = true;
            frame();
            frame();
            CHECK(selected == "Settings");
            CHECK(timing.Read().tabs[5].visits == oldVisits + 1);
            app::localization::SetLanguage(Language::SimplifiedChinese, false);
            frame();
            frame();
            CHECK(selected == "Settings");
            for (const auto size : {ImVec2(620, 460), ImVec2(512, 384), ImVec2(1280, 720)}) {
                io.DisplaySize = size;
                frame();
                frame();
                const auto* window = ImGui::FindWindowByName("###main_menu");
                CHECK(window && window->Size.x <= size.x && window->Size.y <= size.y);
                CHECK(window && window->Pos.x >= 0 && window->Pos.y >= 0 &&
                    window->Pos.x + window->Size.x <= size.x && window->Pos.y + window->Size.y <= size.y);
                for (int page : {0, 1, 2, 3, 4, 5})
                    switchTo(page);
            }
        }
        g::uiSettings.menuMotion = previousMotion;
        ImGui::DestroyContext();
        g::fontState = {};
        app::localization::SetLanguage(language, false);
        g::menuOpen = menuOpen;
    }

    void RunProfileIsolationRegression()
    {
        ImGui::CreateContext();
        auto& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.DisplaySize = ImVec2(1280, 960);
        io.Fonts->AddFontDefault();
        io.Fonts->Build();
        io.Fonts->SetTexID(static_cast<ImTextureID>(1));
        CHECK(sizeof(ui::MenuState::profileName) == app::profile_name::kMaxProfileNameLength + 1);
        StatusSink sink;
        const auto settings = g::webRadarRemoteSettings;
        const auto revision = g::webRadarRemotePasswordRevision;
        const bool wasOpen = g::webRadarRemoteSettingsOpen;
        g::webRadarRemoteSettingsOpen = true;
        const auto frame = [&](bool focusHost = false) {
            ImGui::NewFrame();
            ImGui::SetNextWindowPos(ImVec2(10, 10));
            ImGui::SetNextWindowSize(ImVec2(720, 860));
            ImGui::Begin("Profile isolation");
            if (focusHost)
                ImGui::SetKeyboardFocusHere();
            ui::tabs::webradar_sections::RenderRemoteSection(sink);
            ImGui::End();
            ImGui::Render();
            ++g_framesTested;
        };
        g::webRadarRemoteHost = "first";
        g::webRadarRemoteLogin = "old";
        g::SetWebRadarRemotePassword("previous");
        g::webRadarRemotePath = "a";
        frame();
        g::webRadarRemoteHost = "second";
        g::webRadarRemoteLogin = "new";
        g::SetWebRadarRemotePassword(std::string(170, 'x'));
        g::webRadarRemotePath = std::string(300, 'b');
        const auto secondRevision = g::webRadarRemotePasswordRevision;
        frame(true);
        frame();
        io.AddInputCharactersUTF8("z");
        frame();
        CHECK(g::webRadarRemoteHost.find('z') != std::string::npos);
        CHECK(g::webRadarRemoteLogin == "new");
        CHECK(g::webRadarRemotePassword == std::string(170, 'x'));
        CHECK(g::webRadarRemotePath == std::string(300, 'b'));
        CHECK(g::webRadarRemotePasswordRevision == secondRevision);
        const bool wasQrOpen = g::webRadarQrOpen;
        g::webRadarQrOpen = true;
        for (const float width : {700.0f, 400.0f, 300.0f, 700.0f}) {
            for (int pass = 0; pass < 3; ++pass) {
                ImGui::NewFrame();
                ImGui::SetNextWindowPos(ImVec2(4, 4));
                ImGui::SetNextWindowSize(ImVec2(width, 900));
                ImGui::Begin("Profile layout");
                ui::tabs::webradar_sections::RenderConnectionSection("", "", sink);
                ui::tabs::webradar_sections::RenderQrSection("example.invalid/one", "example.invalid/two");
                ImGui::End();
                ImGui::Render();
                ++g_framesTested;
                if (pass != 2)
                    continue;
                const auto* parent = ImGui::FindWindowByName("Profile layout");
                CHECK(parent && parent->ScrollMax.x < 1.0f);
                bool found = false;
                for (const auto* child : ImGui::GetCurrentContext()->Windows) {
                    if (!child->Active || child->ParentWindow != parent ||
                        !std::strstr(child->Name, "webradar_qr_panel"))
                        continue;
                    CHECK(child->ScrollMax.x < 1.0f && child->ScrollMax.y < 1.0f);
                    found = true;
                }
                CHECK(found);
            }
        }
        g::webRadarQrOpen = wasQrOpen;
        g::webRadarRemoteSettings = settings;
        g::webRadarRemotePasswordRevision = revision;
        g::webRadarRemoteSettingsOpen = wasOpen;
        ImGui::DestroyContext();
    }

    void RunSettingsRegression()
    {
        const auto language = app::localization::GetLanguage();
        app::localization::SetLanguage(app::localization::Language::English, false);
        ImGui::CreateContext();
        auto& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.DisplaySize = ImVec2(1920, 1080);
        io.DeltaTime = 1.0f / 240.0f;
        io.Fonts->AddFontDefault();
        io.Fonts->Build();
        io.Fonts->SetTexID(static_cast<ImTextureID>(1));
        ImGui::GetCurrentContext()->ErrorCallback = [](ImGuiContext*, void*, const char* error) {
            std::cerr << "Settings: " << error << '\n';
            CHECK(false);
        };
        ui::MenuState state;
        StatusSink sink;
        bool enabled = false;
        int clicks = 0;
        int slider = 0;
        float panelWidth = 220.0f;
        bool debugOpen = true;
        ImVec2 toggle{};
        const auto frame = [&](bool openProfiles = false) {
            ImGui::NewFrame();
            ImGui::SetNextWindowPos(ImVec2(10, 10));
            ImGui::SetNextWindowSize(ImVec2(panelWidth, 880));
            ImGui::Begin("Settings regression");
            const ImVec2 cursor = ImGui::GetCursorScreenPos();
            toggle = ImVec2(cursor.x + ImGui::GetContentRegionAvail().x - 35, cursor.y + 21);
            clicks += ui::widgets::ToggleRow("vsync", "VSync", &enabled) ? 1 : 0;
            ui::widgets::SliderIntRow("fps", "FPS Limit", &slider, 0, 500, "%d");
            if (openProfiles)
                ImGui::OpenPopupEx(ImHashStr("##ComboPopup", 0, ImGui::GetID("##saved_profiles")));
            ui::tabs::settings_sections::RenderProfilesSection(state, sink);
            ui::tabs::settings_sections::RenderControlsSection(state, sink);
            ImGui::End();
            ImGui::SetNextWindowPos(ImVec2(700, 30));
            ui::tabs::settings_sections::RenderDebugWindow(&debugOpen);
            ImGui::Render();
            CHECK(ImGui::GetCurrentContext()->CurrentWindowStack.empty());
            CHECK(debugOpen);
            ++g_framesTested;
        };
        panelStats.engineResolved = panelStats.engineInGame = true;
        panelStats.uptimeUs = panelStats.stageWindow.sampledAtUs = 100000;
        panelStats.stageWindow.display.live = true;
        panelStats.stageWindow.display.Record(1600, {50, 300, 500, 100, 0, 100, 0, 200, 150, 30});
        frame();
        CHECK(std::string_view(state.profileName) == "Default");
        activeProfileFixture = "Other";
        frame();
        CHECK(std::string_view(state.profileName) == "Other");
        strcpy_s(state.profileName, "Unsaved");
        activeProfileFixture = "Default";
        frame();
        CHECK(std::string_view(state.profileName) == "Unsaved");
        for (const float width : {180.0f, 220.0f, 340.0f, 560.0f}) {
            panelWidth = width;
            frame();
            io.AddMousePosEvent(toggle.x, toggle.y);
            frame();
            for (int i = 0; i < 6; ++i) {
                const bool before = enabled;
                const int startClicks = clicks;
                io.AddMouseButtonEvent(0, true);
                frame();
                CHECK(enabled != before);
                frame();
                io.AddMouseButtonEvent(0, false);
                frame();
                CHECK(clicks == startClicks + 1 && enabled != before);
            }
        }
        CHECK(clicks == 24);
        frame(true);
        for (int i = 0; i < 120; ++i)
            frame();
        CHECK(profileReads == 1 && state.profileChoices.size() == 2);
        io.AddKeyEvent(ImGuiKey_Escape, true);
        frame();
        io.AddKeyEvent(ImGuiKey_Escape, false);
        frame();
        frame(true);
        CHECK(profileReads == 2);
        CHECK(debugReads >= 15 && debugReads <= 19);
        CHECK(fullReports == 0);
        static std::string captured;
        ImGui::GetPlatformIO().Platform_SetClipboardTextFn = [](ImGuiContext*, const char* text) {
            captured = text;
        };
        const auto capturePanel = [&] {
            io.DeltaTime = 0.060f;
            ImGui::NewFrame();
            ImGui::LogToClipboard();
            ui::tabs::settings_sections::RenderDebugWindow(&debugOpen);
            ImGui::LogFinish();
            ImGui::Render();
            ++g_framesTested;
        };
        capturePanel();
        CHECK(captured.find("Pipeline: 1.60 /") != std::string::npos);
        CHECK(captured.find("Snap -- | Cam -- | World --") != std::string::npos);
        panelStats.uptimeUs += 1000000;
        capturePanel();
        CHECK(captured.find("Pipeline: -- /") != std::string::npos);
        panelStats.stageWindow.sampledAtUs = panelStats.uptimeUs;
        panelStats.stageWindow.display.totalUs = 3200;
        capturePanel();
        CHECK(captured.find("Pipeline: 3.20 /") != std::string::npos);
        state.waitingForMenuKey = state.overlayKeyCaptureArmed = true;
        state.CancelControlCapture();
        CHECK(!state.waitingForMenuKey && !state.overlayKeyCaptureArmed);
        ImGui::DestroyContext();
        app::localization::SetLanguage(language, false);
    }

    void RunSmallMenuRegression()
    {
        const auto savedEsp = g::espSettings;
        const bool savedTarget = g::targetEnabled;
        g::espEnabled = g::targetEnabled = true;
        g::espPreviewOpen = false;
        for (const float scale : {1.0f, 1.25f, 1.5f}) {
            ImGui::CreateContext();
            auto& io = ImGui::GetIO();
            io.IniFilename = nullptr;
            io.DisplaySize = ImVec2(1920, 1080);
            io.ConfigErrorRecoveryEnableAssert = false;
            io.ConfigErrorRecoveryEnableDebugLog = false;
            io.ConfigErrorRecoveryEnableTooltip = false;
            ImGui::GetCurrentContext()->ErrorCallback = [](ImGuiContext*, void*, const char* error) {
                std::cerr << "ImGui regression: " << error << '\n';
                CHECK(false);
            };
            io.Fonts->AddFontDefault();
            io.Fonts->Build();
            io.Fonts->SetTexID(static_cast<ImTextureID>(1));
            ImGui::GetStyle().ScaleAllSizes(scale);
            ImGui::GetStyle().WindowMinSize = ImVec2(1, 1);
            for (const ImVec2 size : {ImVec2(900, 700), ImVec2(320, 120), ImVec2(140, 70),
                    ImVec2(40, 25), ImVec2(8, 8), ImVec2(560, 620), ImVec2(1040, 760)}) {
                for (int page = 0; page < 8; ++page) {
                    for (int frame = 0; frame < 3; ++frame) {
                        ImGui::NewFrame();
                        ImGui::SetNextWindowSize(size, ImGuiCond_Always);
                        ImGui::Begin("Small menu");
                        ui::MenuState state;
                        StatusSink sink;
                        if (page == 0) {
                            ui::tabs::EspTab::Render(state, sink);
                        } else if (page == 2) {
                            g::displaySettings.mapping.scaling = frame;
                            ui::RenderScreenMappingControls();
                        } else if (page == 3) {
                            g::radarSettings.hud.manual = frame != 0;
                            ui::tabs::radar_sections::RenderHudSection();
                        } else if (page == 4) {
                            ui::tabs::WorldTab::Render(state, sink);
                        } else if (page == 5) {
                            ui::tabs::SettingsTab::Render(state, sink);
                        } else if (page == 6) {
                            ui::tabs::WebRadarTab::Render(state, sink);
                        } else if (page == 7) {
                            ui::tabs::RadarTab::Render(state, sink);
                        } else {
                            ui::tabs::testing::OpenTargetDiagnostics(frame != 0);
                            ui::tabs::TargetTab::Render(state, sink);
                        }
                        ImGui::End();
                        ImGui::Render();
                        ++g_framesTested;
                        CHECK(ImGui::GetCurrentContext()->CurrentWindowStack.empty());
                    }
                }
            }
            ImGui::DestroyContext();
            g::fontState = {};
        }
        g::espSettings = savedEsp;
        g::targetEnabled = savedTarget;
        g::displaySettings.mapping = {};
        g::radarSettings.hud = {};
    }

    void RunViewportRegression()
    {
        ImGui::CreateContext();
        auto& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.DisplaySize = ImVec2(1920, 1080);
        io.Fonts->AddFontDefault();
        io.Fonts->Build();
        io.Fonts->SetTexID(static_cast<ImTextureID>(1));
        for (const app::display::Rect viewport : {
            app::display::Rect{0, 0, 1920, 1080}, {240, 0, 1440, 1080}, {192, 216, 1536, 756}}) {
            ImGui::NewFrame();
            auto& list = *ImGui::GetBackgroundDrawList();
            list.AddRectFilled(ImVec2(1, 2), ImVec2(3, 4), IM_COL32_WHITE);
            const int first = list.VtxBuffer.Size;
            const ImVec2 unchanged = list.VtxBuffer[0].pos;
            {
                app::display::ViewportDrawScope scope(list, viewport);
                list.AddRectFilled(ImVec2(10, 20), ImVec2(30, 40), IM_COL32_WHITE);
                list.AddText(ImVec2(10, 45), IM_COL32_WHITE, "74");
                list.PushClipRect(ImVec2(5, 7), ImVec2(295, 297), true);
                list.AddRectFilled(ImVec2(15, 25), ImVec2(35, 45), IM_COL32_WHITE);
                list.PopClipRect();
            }
            CHECK(list.VtxBuffer[0].pos.x == unchanged.x && list.VtxBuffer[0].pos.y == unchanged.y);
            CHECK(list.VtxBuffer[first].pos.x == 10 + viewport.x);
            CHECK(list.VtxBuffer[first].pos.y == 20 + viewport.y);
            int transformedCommands = 0;
            for (const auto& cmd : list.CmdBuffer) {
                if (!cmd.ElemCount || cmd.IdxOffset == 0) continue;
                CHECK(cmd.ClipRect.x >= viewport.x && cmd.ClipRect.y >= viewport.y);
                CHECK(cmd.ClipRect.z <= viewport.x + viewport.width);
                CHECK(cmd.ClipRect.w <= viewport.y + viewport.height);
                ++transformedCommands;
            }
            CHECK(transformedCommands >= 1);
            const int after = list.VtxBuffer.Size;
            list.AddRectFilled(ImVec2(51, 52), ImVec2(53, 54), IM_COL32_WHITE);
            CHECK(list.VtxBuffer[after].pos.x == 51 && list.VtxBuffer[after].pos.y == 52);
            CHECK(list.CmdBuffer.back().ClipRect.x == 0 && list.CmdBuffer.back().ClipRect.z == 1920);
            ImGui::Render();
        }
        ImGui::DestroyContext();
    }

    int RenderRadarFixture(const esp::EntitySnapshot& snap, uint64_t nowUs)
    {
        using namespace esp;
        ImGui::NewFrame();
        auto* drawList = ImGui::GetBackgroundDrawList();
        const auto* players = snap.players;
        const auto* prevPlayers = snap.prevPlayers;
        const Vector3 localPos = snap.localPos;
        const int localTeam = snap.localTeam;
        const bool localHasBomb = false;
        const bool hasMinimapBounds = false;
        const Vector3 minimapMins{}, minimapMaxs{};
        const float yawRad = 0, yawSin = 0, yawCos = 1;
        const BombState bombState{};
        const WorldMarker worldMarkers[1]{};
        const int worldMarkerCount = 0;
        const auto CopyActiveMapState = [] { return ActiveMapStateSnapshot{}; };
        const auto TickNowUs = [nowUs] { return nowUs; };
        const auto NormalizeYawDeltaRad = [](float yaw) { return std::remainder(yaw, 2 * std::numbers::pi_v<float>); };
        const auto ColorToImU32 = [](const float* color) {
            return ImGui::ColorConvertFloat4ToU32(ImVec4(color[0], color[1], color[2], color[3]));
        };
        const auto isValidWorldPos = [](const Vector3& position) {
            return std::isfinite(position.x) && std::isfinite(position.y) && std::isfinite(position.z) &&
                std::fabs(position.x) + std::fabs(position.y) + std::fabs(position.z) > 1;
        };
        const auto IsLocalSnapshotSlot = [](const EntitySnapshot& frame, SnapshotPlayerIdentity player) {
            return player.slotIndex == frame.localPlayerIndex || (frame.localPawn != 0 && player.pawn == frame.localPawn);
        };
#include "../../../src/Features/Radar/Render/radar_overlay.inl"
        int vertices = 0;
        const auto color = ColorToImU32(g::radarDotColor);
        for (const auto& vertex : drawList->VtxBuffer) if (vertex.col == color) ++vertices;
        ImGui::Render();
        return vertices;
    }

    void RunRadarRosterRegression()
    {
        const auto savedRadar = g::radarSettings;
        const auto savedEsp = g::espSettings;
        const auto savedViewport = g::gameViewport;
        g::radarSettings = {};
        g::radarEnabled = true;
        g::radarShowLocalDot = g::radarShowAngles = g::radarShowBomb = g::radarShowCrosshair = false;
        g::radarDotColor[0] = g::radarDotColor[2] = g::radarDotColor[3] = 1;
        g::radarDotColor[1] = 0;
        g::espEnabled = false;
        g::espShowTeammates = true;
        g::gameViewport = app::display::Resolve({}, 1920, 1080);
        ImGui::CreateContext();
        auto& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.DisplaySize = ImVec2(1920, 1080);
        io.Fonts->AddFontDefault(); io.Fonts->Build(); io.Fonts->SetTexID(static_cast<ImTextureID>(1));
        static esp::EntitySnapshot frame;
        frame = {};
        frame.sceneSerial = 501;
        frame.localPlayerIndex = 0; frame.localPawn = 0x1000; frame.localTeam = 3; frame.localPos = {100, 100, 100};
        auto& player = frame.players[1];
        player.valid = true; player.pawn = 0x2000; player.health = 100; player.team = 2; player.position = {200, 200, 100};
        const int dotVertices = RenderRadarFixture(frame, 1000000);
        CHECK(dotVertices > 0);
        for (bool warming : {false, true}) {
            CHECK(esp::data::ShouldExposePlayerRoster(!warming, false, warming));
            CHECK(RenderRadarFixture(frame, 1004000) == dotVertices);
        }
        frame.prevPlayers[1] = player;
        player.valid = false;
        CHECK(RenderRadarFixture(frame, 1008000) == dotVertices);
        ++frame.sceneSerial;
        CHECK(RenderRadarFixture(frame, 1012000) == 0);
        player = frame.prevPlayers[1];
        CHECK(RenderRadarFixture(frame, 1016000) == dotVertices);
        player.health = 0;
        CHECK(RenderRadarFixture(frame, 1020000) == 0);
        player = {};
        CHECK(RenderRadarFixture(frame, 1024000) == 0);
        for (int slot = 0; slot < 64; ++slot) {
            auto& entry = frame.players[slot];
            entry.valid = true; entry.pawn = 0x1000 + slot * 0x1000;
            entry.health = 100; entry.team = 2; entry.position = {200.0f + slot, 200, 100};
        }
        CHECK(RenderRadarFixture(frame, 1028000) == dotVertices * 63);
        ImGui::DestroyContext();
        g::radarSettings = savedRadar; g::espSettings = savedEsp; g::gameViewport = savedViewport;
    }

    void RenderBombTimerFixture(const esp::BombState& bombState, uint64_t sceneSerial)
    {
        struct { uint64_t sceneSerial; } snap{sceneSerial};
        const auto Clamp01 = [](float value) { return std::clamp(value, 0.0f, 1.0f); };
        #include "../../../src/Features/ESP/Render/bomb_timer_overlay.inl"
    }

    void RunBombTimerRegression()
    {
        const auto savedEsp = g::espSettings;
        const auto savedFonts = g::fontState;
        const auto savedWidth = g::screenWidth, savedHeight = g::screenHeight;
        const bool savedMenu = g::menuOpen, savedLoaded = g::configJustLoaded;
        g::espBombInfo = g::espBombTime = true;
        g::espBombTimerShowWithMenu = false;
        g::espBombTimerX = g::espBombTimerY = 20;
        g::fontOverlayText = nullptr;
        g::screenWidth = 1920;
        g::screenHeight = 1080;
        g::menuOpen = g::configJustLoaded = false;
        ImGui::CreateContext();
        auto& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.DisplaySize = ImVec2(1920, 1080);
        io.DeltaTime = 1.0f / 120.0f;
        io.Fonts->AddFontDefault();
        unsigned char* pixels = nullptr;
        int width = 0, height = 0;
        io.Fonts->GetTexDataAsRGBA32(&pixels, &width, &height);
        CHECK(pixels != nullptr && width > 0 && height > 0);
        io.Fonts->SetTexID(static_cast<ImTextureID>(1));
        esp::BombState bomb;
        bomb.planted = bomb.ticking = true;
        bomb.currentGameTime = 2400;
        bomb.blowTime = 2440;
        bomb.timerLength = 40;
        uint64_t scene = 990000;
        const auto frame = [&] {
            ImGui::NewFrame();
            RenderBombTimerFixture(bomb, scene);
            ImGui::Render();
            ++g_framesTested;
            const ImGuiWindow* window = ImGui::FindWindowByName("##kevqdma_bomb_timer");
            if (!window || !window->Active || window->LastFrameActive != ImGui::GetFrameCount())
                return 0.0f;
            float minX = FLT_MAX, maxX = -FLT_MAX;
            for (const auto& vertex : window->DrawList->VtxBuffer) {
                CHECK(std::isfinite(vertex.pos.x) && std::isfinite(vertex.pos.y));
                if (vertex.col == IM_COL32(255, 194, 72, 245)) {
                    minX = (std::min)(minX, vertex.pos.x);
                    maxX = (std::max)(maxX, vertex.pos.x);
                }
            }
            return minX <= maxX ? maxX - minX : 0.0f;
        };
        float beforeGap = 0;
        for (int index = 0; index < 120; ++index) {
            bomb.currentGameTime = 2400 + static_cast<float>(index) * io.DeltaTime;
            beforeGap = frame();
        }
        CHECK(beforeGap > 190 && beforeGap < 204);
        float afterGap = beforeGap;
        for (int index = 0; index < 36; ++index)
            afterGap = frame();
        CHECK(beforeGap - afterGap > 1.0f && beforeGap - afterGap < 2.0f);
        CHECK(bomb.currentGameTime == 2400 + 119.0f * io.DeltaTime);
        g::menuOpen = true;
        CHECK(frame() == 0);
        g::espBombTimerShowWithMenu = true;
        CHECK(frame() > 0);
        g::menuOpen = false;
        bomb.planted = bomb.ticking = false;
        CHECK(frame() == 0);
        bomb.planted = bomb.ticking = true;
        bomb.currentGameTime = 2500;
        bomb.blowTime = 2540;
        ++scene;
        const float newSceneWidth = frame();
        CHECK(std::fabs(newSceneWidth - 203.0f) < 0.01f);
        ImGui::DestroyContext();
        g::espSettings = savedEsp;
        g::fontState = savedFonts;
        g::screenWidth = savedWidth;
        g::screenHeight = savedHeight;
        g::menuOpen = savedMenu;
        g::configJustLoaded = savedLoaded;
    }

    void RunLayout(float dpiScale, float width, float height)
    {
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.DisplaySize = ImVec2(width, height);
        io.DeltaTime = 1.0f / 60.0f;

        const std::filesystem::path uiFont =
            std::filesystem::path("C:\\Windows\\Fonts\\segoeui.ttf");
        CHECK(std::filesystem::exists(uiFont));
        if (std::filesystem::exists(uiFont)) {
            g::fontDefault = io.Fonts->AddFontFromFileTTF(
                uiFont.string().c_str(),
                16.0f * dpiScale);
        } else {
            ImFontConfig fontConfig = {};
            fontConfig.SizePixels = 16.0f * dpiScale;
            g::fontDefault = io.Fonts->AddFontDefault(&fontConfig);
        }

        ImVector<ImWchar> cjkGlyphRanges;
        ImFontGlyphRangesBuilder cjkGlyphBuilder;
        const std::string catalogGlyphText =
            app::localization::CollectCatalogGlyphText();
        cjkGlyphBuilder.AddText(catalogGlyphText.c_str());
        cjkGlyphBuilder.BuildRanges(&cjkGlyphRanges);
        const std::filesystem::path cjkFont = FindCjkFont();
        CHECK(!cjkFont.empty());
        if (!cjkFont.empty()) {
            ImFontConfig cjkConfig = {};
            cjkConfig.MergeMode = true;
            cjkConfig.DstFont = g::fontDefault;
            cjkConfig.OversampleH = 1;
            cjkConfig.OversampleV = 1;
            cjkConfig.PixelSnapH = true;
            io.Fonts->AddFontFromFileTTF(
                cjkFont.string().c_str(),
                16.0f * dpiScale,
                &cjkConfig,
                cjkGlyphRanges.Data);
        }

        g::fontUiSemibold = g::fontDefault;
        g::fontBarValues = esp::render::LoadBarValueFont(*io.Fonts, "C:\\Windows\\Fonts\\segoeuib.ttf");
        g::fontUiTitle = g::fontDefault;
        g::fontUiIcons = LoadUiIconFont(io);
        io.FontDefault = g::fontDefault;
        CHECK(g::fontUiIcons != nullptr);
        unsigned char* pixels = nullptr;
        int atlasWidth = 0;
        int atlasHeight = 0;
        io.Fonts->GetTexDataAsRGBA32(&pixels, &atlasWidth, &atlasHeight);
        CHECK(pixels != nullptr);
        CHECK(atlasWidth > 0);
        CHECK(atlasHeight > 0);
        io.Fonts->SetTexID(static_cast<ImTextureID>(1));
        CHECK(g::fontDefault->IsGlyphInFont(0x8BBE));
        CHECK(g::fontDefault->IsGlyphInFont(0x7F6E));
        if (g::fontUiIcons) {
            for (const ui::icons::Icon icon : ui::icons::kAllIcons)
                CHECK(g::fontUiIcons->IsGlyphInFont(ui::icons::Codepoint(icon)));
        }

        ui::ApplyStyle();
        ImGui::GetStyle().ScaleAllSizes(dpiScale);
        ImGui::NewFrame();
        TestBarValueLayout();
        TestHeadContour();
        for (const int style : {0, 1, 2}) {
            auto* draw = ImGui::GetBackgroundDrawList();
            for (const float thickness : {0.5f, 1.0f, 1.8f, 4.0f}) {
                const int before = draw->VtxBuffer.Size;
                DrawStyledBox(draw, 20, 20, 40, 80, IM_COL32_WHITE, IM_COL32_BLACK,
                    style, 25, thickness);
                CHECK(draw->VtxBuffer.Size > before);
            }
        }
        ImGui::Render();
        ++g_framesTested;

        const bool savedEspBox = g::espBox;
        const bool savedEspHealth = g::espHealth;
        const bool savedEspWorld = g::espWorld;

        const bool savedTargetEnabled = g::targetEnabled;
        app::updates::Status releaseStatus;
        const auto renderAndValidateFrame = [&](int page) {
            ++g_framesTested;
            ImGui::NewFrame();
            ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f), ImGuiCond_Always);
            ImGui::SetNextWindowSize(ImVec2(width, height), ImGuiCond_Always);
            ImGui::Begin(
                "UI smoke test",
                nullptr,
                ImGuiWindowFlags_NoSavedSettings |
                    ImGuiWindowFlags_NoMove |
                    ImGuiWindowFlags_NoResize |
                    ImGuiWindowFlags_NoCollapse);

            StatusSink status;
            if (page == 6) {
                ui::RenderScreenMappingControls();
            } else if (page == 5) {
                ui::RenderVersionNotice(releaseStatus, false);
                ui::RenderVersionNotice(releaseStatus, true);
                // With no release link the last item is the manual check button.
                if (!releaseStatus.updateAvailable) {
                    const auto flags = ImGui::GetCurrentContext()->LastItemData.ItemFlags;
                    CHECK(((flags & ImGuiItemFlags_Disabled) != 0) == !releaseStatus.canCheck);
                }
            } else if (page == 3) {
                ui::RenderEspPreview();
            } else if (page == 4) {
                auto* drawList = ImGui::GetWindowDrawList();
            const int before = drawList->VtxBuffer.Size;
                DrawRuntimeFlagsFixture();
                if (g::espFlags || g::espName || g::espDistance) CHECK(drawList->VtxBuffer.Size > before);
                else CHECK(drawList->VtxBuffer.Size == before);
                TestFlagExpiryRendering();
                TestPlayerFlagReadCommitRender();
                TestWorldTimerRendering();
            } else if (page == 1) {
                ui::MenuState menuState;
                ui::tabs::WorldTab::Render(menuState, status);
            } else if (page == 2) {
                ui::tabs::testing::OpenTargetDiagnostics(true);
                ui::MenuState menuState;
                g::targetEnabled = true;
                ui::tabs::TargetTab::Render(menuState, status);
            } else {
                ui::tabs::esp_sections::RenderCoreSection();
                ui::tabs::esp_sections::RenderOptionsGrid();
                ImGui::Separator();
                ui::tabs::radar_sections::RenderDisplaySection();
                ui::tabs::radar_sections::RenderHudSection();
                ui::tabs::radar_sections::RenderColorsSection();
                ui::tabs::radar_sections::RenderCalibrationSection(status);
            }

            ImGui::End();
            ImGui::Render();

            ImDrawData* drawData = ImGui::GetDrawData();
            CHECK(drawData != nullptr);
            CHECK(drawData && drawData->CmdLists.Size > 0);
            CHECK(drawData && drawData->TotalVtxCount > 0);
            CHECK(drawData && drawData->TotalIdxCount > 0);
            if (drawData) {
                ImVec2 minVertex(
                    std::numeric_limits<float>::max(),
                    std::numeric_limits<float>::max());
                ImVec2 maxVertex(
                    std::numeric_limits<float>::lowest(),
                    std::numeric_limits<float>::lowest());
                const float tolerance = 2.0f * dpiScale;
                for (int listIndex = 0; listIndex < drawData->CmdLists.Size; ++listIndex) {
                    const ImDrawList* list = drawData->CmdLists[listIndex];
                    for (const ImDrawVert& vertex : list->VtxBuffer) {
                        CHECK(std::isfinite(vertex.pos.x));
                        CHECK(std::isfinite(vertex.pos.y));
                        if (!std::isfinite(vertex.pos.x) || !std::isfinite(vertex.pos.y))
                            continue;
                        minVertex.x = std::min(minVertex.x, vertex.pos.x);
                        minVertex.y = std::min(minVertex.y, vertex.pos.y);
                        maxVertex.x = std::max(maxVertex.x, vertex.pos.x);
                        maxVertex.y = std::max(maxVertex.y, vertex.pos.y);
                    }
                    for (const ImDrawCmd& command : list->CmdBuffer) {
                        CHECK(std::isfinite(command.ClipRect.x));
                        CHECK(std::isfinite(command.ClipRect.y));
                        CHECK(std::isfinite(command.ClipRect.z));
                        CHECK(std::isfinite(command.ClipRect.w));
                        CHECK(command.ClipRect.x >= -tolerance);
                        CHECK(command.ClipRect.y >= -tolerance);
                        CHECK(command.ClipRect.z <= width + tolerance);
                        CHECK(command.ClipRect.w <= height + tolerance);
                    }
                }

                CHECK(minVertex.x >= -tolerance);
                CHECK(minVertex.y >= -tolerance);
                CHECK(maxVertex.x <= width + tolerance);
            }
        };

        for (int frame = 0; frame < 5; ++frame) {
            if (frame == 1 || frame == 3) {
                g::espBox = !g::espBox;
                g::espHealth = !g::espHealth;
                g::espWorld = !g::espWorld;
            }
            io.MousePos =
                (frame % 2 == 0)
                    ? ImVec2(-10000.0f, -10000.0f)
                    : ImVec2(32.0f * dpiScale, 48.0f * dpiScale);
            renderAndValidateFrame(frame == 2 || frame == 4 ? 1 : frame == 3 ? 2 : 0);
        }

        const bool savedFovPerWeapon = g::targetFovPerWeapon;
        const int savedFovUnit = g::targetSettings.fovUnit;
        const bool savedAimAssist = g::targetTriggerAimAssist;
        const auto savedWeaponProfiles = g::targetWeaponProfiles;
        for (const char* settingsId : {"target_fov", "target_aimbot", "target_triggerbot"}) {
            ui::tabs::testing::OpenTargetSettings(settingsId);
            const int modes = std::strcmp(settingsId, "target_triggerbot") == 0 ? 4 : 3;
            for (int mode = 0; mode < modes; ++mode) {
                ui::tabs::testing::OpenTargetTuning((mode & 1) != 0);
                g::targetAimBone = (mode & 1) != 0 ? 5 : 0;
                g::targetTriggerAimBone = (mode & 1) != 0 ? 5 : 0;
                targetMenuPausedFixture = (mode & 1) != 0;
                targetGeometryReadyFixture = (mode & 1) != 0;
                targetWeaponAvailableFixture = mode != 0;
                ui::tabs::testing::FollowTargetWeapon((mode & 1) == 0);
                g::targetFovPerWeapon = (mode & 1) != 0;
                g::targetSettings.fovUnit = mode % 2;
                g::targetTriggerAimAssist = (mode & 1) != 0;
                for (auto& profile : g::targetWeaponProfiles) {
                    profile.hitchanceEnabled = (mode & 1) != 0;
                    profile.seedWindowEnabled = (mode & 2) != 0;
                    profile.aimAdaptiveSmoothing = (mode & 1) != 0;
                    profile.aimWindMouse = (mode & 1) != 0;
                    profile.aimMotionStyle = mode % 3;
                    profile.aimTrajectoryControl = (mode & 1) != 0;
                    profile.aimRespectInput = (mode & 1) != 0;
                    profile.triggerForceCenter = (mode & 1) != 0;
                    profile.aimSoftAssist = (mode & 1) != 0;
                    profile.aimDamageCheck = (mode & 1) != 0;
                    profile.triggerAdaptiveSmoothing = (mode & 2) != 0;
                }
                const int pages = std::strcmp(settingsId, "target_fov") == 0 ? 1 : 3;
                for (int page = 0; page < pages; ++page) {
                    ui::tabs::testing::OpenTargetPage(page);
                    renderAndValidateFrame(2);
                    renderAndValidateFrame(2);
                }
            }
        }
        ui::tabs::testing::OpenTargetSettings("");
        targetMenuPausedFixture = false;
        targetGeometryReadyFixture = true;
        targetWeaponAvailableFixture = true;
        ui::tabs::testing::FollowTargetWeapon(false);
        for (int state = 0; state <= static_cast<int>(app::updates::State::InvalidRelease); ++state) {
            releaseStatus.state = static_cast<app::updates::State>(state);
            releaseStatus.updateAvailable = state == static_cast<int>(app::updates::State::Available);
            releaseStatus.latestTag = "v1.10.123";
            releaseStatus.releaseUrl = "https://github.com/cs2-dma/CS2-DMA/releases/tag/v1.10.123";
            releaseStatus.httpStatus = 200;
            releaseStatus.canCheck = releaseStatus.state != app::updates::State::RateLimited;
            releaseStatus.checking = false;
            renderAndValidateFrame(5);
            releaseStatus.canCheck = false;
            releaseStatus.checking = true;
            renderAndValidateFrame(5);
        }
        const auto savedEspSettings = g::espSettings;
        g::espEnabled = true;
        for (const char* id : {"box", "skeleton", "health", "teammates", "armor", "flags",
                "vis", "weapon", "bomb", "snap", "arrows"}) {
            ui::tabs::esp_sections::testing::OpenSettings(id);
            for (int style = 0; style < 3; ++style) {
                auto& options=g::espSettings.presentation;
                options.healthSide=style; options.armorSide=(style+1)%4;
                options.healthWidth=1.0f+style*2.0f; options.armorWidth=8.0f;
                options.healthValueMode=style; options.armorValueMode=(style+1)%3;
                options.armorStyle=style%2; options.nameSide=style;
                options.flagsStyle=style; options.flagsSide=style%2; options.flagsLimit=style+1;
                options.visibilityBox=style!=0; options.visibilitySkeleton=style==0;
                options.visibilityArrows=style==1;
                options.snapOrigin=style; options.snapEndpoint=style%2;
                options.snapOpacity=0.5f; options.snapThickness=4.0f;
                options.snapNearest=style==2;
                g::espBoxStyle = style;
                g::espHealthColorMode = style;
                g::espArmorColorMode = style;
                g::espBombTime = style != 0;
                g::espSkeletonHeadCircle = style != 0;
                g::espSkeletonHeadScale = style == 2 ? 2.0f : 0.5f;
                renderAndValidateFrame(0);
                renderAndValidateFrame(0);
            }
        }
        ui::tabs::esp_sections::testing::OpenSettings("");
        g::espPreviewOpen = true;
        for (bool visibility : {false, true}) {
            g::espVisibilityColoring = visibility;
            for (bool enabled : {false, true}) {
                g::espFlags = enabled; g::espWeapon = enabled;
                g::espName = g::espDistance = g::espWeaponAmmo = true;
                g::espFlagBlind = g::espFlagScoped = g::espFlagDefusing = g::espFlagKit = g::espFlagMoney = true;
                g::espFlagBlindSize = 24; g::espFlagScopedSize = 20;
                g::espOffscreenArrows = true; g::espOffscreenSize = 36;
                g::espSkeletonHeadCircle = enabled;
                renderAndValidateFrame(3);
                renderAndValidateFrame(3);
                renderAndValidateFrame(4);
            }
        }
        for(int side=0;side<4;++side) {
            auto& options=g::espSettings.presentation;
            options.healthSide=side; options.armorSide=side;
            options.nameSide=side; options.armorStyle=side%2;
            options.healthValueMode=options.armorValueMode=0;
            options.healthWidth=options.armorWidth=8;
            g::espHealth=g::espArmor=g::espName=g::espFlags=true;
            renderAndValidateFrame(3);
            renderAndValidateFrame(4);
        }
        for (int mode : {0, 1, 2}) {
            g::displaySettings.mapping.scaling = mode;
            g::displaySettings.mapping.autoAspect = mode != 0;
            renderAndValidateFrame(6);
        }
        g::displaySettings.mapping = {};
        for (bool manualHud : {false, true}) {
            g::radarSettings.hud.manual = manualHud;
            for (int shape : {0, 1}) {
                g::radarSettings.hud.shape = shape;
                renderAndValidateFrame(0);
            }
        }
        g::radarSettings.hud = {};
        g::espPreviewOpen = false;
        g::espEnabled = false;
        renderAndValidateFrame(0);
        g::espSettings = savedEspSettings;
        g::targetFovPerWeapon = savedFovPerWeapon;
        g::targetSettings.fovUnit = savedFovUnit;
        g::targetTriggerAimAssist = savedAimAssist;
        g::targetWeaponProfiles = savedWeaponProfiles;
        g::espBox = savedEspBox;
        g::espHealth = savedEspHealth;
        g::espWorld = savedEspWorld;
        g::targetEnabled = savedTargetEnabled;
        ImGui::DestroyContext();
        g::fontState = {};
    }
}

#include "player_draw_replay.inl"

int main(int argc, char** argv)
{
    if (argc == 2 && std::strcmp(argv[1], "--player-draw") == 0) {
        RunPlayerDrawReplay();
        return g_failedChecks == 0 ? 0 : 1;
    }
    if (argc == 3 && std::strcmp(argv[1], "--font-memory") == 0) {
        TestFontMemory(std::strcmp(argv[2], "mapped") == 0);
        return g_failedChecks == 0 ? 0 : 1;
    }
    if (argc == 2 && std::strcmp(argv[1], "--window-wait") == 0) {
        TestWindowWait();
        std::cout << "Window message wait failures=" << g_failedChecks << '\n';
        return g_failedChecks == 0 ? 0 : 1;
    }
    if ((argc == 5 || argc == 6) && std::strcmp(argv[1], "--menu-preview") == 0) {
        RunMenuPreview(argv[2], std::stoi(argv[3]), std::stoi(argv[4]),
            argc == 6 ? std::clamp(std::stoi(argv[5]),1,240) : 20);
        return g_failedChecks == 0 ? 0 : 1;
    }
    if (argc == 2 && std::strcmp(argv[1], "--menu-audit") == 0) {
        RunMenuNavigationRegression(true);
        std::cout << "ImGui UI-only: " << g_framesTested << " frames, failures=" << g_failedChecks << '\n';
        return g_failedChecks == 0 ? 0 : 1;
    }
    if (argc == 3 && std::strcmp(argv[1], "--flags-preview") == 0) {
        RunFlagSettingsPreview(argv[2]);
        return g_failedChecks == 0 ? 0 : 1;
    }
    if (argc == 5 && std::strcmp(argv[1], "--target-preview") == 0) {
        RunTargetPreview(argv[2], std::stoi(argv[3]), std::strcmp(argv[4], "trigger") == 0);
        return g_failedChecks == 0 ? 0 : 1;
    }
    if (argc == 3 && std::strcmp(argv[1], "--bar-preview") == 0) {
        RunBarPreview(argv[2]);
        return g_failedChecks == 0 ? 0 : 1;
    }
    using app::localization::Language;
    TestWindowWait();
    RunPlayerDrawReplay();
    RunSettingsRegression();
    RunMenuNavigationRegression();
    RunMenuNavigationRegression(false, false);
    RunProfileIsolationRegression();
    RunTargetControlRegression();
    RunViewportRegression();
    RunRadarRosterRegression();
    RunBombTimerRegression();
    RunSmallMenuRegression();
    TestHeldGrenadeFilter();
    const Language originalLanguage = app::localization::GetLanguage();

    constexpr std::array<float, 3> kDpiScales = { 1.0f, 1.25f, 1.5f };
    constexpr std::array<Language, 2> kLanguages = {
        Language::English,
        Language::SimplifiedChinese
    };
    for (const Language language : kLanguages) {
        app::localization::SetLanguage(language, false);
        if (language == Language::English)
        {
            CHECK(std::strcmp(app::localization::Get("Settings"), "Settings") == 0);
            CHECK(std::strcmp(
                app::localization::Get("Grenade map: de_mirage"),
                "Mirage") == 0);
        }
        else {
            CHECK(std::strcmp(
                app::localization::Get("Settings"),
                "\xE8\xAE\xBE\xE7\xBD\xAE") == 0);
            CHECK(std::strcmp(
                app::localization::Get("Jump throw"),
                "\xE8\xB7\xB3\xE6\x8A\x95") == 0);
            CHECK(std::strcmp(
                app::localization::Get("Cycle %.2f"),
                "\xE5\x91\xA8\xE6\x9C\x9F %.2f") == 0);
            CHECK(std::strcmp(
                app::localization::Get("Grenade callout: A Site"),
                "\x41\xE5\x8C\x85\xE7\x82\xB9") == 0);
            CHECK(app::localization::Format(
                "Lineup: {} from {}",
                "\x41\xE5\x8C\x85\xE7\x82\xB9",
                "\x54\xE5\x87\xBA\xE7\x94\x9F\xE7\x82\xB9") ==
                "\xE4\xBB\x8E\x54\xE5\x87\xBA\xE7\x94\x9F\xE7\x82\xB9"
                "\xE6\x8A\x95\xE5\x90\x91\x41\xE5\x8C\x85\xE7\x82\xB9");
        }

        for (const float scale : kDpiScales) {
            RunLayout(scale, 560.0f * scale, 620.0f * scale);
            RunLayout(scale, 760.0f * scale, 620.0f * scale);
            RunLayout(scale, 1040.0f * scale, 760.0f * scale);
        }
    }
    app::localization::SetLanguage(originalLanguage, false);

    if (g_failedChecks != 0) {
        std::cerr << g_failedChecks << " UI smoke check(s) failed.\n";
        return 1;
    }

    std::cout << "UI smoke checks passed: " << g_framesTested << " frames, all ESP/Target settings, preview, runtime flag masters, three ESP styles, accuracy toggles, two languages and 9 viewport/DPI combinations.\n";
    return 0;
}
