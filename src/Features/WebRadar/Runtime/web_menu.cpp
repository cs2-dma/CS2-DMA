#include "Features/WebRadar/web_menu.h"
#include "Features/ESP/Render/presentation_policy.h"
#include "app/Config/config.h"
#include "app/Config/project_paths.h"
#include "app/Core/build_info.h"
#include "app/Core/globals.h"
#include "app/Localization/localization.h"
#include "app/Platform/file_replace.h"
#include "app/Input/input_device.h"
#include "app/Platform/overlay.h"
#include "app/Bootstrap/version_update.h"
#include "Features/ESP/esp.h"

#include <bcrypt.h>
#include <json/json.hpp>
#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cmath>
#include <format>
#include <mutex>
#include <optional>
#include <set>
#include <deque>

namespace webradar::menu {
namespace {
    using Clock = std::chrono::steady_clock;
    using Language = app::localization::Language;

    struct Style {
        const char* key;
        int min, max;
        float* value = nullptr;
        int scale = 0;
        bool* toggle = nullptr;
        int* choice = nullptr;
        const bool* legacyText = nullptr;

        Style(const char* name, int lo, int hi, float* target, int factor = 0)
            : key(name), min(lo), max(hi), value(target), scale(factor) {}

        Style(const char* name, bool& enabled)
            : key(name), min(0), max(1), toggle(&enabled) {}

        Style(const char* name, int lo, int hi, int& selected, const bool* legacy = nullptr)
            : key(name), min(lo), max(hi), choice(&selected), legacyText(legacy) {}

        int Read() const {
            if (toggle) return *toggle ? 1 : 0;
            if (choice) return legacyText ? esp::render::ValueMode(*choice, *legacyText) : std::clamp(*choice, min, max);
            const auto quantize = [](float v, int factor, int lo, int hi) {
                return std::isfinite(v) ? static_cast<int>(std::lround(std::clamp(v * factor,
                    static_cast<float>(lo), static_cast<float>(hi)))) : lo;
            };
            if (scale) return quantize(*value, scale, min, max);
            int rgb = 0;
            for (int i = 0; i < 3; ++i) rgb = (rgb << 8) | quantize(value[i], 255, 0, 255);
            return rgb;
        }

        void Apply(int n) const {
            if (toggle) *toggle = n != 0;
            else if (choice) *choice = n;
            else if (scale) *value = static_cast<float>(n) / scale;
            else for (int i = 0; i < 3; ++i) value[i] = ((n >> (16 - 8 * i)) & 255) / 255.f;
        }
    };

    const Style styles[] = {
        {"esp", g::espEnabled},
        {"bones", g::espSkeleton},
        {"team", g::espShowTeammates},
        {"flags", g::espFlags},
        {"visibility", g::espVisibilityColoring},
        {"weapon", g::espWeapon},
        {"bomb", g::espBombInfo},
        {"radar", g::radarEnabled},
        {"world", g::espWorld},
        {"items", g::espItem},
        {"helper", g::grenadeHelperEnabled},
        {"target", g::targetEnabled},
        {"aim", g::targetAimbotEnabled},
        {"trigger", g::targetTriggerbotEnabled},
        {"preview", g::espPreviewOpen},
        {"box", g::espBox},
        {"health", g::espHealth},
        {"armor", g::espArmor},
        {"lines", g::espSnaplines},
        {"arrows", g::espOffscreenArrows},
        {"ring", g::targetFovEnabled},
        {"boxStyle",0,2,g::espBoxStyle},
        {"cornerLength",10,45,g::espBoxCornerPercent},
        {"boxColor",0,0xffffff,g::espBoxColor},
        {"boxWidth",5,40,&g::espBoxThickness,10},
        {"showDots", g::espSkeletonDots},
        {"headCircle", g::espSkeletonHeadCircle},
        {"headScale",5,20,&g::espSkeletonHeadScale,10},
        {"boneColor",0,0xffffff,g::espSkeletonColor},
        {"boneWidth",5,40,&g::espSkeletonThickness,10},
        {"healthMode",0,2,g::espHealthColorMode},
        {"healthSide",0,3,g::espSettings.presentation.healthSide},
        {"healthValues",0,2,g::espSettings.presentation.healthValueMode,&g::espHealthText},
        {"healthTrail", g::espSettings.presentation.healthTrail},
        {"healthColor",0,0xffffff,g::espHealthColor},
        {"healthLow",0,0xffffff,g::espHealthLowColor},
        {"healthWidth",10,80,&g::espSettings.presentation.healthWidth,10},
        {"armorMode",0,2,g::espArmorColorMode},
        {"armorSide",0,3,g::espSettings.presentation.armorSide},
        {"armorValues",0,2,g::espSettings.presentation.armorValueMode,&g::espArmorText},
        {"armorStyle",0,1,g::espSettings.presentation.armorStyle},
        {"armorColor",0,0xffffff,g::espArmorColor},
        {"armorLow",0,0xffffff,g::espArmorLowColor},
        {"armorWidth",10,80,&g::espSettings.presentation.armorWidth,10},
        {"nameSide",0,3,g::espSettings.presentation.nameSide},
        {"nameMaxWidth",50,300,&g::espSettings.presentation.nameMaxWidth,1},
        {"flagsStyle",0,2,g::espSettings.presentation.flagsStyle},
        {"flagsSide",0,1,g::espSettings.presentation.flagsSide},
        {"flagsLimit",1,7,g::espSettings.presentation.flagsLimit},
        {"compactMoney", g::espSettings.presentation.compactMoney},
        {"nameColor",0,0xffffff,g::espNameColor},
        {"nameSize",0,24,&g::espNameFontSize,1},
        {"distanceColor",0,0xffffff,g::espDistanceColor},
        {"distanceSize",0,24,&g::espDistanceSize,1},
        {"blindColor",0,0xffffff,g::espFlagBlindColor},
        {"blindSize",0,24,&g::espFlagBlindSize,1},
        {"scopedColor",0,0xffffff,g::espFlagScopedColor},
        {"scopedSize",0,24,&g::espFlagScopedSize,1},
        {"defuseColor",0,0xffffff,g::espFlagDefusingColor},
        {"defuseSize",0,24,&g::espFlagDefusingSize,1},
        {"kitColor",0,0xffffff,g::espFlagKitColor},
        {"kitSize",0,24,&g::espFlagKitSize,1},
        {"moneyColor",0,0xffffff,g::espFlagMoneyColor},
        {"moneySize",0,24,&g::espFlagMoneySize,1},
        {"visibleColor",0,0xffffff,g::espVisibleColor},
        {"hiddenColor",0,0xffffff,g::espHiddenColor},
        {"unknownColor",0,0xffffff,g::espSettings.presentation.unknownColor},
        {"textColor",0,0xffffff,g::espWeaponTextColor},
        {"textSize",0,24,&g::espWeaponTextSize,1},
        {"iconColor",0,0xffffff,g::espWeaponIconColor},
        {"iconSize",10,30,&g::espWeaponIconSize,1},
        {"ammoColor",0,0xffffff,g::espWeaponAmmoColor},
        {"ammoSize",0,24,&g::espWeaponAmmoSize,1},
        {"bombColor",0,0xffffff,g::espBombColor},
        {"bombSize",0,24,&g::espBombTextSize,1},
        {"lineColor",0,0xffffff,g::espSnaplineColor},
        {"lineWidth",5,40,&g::espSettings.presentation.snapThickness,10},
        {"arrowColor",0,0xffffff,g::espOffscreenColor},
        {"arrowSize",6,36,&g::espOffscreenSize,1},
        {"worldColor",0,0xffffff,g::espWorldColor},
        {"smokeColor",0,0xffffff,g::espWorldSmokeTimerColor},
        {"fireColor",0,0xffffff,g::espWorldInfernoTimerColor},
        {"itemColor",0,0xffffff,g::espItemColor},
        {"helperColor",0,0xffffff,g::grenadeHelperCircleColor},
        {"helperText",0,0xffffff,g::grenadeHelperTextColor},
        {"dotColor",0,0xffffff,g::radarDotColor},
        {"dotSize",20,80,&g::radarDotSize,10},
        {"angleColor",0,0xffffff,g::radarAngleColor},
        {"radarBomb",0,0xffffff,g::radarBombColor},
        {"bgColor",0,0xffffff,g::radarBgColor},
        {"borderColor",0,0xffffff,g::radarBorderColor},
        {"ringColor",0,0xffffff,g::targetFovColor}
    };

    struct DeviceView {
        int baud, port;
        std::string host, key;
        int state, error;
        std::string endpoint;
        uint32_t systemError, activeBaud;
        bool operator==(const DeviceView&) const = default;
    };

    struct ReleaseView {
        bool checking, canCheck, available;
        std::string latest, url;
        int state;
        bool operator==(const ReleaseView&) const = default;
    };

    struct View {
        std::string profile;
        int width, height, monitor, menuKey, overlayKey;
        bool vsync, motion;
        int fps;
        Language language;
        app::display::MappingSettings layout;
        int device;
        DeviceView input;
        ReleaseView updates;
        std::vector<std::string> profiles, monitors;
        std::array<int, std::size(styles)> style{};
        bool operator==(const View&) const = default;
    };

    View Capture()
    {
        View view{config::GetActiveProfile(), g::screenWidth, g::screenHeight,
            g::overlayMonitorIndex, g::menuToggleKey, g::overlayToggleKey,
            g::vsyncEnabled, g::uiSettings.menuMotion, g::fpsLimit,
            app::localization::GetLanguage(), app::display::Sanitize(g::displaySettings.mapping), g::inputDeviceKind};
        for (size_t i = 0; i < view.style.size(); ++i) view.style[i] = styles[i].Read();
        const auto input = app::input::GetDeviceStatus();
        view.input = {g::inputDeviceMakcuBaud, g::inputDeviceNetPort,
            g::inputDeviceNetHost, g::inputDeviceNetKey, static_cast<int>(input.state),
            static_cast<int>(input.error), input.port, input.systemError, input.serialBaudRate};
        const auto release = app::updates::GetStatus();
        view.updates = {release.checking, release.canCheck, release.updateAvailable,
            release.latestTag, release.releaseUrl, static_cast<int>(release.state)};
        static auto nextCatalog = Clock::time_point{};
        static std::vector<std::string> profiles, monitors;
        if (Clock::now() >= nextCatalog) {
            profiles = config::ListProfiles();
            monitors = overlay::GetMonitorNames();
            nextCatalog = Clock::now() + std::chrono::seconds(1);
        }
        view.profiles = profiles;
        if (std::find(view.profiles.begin(),view.profiles.end(),view.profile) == view.profiles.end())
            view.profiles.push_back(view.profile);
        view.monitors = monitors;
        return view;
    }

    struct Field {
        std::string_view key;
        int min, max;
        void (*apply)(int);
    };

    constexpr Field fields[] = {
        {"menuKey", 48, 123, [](int n) { g::menuToggleKey = n; }},
        {"overlayKey", 48, 123, [](int n) { g::overlayToggleKey = n; }},
        {"vsync", 0, 1, [](int n) { g::vsyncEnabled = n != 0; }},
        {"motion", 0, 1, [](int n) { g::uiSettings.menuMotion = n != 0; }},
        {"fps", 0, 500, [](int n) { g::fpsLimit = n; }},
        {"language", 0, 1, [](int n) { app::localization::SetLanguage(static_cast<Language>(n)); }},
        {"automatic", 0, 1, [](int n) { g::displaySettings.mapping.autoAspect = n != 0; }},
        {"width", 320, 16384, [](int n) { g::displaySettings.mapping.gameWidth = n; }},
        {"height", 240, 16384, [](int n) { g::displaySettings.mapping.gameHeight = n; }},
        {"scaling", 0, 2, [](int n) { g::displaySettings.mapping.scaling = n; }},
        {"left", 0, 950, [](int n) { g::displaySettings.mapping.x = n / 1000.f; }},
        {"top", 0, 950, [](int n) { g::displaySettings.mapping.y = n / 1000.f; }},
        {"areaWidth", 50, 1000, [](int n) { g::displaySettings.mapping.width = n / 1000.f; }},
        {"areaHeight", 50, 1000, [](int n) { g::displaySettings.mapping.height = n / 1000.f; }},
        {"reset", 1, 1, [](int) { g::displaySettings.mapping = {}; }}
    };

    bool ValidShortcut(int key)
    {
        return (key >= '0' && key <= '9') || (key >= 'A' && key <= 'Z') ||
            (key >= VK_F1 && key <= VK_F12);
    }

    struct Edit {
        const Field* field;
        const Style* style;
        int value;
        bool lan;
        Clock::time_point expires;
        bool Applicable(const View& before, const View& after) const {
            if (before.profile != after.profile) return false;
            if (style) {
                const auto i = static_cast<size_t>(style - styles);
                return before.style[i] == after.style[i];
            }
            if (field->key == "vsync") return before.vsync == after.vsync;
            if (field->key == "fps") return before.fps == after.fps;
            if (field->key == "motion") return before.motion == after.motion;
            if (field->key == "language") return before.language == after.language;
            if (field->key == "menuKey") return before.menuKey == after.menuKey && value != after.overlayKey;
            if (field->key == "overlayKey") return before.overlayKey == after.overlayKey && value != after.menuKey;
            return before.layout == after.layout;
        }
    };

    struct AccessPolicy {
        AccessMode mode = AccessMode::Approval;
        std::set<std::string> trusted;
    };

    struct Pairing {
        std::string digest;
        std::string challenge;
        Clock::time_point expires;
    };

    struct Shared {
        std::mutex mutex;
        bool enabled = false;
        bool allowLan = false;
        std::optional<AccessPolicy> policy;
        std::optional<Pairing> pairing;
        std::string code;
        std::optional<View> view;
        std::optional<Edit> pending;
        struct Command {
            std::string id, owner, name;
            nlohmann::json argument;
            uint64_t revision;
            bool lan;
            Clock::time_point expires;
            std::optional<Reply> result;
        };
        std::deque<Command> commands;
        uint64_t revision = GetTickCount64();
        Clock::time_point updated{};
        Clock::time_point demand{};
    } state;

    std::string Serialize(const View& v, uint64_t revision, bool local)
    {
        const auto& m = v.layout;
        const auto permille = [](float f) { return static_cast<int>(std::lround(f * 1000.f)); };
        nlohmann::json body = {
            {"version", KEVQDMA_VERSION_TAG}, {"revision", revision}, {"local", local},
            {"profile", v.profile}, {"size", std::format("{} x {}", v.width, v.height)},
            {"monitor", v.monitor + 1}, {"menuKey", v.menuKey}, {"overlayKey", v.overlayKey},
            {"vsync", v.vsync}, {"fps", v.fps}, {"motion", v.motion}, {"device", v.device},
            {"language", static_cast<int>(v.language)}, {"automatic", m.autoAspect},
            {"width", m.gameWidth}, {"height", m.gameHeight}, {"scaling", m.scaling},
            {"defaultMapping", m == app::display::MappingSettings{}},
            {"left", permille(m.x)}, {"top", permille(m.y)},
            {"areaWidth", permille(m.width)}, {"areaHeight", permille(m.height)}
        };
        const auto& input = v.input;
        body["input"] = {{"kind",v.device},{"baud",input.baud},{"port",input.port},
            {"host",input.host},{"key",input.key},{"state",input.state},{"error",input.error},
            {"endpoint",input.endpoint},{"systemError",input.systemError},{"activeBaud",input.activeBaud}};
        const auto& updates = v.updates;
        body["updates"] = {{"checking",updates.checking},{"canCheck",updates.canCheck},
            {"available",updates.available},{"latest",updates.latest},{"url",updates.url},{"state",updates.state}};
        body["profiles"] = v.profiles;
        body["monitors"] = v.monitors;
        for (size_t i = 0; i < v.style.size(); ++i) {
            const auto& style = styles[i];
            if (style.toggle) body[style.key] = v.style[i] != 0;
            else body[style.key] = v.style[i];
        }
        return body.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
    }

    constexpr size_t maxTrusted = 16;

    template<size_t N>
    std::string Hex(const std::array<unsigned char, N>& bytes)
    {
        constexpr char digits[] = "0123456789ABCDEF";
        std::string result;
        result.reserve(2 * N);
        for (auto byte : bytes) {
            result += digits[byte >> 4];
            result += digits[byte & 15];
        }
        return result;
    }

    template<size_t N>
    std::string RandomCode()
    {
        std::array<unsigned char, N> bytes{};
        if (BCryptGenRandom(nullptr, bytes.data(), static_cast<ULONG>(N),
            BCRYPT_USE_SYSTEM_PREFERRED_RNG) < 0) return {};
        return Hex(bytes);
    }

    bool ValidKey(std::string_view key)
    {
        return key.size() == 64 && key.find_first_not_of("0123456789ABCDEF") == std::string_view::npos;
    }

    std::string Digest(std::string_view key)
    {
        if (!ValidKey(key)) return {};
        std::array<unsigned char, 32> hash{};
        std::array<unsigned char, 64> input{};
        std::copy(key.begin(), key.end(), input.begin());
        if (BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, input.data(), static_cast<ULONG>(input.size()),
            hash.data(), static_cast<ULONG>(hash.size())) < 0) return {};
        return Hex(hash);
    }

    AccessPolicy LoadPolicy()
    {
        const AccessPolicy closed{AccessMode::Off, {}};
        const auto path = app::paths::GetWebMenuAccessPath();
        if (path.empty()) return closed;
        std::error_code ec;
        std::string contents;
        if (!app::platform::ReadFileBounded(path, 4096, contents, ec))
            return ec == std::errc::no_such_file_or_directory ? AccessPolicy{} : closed;
        const auto data = nlohmann::json::parse(contents, nullptr, false);
        if (!data.contains("mode") || !data.contains("trusted") || !data["trusted"].is_array() ||
            data["trusted"].size() > maxTrusted) return closed;
        if (data["mode"] == "code") return {AccessMode::Code, {}};
        if (data["mode"] != "approval") return closed;
        AccessPolicy policy;
        for (const auto& entry : data["trusted"]) {
            if (!entry.is_string() || !ValidKey(entry.get_ref<const std::string&>())) return closed;
            policy.trusted.insert(entry.get<std::string>());
        }
        return policy;
    }

    bool SavePolicy(const AccessPolicy& policy)
    {
        const auto path = app::paths::GetWebMenuAccessPath();
        if (path.empty()) return false;
        const auto mode = policy.mode == AccessMode::Approval ? "approval" :
            policy.mode == AccessMode::Code ? "code" : "off";
        std::error_code ec;
        const nlohmann::json data{{"mode", mode}, {"trusted", policy.trusted}};
        return app::platform::WriteFileAtomically(path, data.dump(), ec);
    }

    void Revoke()
    {
        state.pairing.reset();
        state.code.clear();
        if (state.pending && state.pending->lan) state.pending.reset();
        std::erase_if(state.commands,[](const auto& command) { return command.lan; });
    }

    void ExpirePairing(Clock::time_point now)
    {
        if (state.pairing && now >= state.pairing->expires) state.pairing.reset();
    }

    std::optional<Reply> Authorize(std::string_view code, std::string_view browser, bool pair, Clock::time_point now)
    {
        if (!state.allowLan || !state.policy || state.policy->mode == AccessMode::Off)
            return Reply{403, R"({"error":"locked"})"};
        if (state.policy->mode == AccessMode::Code) {
            if (state.code.empty() || code != state.code) return Reply{403, R"({"error":"code"})"};
            return {};
        }
        const auto digest = Digest(browser);
        if (digest.empty()) return Reply{403, R"({"error":"approval"})"};
        if (state.policy->trusted.contains(digest)) return {};
        ExpirePairing(now);
        if (state.policy->trusted.size() >= maxTrusted) return Reply{403, R"({"error":"limit"})"};
        if (pair && !state.pairing) {
            auto challenge = RandomCode<4>();
            if (challenge.empty()) return Reply{403, R"({"error":"locked"})"};
            state.pairing = Pairing{digest, std::move(challenge), now + std::chrono::seconds(90)};
        }
        if (state.pairing && state.pairing->digest == digest)
            return Reply{403, nlohmann::json{{"error","waiting"},{"challenge",state.pairing->challenge}}.dump()};
        return Reply{403, state.pairing ? R"({"error":"busy"})" : R"({"error":"approval"})"};
    }

    template<class T>
    bool Number(std::string_view s, T& value)
    {
        if (s.empty()) return false;
        const auto result = std::from_chars(s.data(), s.data() + s.size(), value);
        return result.ec == std::errc{} && result.ptr == s.data() + s.size();
    }

    bool ValidCommand(const std::string& name, const nlohmann::json& arg)
    {
        if (name == "deviceConfig") {
            if (!arg.is_object() || arg.size() != 5 ||
                !arg.contains("kind") || !arg["kind"].is_number_integer() ||
                !arg.contains("baud") || !arg["baud"].is_number_integer() ||
                !arg.contains("port") || !arg["port"].is_number_integer() ||
                !arg.contains("host") || !arg["host"].is_string() ||
                !arg.contains("key") || !arg["key"].is_string()) return false;
            const auto kind = arg["kind"].get<int64_t>(), baud = arg["baud"].get<int64_t>(),
                port = arg["port"].get<int64_t>();
            return kind >= 1 && kind <= 4 && port >= 0 && port <= 65535 &&
                baud >= 0 && baud <= 4000000 && (baud == 0 || app::input::IsMakcuBaudRate(static_cast<uint32_t>(baud))) &&
                arg["host"].get_ref<const std::string&>().size() <= 64 &&
                arg["key"].get_ref<const std::string&>().size() <= 32;
        }
        if (name == "saveProfile" || name == "loadProfile") {
            if (!arg.is_string()) return false;
            const auto& value = arg.get_ref<const std::string&>();
            return !value.empty() && value.size() <= 128 && value != "." && value != ".." &&
                value.find_first_of("/\\:*?\"<>|\r\n") == std::string::npos &&
                std::none_of(value.begin(),value.end(),[](unsigned char c) { return c < 32; });
        }
        if (name == "monitor") return arg.is_number_integer() && arg.get<int64_t>() >= 0 && arg.get<int64_t>() < 64;
        return arg.is_null() && (name == "connect" || name == "disconnect" || name == "testMovement" ||
            name == "refreshCache" || name == "checkUpdates");
    }

    Reply Execute(const Shared::Command& command)
    {
        namespace input = app::input;
        const auto& name = command.name;
        bool ok = false;
        std::string message;
        if (name == "deviceConfig") {
            const auto& arg = command.argument;
            g::inputDeviceKind = arg["kind"].get<int>();
            g::inputDeviceMakcuBaud = arg["baud"].get<int>();
            g::inputDeviceNetHost = arg["host"].get<std::string>();
            g::inputDeviceNetPort = arg["port"].get<int>();
            g::inputDeviceNetKey = arg["key"].get<std::string>();
            input::SetSelectedDevice(static_cast<input::DeviceKind>(g::inputDeviceKind));
            input::SetKmBoxNetConfig({g::inputDeviceNetHost,static_cast<uint16_t>(g::inputDeviceNetPort),g::inputDeviceNetKey});
            ok = true;
            message = "Input device updated.";
        } else if (name == "connect") {
            const auto kind = static_cast<input::DeviceKind>(g::inputDeviceKind);
            if (input::IsNetworkDeviceKind(kind) && !input::IsValidKmBoxNetworkConfig(g::inputDeviceNetHost,
                static_cast<uint16_t>(std::clamp(g::inputDeviceNetPort,0,65535)),g::inputDeviceNetKey)) {
                message = "Enter a valid IP, port, and UUID";
            } else {
                input::SetSelectedDevice(kind);
                input::SetKmBoxNetConfig({g::inputDeviceNetHost,static_cast<uint16_t>(g::inputDeviceNetPort),g::inputDeviceNetKey});
                ok = input::RequestConnectAndTest(kind == input::DeviceKind::Makcu ? g::inputDeviceMakcuBaud : 0);
                message = ok ? "Input device connection requested." : "Connection failed";
            }
        } else if (name == "disconnect") {
            ok = input::RequestDisconnect();
            message = ok ? "Input device disconnected." : "Device communication failed";
        } else if (name == "testMovement") {
            ok = input::RequestMovementTest();
            message = ok ? "Movement test started." : "Not connected";
        } else if (name == "saveProfile") {
            ok = config::SaveNamed(command.argument.get<std::string>());
            message = ok ? "Profile saved." : "Profile could not be saved.";
        } else if (name == "loadProfile") {
            ok = config::LoadNamed(command.argument.get<std::string>());
            if (ok) esp::RequestCacheRefresh();
            message = ok ? "Profile loaded." : "Failed to load profile.";
        } else if (name == "refreshCache") {
            esp::RequestCacheRefresh();
            ok = true;
            message = "Cache refresh requested.";
        } else if (name == "monitor") {
            const auto monitors = overlay::GetMonitorNames();
            const auto index = command.argument.get<size_t>();
            if (index < monitors.size()) {
                g::overlayMonitorIndex = static_cast<int>(index);
                ok = true;
            }
            message = ok ? "Monitor updated." : "Monitor unavailable.";
        } else if (name == "checkUpdates") {
            ok = app::updates::RequestCheck();
            message = ok ? "Release check requested." : "Please wait...";
        }
        return {200,nlohmann::json{{"id",command.id},{"ok",ok},{"message",message}}.dump()};
    }
}

AccessStatus Access()
{
    std::lock_guard lock(state.mutex);
    ExpirePairing(Clock::now());
    return {state.policy ? state.policy->mode : AccessMode::Off, state.code,
        state.pairing ? state.pairing->challenge : "", state.policy ? state.policy->trusted.size() : 0};
}

bool SetAccess(AccessMode mode)
{
    std::lock_guard lock(state.mutex);
    if (!state.enabled || !state.allowLan) return false;
    const AccessPolicy next{mode, {}};
    auto code = mode == AccessMode::Code ? RandomCode<6>() : std::string{};
    if ((mode == AccessMode::Code && code.empty()) || !SavePolicy(next)) return false;
    Revoke();
    state.policy = next;
    state.code = std::move(code);
    return true;
}

bool Decide(std::string_view challenge, bool approve)
{
    std::lock_guard lock(state.mutex);
    ExpirePairing(Clock::now());
    if (!state.pairing || state.pairing->challenge != challenge || !state.policy ||
        state.policy->mode != AccessMode::Approval) return false;
    if (approve) {
        auto next = *state.policy;
        next.trusted.insert(state.pairing->digest);
        if (!SavePolicy(next)) return false;
        state.policy = std::move(next);
    }
    state.pairing.reset();
    return true;
}

void Reset()
{
    std::lock_guard lock(state.mutex);
    Revoke();
    state.policy.reset();
    state.enabled = state.allowLan = false;
    state.view.reset();
    state.pending.reset();
    state.commands.clear();
    state.demand = {};
}

void Sync()
{
    std::lock_guard settingsLock(g::settingsMutex);
    const auto now = Clock::now();
    std::lock_guard lock(state.mutex);
    state.enabled = g::webRadarEnabled;
    state.allowLan = g::webRadarBindLan;
    if (!state.enabled || !state.allowLan) {
        Revoke();
        state.policy.reset();
    } else if (!state.policy) {
        state.policy = LoadPolicy();
        if (state.policy->mode == AccessMode::Code) state.code = RandomCode<6>();
    }
    if (!state.enabled || now > state.demand) {
        state.view.reset();
        state.pending.reset();
        return;
    }

    auto next = Capture();
    for (auto& command : state.commands) {
        if (command.result) continue;
        if (now >= command.expires || command.revision != state.revision) {
            command.result = Reply{200,nlohmann::json{{"id",command.id},{"ok",false},
                {"message","Settings changed on desktop. Try again."}}.dump()};
        } else {
            try { command.result = Execute(command); }
            catch (...) { command.result = Reply{200,nlohmann::json{{"id",command.id},{"ok",false},
                {"message","Operation failed."}}.dump()}; }
        }
        next = Capture();
    }
    if (state.pending) {
        const Edit edit = *state.pending;
        if (now < edit.expires && state.view && edit.Applicable(*state.view, next)) {
            const auto previousLayout = g::displaySettings.mapping;
            if (edit.style) edit.style->Apply(edit.value);
            else edit.field->apply(edit.value);
            if (previousLayout != g::displaySettings.mapping)
                g::displaySettings.mapping = app::display::Sanitize(g::displaySettings.mapping);
            next = Capture();
        }
        state.pending.reset();
    }
    if (next != state.view) {
        state.view = std::move(next);
        ++state.revision;
    }
    state.updated = now;
}

Reply Request(bool loopback, std::string_view code, std::string_view action, std::string_view browser)
{
    const auto now = Clock::now();
    std::unique_lock lock(state.mutex);
    if (!state.enabled) return {403, R"({"error":"disabled"})"};
    if (!loopback) {
        if (auto denied = Authorize(code, browser, action == "pair", now)) return *denied;
    }

    if (action == "diagnostics" || action == "dashboard") return {200,"{}"};
    state.demand = now + std::chrono::seconds(3);
    const std::string owner = loopback ? "local" : state.policy->mode == AccessMode::Code ? state.code : std::string(browser);
    if (action.starts_with("result:")) {
        for (const auto& command : state.commands) if (command.id == action.substr(7) && command.owner == owner)
            return command.result ? *command.result : Reply{202,"{}"};
        return {404,"{}"};
    }
    if (action.starts_with("{")) {
        if (action.size() > 2048) return {400,"{}"};
        const auto data = nlohmann::json::parse(action,nullptr,false);
        if (!data.is_object() || !data.contains("id") || !data["id"].is_string() ||
            !data.contains("action") || !data["action"].is_string() ||
            !data.contains("argument") || !data.contains("revision") || !data["revision"].is_number_unsigned())
            return {400,"{}"};
        const auto id = data["id"].get<std::string>(), name = data["action"].get<std::string>();
        if (id.size() != 32 || id.find_first_not_of("0123456789ABCDEF") != std::string::npos ||
            !ValidCommand(name,data["argument"])) return {400,"{}"};
        for (const auto& command : state.commands) if (command.id == id) {
            if (command.owner != owner || command.name != name || command.argument != data["argument"]) return {409,"{}"};
            return command.result ? *command.result : Reply{202,"{}"};
        }
        if (!state.view || state.pending || data["revision"].get<uint64_t>() != state.revision ||
            now - state.updated > std::chrono::milliseconds(1500) ||
            std::any_of(state.commands.begin(),state.commands.end(),[](const auto& c){return !c.result;}))
            return {409,"{}"};
        while (state.commands.size() >= 32) state.commands.pop_front();
        state.commands.push_back({id,owner,name,data["argument"],state.revision,!loopback,
            now + std::chrono::seconds(10),{}});
        return {202,"{}"};
    }
    if (action == "read" || action == "pair" || action.starts_with("read:")) {
        if (!state.view || state.pending || now - state.updated > std::chrono::milliseconds(1500))
            return {202, "{}"};
        uint64_t seen = 0;
        if (action.starts_with("read:") && Number(action.substr(5), seen) && seen == state.revision)
            return {200, R"({"unchanged":true})"};
        const auto view = *state.view;
        const auto revision = state.revision;
        lock.unlock();
        return {200, Serialize(view, revision, loopback)};
    }

    const size_t sep = action.find(':');
    const size_t last = action.rfind(':');
    uint64_t revision = 0;
    int value = 0;
    if (sep == last || !Number(action.substr(0, sep), revision) ||
        !Number(action.substr(last + 1), value)) return {400, "{}"};
    const auto key = action.substr(sep + 1, last - sep - 1);
    const Field* field = nullptr;
    const Style* style = nullptr;
    for (const auto& f : fields) if (key == f.key) { field = &f; break; }
    if (!field) for (const auto& s : styles) if (key == s.key) { style = &s; break; }
    if ((!field && !style) || (field && (value < field->min || value > field->max)) ||
        (style && (value < style->min || value > style->max))) return {400, "{}"};
    if ((key == "menuKey" || key == "overlayKey") && !ValidShortcut(value)) return {400, "{}"};
    if (!state.view || state.pending || revision != state.revision ||
        std::any_of(state.commands.begin(),state.commands.end(),[](const auto& c){return !c.result;}) ||
        now - state.updated > std::chrono::milliseconds(1500)) return {409, "{}"};
    if ((key == "menuKey" && value == state.view->overlayKey) ||
        (key == "overlayKey" && value == state.view->menuKey)) return {400, "{}"};
    state.pending = Edit{field, style, value, !loopback, now + std::chrono::milliseconds(1250)};
    return {202, "{}"};
}
}
