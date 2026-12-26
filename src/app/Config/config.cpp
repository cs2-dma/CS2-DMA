#include "app/Config/config.h"
#include "app/Config/config_parse_utils.h"
#include "app/Config/profile_name_utils.h"
#include "app/Core/fallback_log.h"
#include "app/Core/globals.h"
#include "app/Config/project_paths.h"
#include "app/Config/user_state.h"
#include "app/Input/input_device_policy.h"
#include "app/Platform/file_replace.h"
#include "app/Platform/user_secret.h"
#include "Features/Target/target_policy.h"
#include "Features/ESP/Render/presentation_policy.h"
#include "Features/WebRadar/webradar.h"
#include "Features/WebRadar/web_remote.h"

#include <json/json.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cwchar>
#include <filesystem>
#include <sstream>
#include <mutex>
#include <optional>
#include <limits>
#include <string_view>
#include <system_error>
#include <thread>
#include <unordered_map>
#include <unordered_set>

namespace {
    using json = nlohmann::json;
    using IniSection = std::unordered_map<std::string, std::string>;
    using IniDocument = std::unordered_map<std::string, IniSection>;
    constexpr int kConfigVersion = 1;
    constexpr uintmax_t kMaxConfigBytes = 1024 * 1024;

    bool IsSupportedConfig(const json& root)
    {
        if (!root.is_object())
            return false;
        const auto version = root.find("configVersion");
        if (version != root.end() &&
            (!version->is_number_integer() || *version < 0 || *version > kConfigVersion))
            return false;
        for (const char* section : {"ESP", "Target", "Radar", "WebRadar", "UI", "Screen", "Settings"}) {
            const auto entry = root.find(section);
            if (entry != root.end() && !entry->is_object())
                return false;
        }
        return true;
    }

    enum class ExistingConfigStatus : uint8_t {
        Missing,
        Valid,
        UnsupportedSchema,
        CorruptOrEmpty,
    };

    ExistingConfigStatus InspectConfigDocument(const std::filesystem::path& path, json& root)
    {
        std::error_code ec;
        try {
            std::string contents;
            if (!app::platform::ReadFileBounded(path, kMaxConfigBytes, contents, ec))
                return ec == std::errc::no_such_file_or_directory ?
                    ExistingConfigStatus::Missing : ExistingConfigStatus::CorruptOrEmpty;
            bool tooDeep = false;
            root = json::parse(contents, [&](int depth, auto, auto&) {
                tooDeep = tooDeep || depth > 64;
                return !tooDeep;
            }, false);
            if (tooDeep || root.is_discarded() || !root.is_object())
                return ExistingConfigStatus::CorruptOrEmpty;
            return IsSupportedConfig(root)
                ? ExistingConfigStatus::Valid
                : ExistingConfigStatus::UnsupportedSchema;
        } catch (...) {
            return ExistingConfigStatus::CorruptOrEmpty;
        }
    }

    bool ReadConfigDocument(const std::filesystem::path& path, json& root)
    {
        return InspectConfigDocument(path, root) == ExistingConfigStatus::Valid;
    }

    bool PreserveConfigBackup(const std::filesystem::path& path)
    {
        std::error_code ec;
        if (!std::filesystem::exists(path, ec))
            return !ec;
        auto backup = path;
        backup += ".bak";
        if (std::filesystem::exists(backup, ec))
            return !ec;
        return std::filesystem::copy_file(path, backup, std::filesystem::copy_options::none, ec);
    }

    std::string s_activeProfile = "KevqDefault";
    std::mutex s_profileStateMutex;
    std::atomic<int64_t> s_nextDirtyCheckMs{0};

    std::string CopyActiveProfile()
    {
        std::lock_guard<std::mutex> lock(s_profileStateMutex);
        return s_activeProfile;
    }

    void SetActiveProfile(std::string profileName)
    {
        std::lock_guard<std::mutex> lock(s_profileStateMutex);
        s_activeProfile = std::move(profileName);
    }

    using app::config_parse::ParseBoolString;
    using app::config_parse::ParseFloatString;
    using app::config_parse::ParseIntString;
    using app::config_parse::ToLower;
    using app::config_parse::Trim;
    using app::profile_name::IsUsableProfileName;
    using app::profile_name::SanitizeProfileName;

    using app::paths::GetConfigDirectory;
    using app::paths::GetLegacyProfilesDirectory;

    std::filesystem::path BuildProfilePath(const std::string& profileName)
    {
        const std::string safeName = SanitizeProfileName(profileName);
        const auto directory = GetConfigDirectory();
        return directory.empty() ? std::filesystem::path{} : directory / (safeName + ".json");
    }

    std::vector<std::filesystem::path> CollectLegacyProfilePathCandidates(const std::string& profileName)
    {
        const std::string safeName = SanitizeProfileName(profileName);
        const auto configDirectory = GetConfigDirectory();
        const auto legacyDirectory = GetLegacyProfilesDirectory();
        return {
            configDirectory.empty() ? std::filesystem::path{} : configDirectory / (safeName + ".ini"),
            legacyDirectory.empty() ? std::filesystem::path{} : legacyDirectory / (safeName + ".ini"),
        };
    }

    std::array<float, 4> CopyColor(const float src[4])
    {
        return { src[0], src[1], src[2], src[3] };
    }

    void CopyColor(float dst[4], const std::array<float, 4>& src)
    {
        for (size_t i = 0; i < src.size(); ++i)
            dst[i] = src[i];
    }

    struct ScreenConfigSnapshot {
        bool vsyncEnabled = true;
        int fpsLimit = 0;
        app::display::MappingSettings mapping;

        bool operator==(const ScreenConfigSnapshot&) const = default;
    };

    struct ConfigSnapshot {
        app::state::EspSettings esp = {};
        app::state::TargetSettings target = {};
        app::state::RadarSettings radar = {};
        app::state::WebRadarSettings webRadar = {};
        app::state::UiSettings ui = {};
        ScreenConfigSnapshot screen = {};

        bool operator==(const ConfigSnapshot&) const = default;
    };

    bool s_hasLastCheckedDirtyState = false;
    std::string s_lastCheckedProfile;
    ConfigSnapshot s_lastCheckedSnapshot;
    webradar::remote::Settings s_lastCheckedRemote;
    uint64_t s_lastCheckedPasswordRevision = 0;

    ConfigSnapshot CaptureCurrentConfig()
    {
        std::lock_guard<std::recursive_mutex> lock(g::settingsMutex);
        return ConfigSnapshot {
            g::espSettings,
            g::targetSettings,
            g::radarSettings,
            g::webRadarSettings,
            g::uiSettings,
            { g::vsyncEnabled, g::fpsLimit, g::displaySettings.mapping }
        };
    }

    void ApplyConfig(const ConfigSnapshot& snapshot)
    {
        std::lock_guard<std::recursive_mutex> lock(g::settingsMutex);
        g::espSettings = snapshot.esp;
        g::targetSettings = snapshot.target;
        g::radarSettings = snapshot.radar;
        g::webRadarSettings = snapshot.webRadar;
        g::uiSettings = snapshot.ui;
        g::webRadarIntervalMs = std::clamp(
            g::webRadarIntervalMs,
            webradar::cfg::kMinRealtimeIntervalMs,
            webradar::cfg::kMaxRealtimeIntervalMs);
        g::vsyncEnabled = snapshot.screen.vsyncEnabled;
        g::fpsLimit = snapshot.screen.fpsLimit;
        g::displaySettings.mapping = snapshot.screen.mapping;
    }

    const ConfigSnapshot& GetDefaultConfig()
    {
        static const ConfigSnapshot defaults = {};
        return defaults;
    }

    void DeleteLegacyProfileFiles(const std::string& profileName)
    {
        std::unordered_set<std::filesystem::path> seen;
        for (const auto& path : CollectLegacyProfilePathCandidates(profileName)) {
            if (path.empty() || !seen.insert(path.lexically_normal()).second)
                continue;
            if (PreserveConfigBackup(path))
                app::platform::RemoveFileIfExists(path);
        }
    }

    void PersistActiveProfileName(const std::string& profileName)
    {
        if (!app::user_state::SaveActiveProfile(profileName))
            app::diagnostics::WriteFallbackError("Active profile preference could not be saved.");
    }

    std::string LoadPersistedActiveProfileName()
    {
        std::string profileName;
        if (!app::user_state::LoadActiveProfile(&profileName))
            return {};

        return IsUsableProfileName(profileName) ? profileName : std::string{};
    }

    json& EnsureSection(json& root, std::string_view sectionName)
    {
        json& section = root[std::string(sectionName)];
        if (!section.is_object())
            section = json::object();
        return section;
    }

    const json* FindSection(const json& root, std::string_view sectionName)
    {
        const auto it = root.find(std::string(sectionName));
        if (it == root.end() || !it->is_object())
            return nullptr;
        return &(*it);
    }

    void SaveColor(json& section, std::string_view key, const float color[4])
    {
        section[std::string(key)] = json::array({ color[0], color[1], color[2], color[3] });
    }

    void LoadBool(const json& root, std::string_view sectionName, std::string_view key, bool& value)
    {
        const json* section = FindSection(root, sectionName);
        if (!section)
            return;

        const auto it = section->find(std::string(key));
        if (it == section->end())
            return;

        if (it->is_boolean())
            value = it->get<bool>();
        else if (it->is_number_integer())
            value = it->get<int>() != 0;
        else if (it->is_string())
            value = ParseBoolString(it->get_ref<const std::string&>(), value);
    }

    void LoadInt(const json& root, std::string_view sectionName, std::string_view key, int& value)
    {
        const json* section = FindSection(root, sectionName);
        if (!section)
            return;

        const auto it = section->find(std::string(key));
        if (it == section->end())
            return;

        if (it->is_number_unsigned()) {
            const uint64_t candidate = it->get<uint64_t>();
            if (candidate <= static_cast<uint64_t>(std::numeric_limits<int>::max()))
                value = static_cast<int>(candidate);
        }
        else if (it->is_number_integer()) {
            const int64_t candidate = it->get<int64_t>();
            if (candidate >= static_cast<int64_t>(std::numeric_limits<int>::min()) &&
                candidate <= static_cast<int64_t>(std::numeric_limits<int>::max())) {
                value = static_cast<int>(candidate);
            }
        }
        else if (it->is_boolean())
            value = it->get<bool>() ? 1 : 0;
        else if (it->is_string())
            value = ParseIntString(it->get_ref<const std::string&>(), value);
    }

    void LoadFloat(const json& root, std::string_view sectionName, std::string_view key, float& value)
    {
        const json* section = FindSection(root, sectionName);
        if (!section)
            return;

        const auto it = section->find(std::string(key));
        if (it == section->end())
            return;

        if (it->is_number()) {
            const double candidate = it->get<double>();
            if (std::isfinite(candidate) &&
                std::fabs(candidate) <= static_cast<double>(std::numeric_limits<float>::max())) {
                value = static_cast<float>(candidate);
            }
        }
        else if (it->is_string())
            value = ParseFloatString(it->get_ref<const std::string&>(), value);
    }

    void LoadString(const json& root, std::string_view sectionName, std::string_view key, std::string& value)
    {
        const json* section = FindSection(root, sectionName);
        if (!section)
            return;

        const auto it = section->find(std::string(key));
        if (it != section->end() && it->is_string())
            value = it->get<std::string>();
    }

    void LoadColor(const json& root, std::string_view sectionName, std::string_view key, float color[4])
    {
        const json* section = FindSection(root, sectionName);
        if (!section)
            return;

        const auto it = section->find(std::string(key));
        if (it == section->end() || !it->is_array() || it->size() != 4)
            return;

        std::array<float, 4> parsed = CopyColor(color);
        for (size_t i = 0; i < parsed.size(); ++i) {
            if (!(*it)[i].is_number())
                return;
            const double candidate = (*it)[i].get<double>();
            if (!std::isfinite(candidate))
                return;
            parsed[i] = static_cast<float>(std::clamp(candidate, 0.0, 1.0));
        }
        CopyColor(color, parsed);
    }

    void LoadDisabledItemIds(const json& root, std::string_view sectionName, std::string_view key, std::bitset<1200>& mask)
    {
        const json* section = FindSection(root, sectionName);
        if (!section)
            return;

        const auto it = section->find(std::string(key));
        if (it == section->end() || !it->is_array())
            return;

        mask = app::state::CreateDefaultItemEspMask();
        for (const auto& value : *it) {
            if (!value.is_number_unsigned() && !value.is_number_integer())
                continue;
            uint64_t itemId = 0;
            if (value.is_number_unsigned()) {
                itemId = value.get<uint64_t>();
            } else {
                const int64_t signedItemId = value.get<int64_t>();
                if (signedItemId <= 0)
                    continue;
                itemId = static_cast<uint64_t>(signedItemId);
            }
            if (itemId > 0 && itemId < mask.size())
                mask.reset(static_cast<size_t>(itemId));
        }
    }

    const std::string* FindIniValue(const IniDocument& ini, std::string_view sectionName, std::string_view key)
    {
        const auto secIt = ini.find(std::string(sectionName));
        if (secIt == ini.end())
            return nullptr;

        const auto keyIt = secIt->second.find(std::string(key));
        if (keyIt == secIt->second.end())
            return nullptr;

        return &keyIt->second;
    }

    void LoadBool(const IniDocument& ini, std::string_view sectionName, std::string_view key, bool& value)
    {
        const std::string* raw = FindIniValue(ini, sectionName, key);
        if (raw != nullptr)
            value = ParseBoolString(*raw, value);
    }

    void LoadInt(const IniDocument& ini, std::string_view sectionName, std::string_view key, int& value)
    {
        const std::string* raw = FindIniValue(ini, sectionName, key);
        if (raw != nullptr)
            value = ParseIntString(*raw, value);
    }

    void LoadFloat(const IniDocument& ini, std::string_view sectionName, std::string_view key, float& value)
    {
        const std::string* raw = FindIniValue(ini, sectionName, key);
        if (raw != nullptr)
            value = ParseFloatString(*raw, value);
    }

    void LoadString(const IniDocument& ini, std::string_view sectionName, std::string_view key, std::string& value)
    {
        const std::string* raw = FindIniValue(ini, sectionName, key);
        if (raw != nullptr)
            value = *raw;
    }

    void LoadColor(const IniDocument& ini, std::string_view sectionName, std::string_view key, float color[4])
    {
        const std::string* raw = FindIniValue(ini, sectionName, key);
        if (raw == nullptr)
            return;

        const std::string_view value = *raw;
        std::array<float, 4> parsed = CopyColor(color);
        size_t start = 0;
        for (size_t i = 0; i < parsed.size(); ++i) {
            const size_t comma = value.find(',', start);
            if ((i + 1u < parsed.size() && comma == std::string_view::npos) ||
                (i + 1u == parsed.size() && comma != std::string_view::npos)) {
                return;
            }
            const size_t len =
                comma == std::string_view::npos ? value.size() - start : comma - start;
            const float candidate = ParseFloatString(
                value.substr(start, len),
                std::numeric_limits<float>::quiet_NaN());
            if (!std::isfinite(candidate))
                return;
            parsed[i] = std::clamp(candidate, 0.0f, 1.0f);
            start = comma == std::string_view::npos ? value.size() : comma + 1u;
        }
        CopyColor(color, parsed);
    }

    void LoadDisabledItemIds(const IniDocument& ini, std::string_view sectionName, std::string_view key, std::bitset<1200>& mask)
    {
        const std::string* raw = FindIniValue(ini, sectionName, key);
        if (raw == nullptr)
            return;

        mask = app::state::CreateDefaultItemEspMask();
        const std::string_view value = *raw;
        size_t start = 0;
        while (start < value.size()) {
            const size_t comma = value.find(',', start);
            const size_t len = (comma == std::string_view::npos) ? (value.size() - start) : (comma - start);
            const int itemId = ParseIntString(value.substr(start, len), -1);
            if (itemId > 0 && itemId < 1200)
                mask.reset(static_cast<size_t>(itemId));
            if (comma == std::string_view::npos)
                break;
            start = comma + 1;
        }
    }

    void ValidateLoadedValues()
    {
        constexpr int kVkEnd = 0x23;
        constexpr int kVkInsert = 0x2D;
        const ConfigSnapshot& defaults = GetDefaultConfig();

        const auto restoreOutsideRange = [](
            float& value,
            float minimum,
            float maximum,
            float fallback) {
            if (!std::isfinite(value) || value < minimum || value > maximum)
                value = fallback;
        };

        restoreOutsideRange(g::espNameFontSize, 0.0f, 24.0f, defaults.esp.nameFontSize);
        restoreOutsideRange(g::espWeaponTextSize, 0.0f, 24.0f, defaults.esp.weaponTextSize);
        restoreOutsideRange(g::espWeaponIconSize, 10.0f, 30.0f, defaults.esp.weaponIconSize);
        restoreOutsideRange(g::espWeaponAmmoSize, 0.0f, 24.0f, defaults.esp.weaponAmmoSize);
        restoreOutsideRange(g::espDistanceSize, 0.0f, 24.0f, defaults.esp.distanceSize);
        restoreOutsideRange(g::espFlagBlindSize, 0.0f, 24.0f, defaults.esp.flagBlindSize);
        restoreOutsideRange(g::espFlagScopedSize, 0.0f, 24.0f, defaults.esp.flagScopedSize);
        restoreOutsideRange(g::espFlagDefusingSize, 0.0f, 24.0f, defaults.esp.flagDefusingSize);
        restoreOutsideRange(g::espFlagKitSize, 0.0f, 24.0f, defaults.esp.flagKitSize);
        restoreOutsideRange(g::espFlagMoneySize, 0.0f, 24.0f, defaults.esp.flagMoneySize);
        restoreOutsideRange(g::espBombTextSize, 0.0f, 24.0f, defaults.esp.bombTextSize);
        restoreOutsideRange(g::espBoxThickness, 0.5f, 4.0f, defaults.esp.boxThickness);
        restoreOutsideRange(g::espSkeletonHeadScale, 0.5f, 2.0f, defaults.esp.skeletonHeadScale);
        if (g::espBoxStyle < 0 || g::espBoxStyle > 2)
            g::espBoxStyle = defaults.esp.boxStyle;
        if (g::espBoxCornerPercent < 10 || g::espBoxCornerPercent > 45)
            g::espBoxCornerPercent = defaults.esp.boxCornerPercent;
        if (g::espHealthColorMode < 0 || g::espHealthColorMode > 2)
            g::espHealthColorMode = defaults.esp.healthColorMode;
        if (g::espArmorColorMode < 0 || g::espArmorColorMode > 2)
            g::espArmorColorMode = defaults.esp.armorColorMode;
        {
            auto& p=g::espSettings.presentation;
            p.healthSide=std::clamp(p.healthSide,0,3); p.armorSide=std::clamp(p.armorSide,0,3);
            p.healthValueMode=std::clamp(p.healthValueMode,-1,2); p.armorValueMode=std::clamp(p.armorValueMode,-1,2);
            p.armorStyle=std::clamp(p.armorStyle,0,1); p.nameSide=std::clamp(p.nameSide,0,3);
            p.flagsSide=std::clamp(p.flagsSide,0,1); p.flagsStyle=std::clamp(p.flagsStyle,0,2);
            p.flagsLimit=std::clamp(p.flagsLimit,1,7); p.flagsOrder=esp::render::NormalizeFlagOrder(p.flagsOrder);
            p.snapOrigin=std::clamp(p.snapOrigin,-1,2); p.snapEndpoint=std::clamp(p.snapEndpoint,0,1);
            p.snapLimit=std::clamp(p.snapLimit,1,64);
            restoreOutsideRange(p.healthWidth,1.0f,8.0f,2.0f);
            restoreOutsideRange(p.armorWidth,1.0f,8.0f,2.0f);
            restoreOutsideRange(p.nameMaxWidth,50.0f,300.0f,150.0f);
            restoreOutsideRange(p.snapThickness,0.5f,4.0f,1.0f);
            restoreOutsideRange(p.snapOpacity,0.0f,1.0f,1.0f);
            restoreOutsideRange(p.snapMaxDistance,1.0f,500.0f,150.0f);
        }
        restoreOutsideRange(
            g::espSkeletonThickness,
            0.5f,
            4.0f,
            defaults.esp.skeletonThickness);
        if (g::targetSettings.fovUnit < 0 || g::targetSettings.fovUnit > 1) g::targetSettings.fovUnit = 0;
        restoreOutsideRange(g::targetSettings.fovDegrees, 0.25f, 30.0f, defaults.target.fovDegrees);
        g::targetFovRadius = target::policy::SanitizeFovRadius(
            g::targetFovRadius,
            defaults.target.fovRadius);
        g::targetAimBone = target::policy::SanitizeAimBone(
            g::targetAimBone,
            defaults.target.aimBone);
        g::targetTriggerAimBone = target::policy::SanitizeAimBone(
            g::targetTriggerAimBone,
            defaults.target.triggerAimBone);
        g::targetTriggerDelayMs = target::policy::SanitizeDelayMs(
            g::targetTriggerDelayMs,
            defaults.target.triggerDelayMs);
        for (size_t index = 0; index < g::targetWeaponProfiles.size(); ++index) {
            auto& profile = g::targetWeaponProfiles[index];
            const auto& fallback = defaults.target.weaponProfiles[index];
            if (profile.aimMotionStyle < -1 || profile.aimMotionStyle > 2) profile.aimMotionStyle = -1;
            profile.aimReactionMs = target::policy::SanitizeDelayMs(profile.aimReactionMs, 0);
            restoreOutsideRange(profile.aimAssistStrength, 0.0f, 100.0f, fallback.aimAssistStrength);
            restoreOutsideRange(profile.aimAssistMaxSpeed, 1.0f, 180.0f, fallback.aimAssistMaxSpeed);
            restoreOutsideRange(profile.aimAssistDeadzone, 0.0f, 1.0f, fallback.aimAssistDeadzone);
            restoreOutsideRange(profile.aimRecoilStrength, 0.0f, 100.0f, fallback.aimRecoilStrength);
            restoreOutsideRange(profile.aimMaxAcceleration, 50.0f, 5000.0f, fallback.aimMaxAcceleration);
            restoreOutsideRange(profile.aimMaxJerk, 1000.0f, 200000.0f, fallback.aimMaxJerk);
            restoreOutsideRange(profile.fovDegrees, 0.25f, 30.0f, fallback.fovDegrees);
            restoreOutsideRange(profile.aimWindGravity, 4.0f, 40.0f, fallback.aimWindGravity);
            restoreOutsideRange(profile.aimWindFluctuation, 0.0f, 40.0f, fallback.aimWindFluctuation);
            restoreOutsideRange(profile.aimWindMaxStep, 1.0f, 40.0f, fallback.aimWindMaxStep);
            restoreOutsideRange(profile.aimWindDistance, 1.0f, 40.0f, fallback.aimWindDistance);
            profile.fovRadius = target::policy::SanitizeFovRadius(
                profile.fovRadius,
                fallback.fovRadius);
            profile.aimSmoothing = target::policy::SanitizeSmoothing(
                profile.aimSmoothing,
                fallback.aimSmoothing);
            restoreOutsideRange(
                profile.aimMinimumDamage,
                1.0f,
                200.0f,
                fallback.aimMinimumDamage);
            profile.triggerSmoothing = target::policy::SanitizeSmoothing(
                profile.triggerSmoothing,
                fallback.triggerSmoothing);
            restoreOutsideRange(
                profile.hitchance,
                1.0f,
                100.0f,
                fallback.hitchance);
            restoreOutsideRange(
                profile.minimumDamage,
                1.0f,
                200.0f,
                fallback.minimumDamage);
        }
        g::targetAimActivationMode = target::policy::SanitizeActivationMode(
            g::targetAimActivationMode,
            defaults.target.aimActivationMode);
        g::targetTriggerActivationMode = target::policy::SanitizeActivationMode(
            g::targetTriggerActivationMode,
            defaults.target.triggerActivationMode);
        const auto validateTargetKey = [](int& key, int fallback) {
            if (key < 1 || key > 0xFE)
                key = fallback;
        };
        validateTargetKey(g::targetAimKey, defaults.target.aimKey);
        validateTargetKey(g::targetTriggerKey, defaults.target.triggerKey);
        restoreOutsideRange(g::grenadeHelperRadius, 4.0f, 64.0f, defaults.esp.grenadeHelperRadius);
        restoreOutsideRange(g::grenadeHelperThickness, 0.5f, 5.0f, defaults.esp.grenadeHelperThickness);
        restoreOutsideRange(g::grenadeHelperTextSize, 10.0f, 24.0f, defaults.esp.grenadeHelperTextSize);
        restoreOutsideRange(g::grenadeHelperMaxDistance, 500.0f, 6000.0f, defaults.esp.grenadeHelperMaxDistance);
        const auto validateGrenadeKey = [](int& key, int fallback) {
            if (key < 0x08 || key > 0xFE)
                key = fallback;
        };
        validateGrenadeKey(g::grenadeHelperToggleKey, defaults.esp.grenadeHelperToggleKey);
        validateGrenadeKey(g::grenadeHelperAddKey, defaults.esp.grenadeHelperAddKey);
        validateGrenadeKey(g::grenadeHelperDeleteKey, defaults.esp.grenadeHelperDeleteKey);

        if (g::radarMode < 0 || g::radarMode > 1)
            g::radarMode = defaults.radar.mode;
        restoreOutsideRange(g::radarSize, 100.0f, 400.0f, defaults.radar.size);
        g::displaySettings.mapping = app::display::Sanitize(g::displaySettings.mapping);
        g::radarSettings.hud = app::display::Sanitize(g::radarSettings.hud);
        restoreOutsideRange(g::radarDotSize, 2.0f, 8.0f, defaults.radar.dotSize);
        restoreOutsideRange(g::espOffscreenSize, 6.0f, 36.0f, defaults.esp.offscreenSize);
        restoreOutsideRange(
            g::radarWorldRotationDeg,
            -180.0f,
            180.0f,
            defaults.radar.worldRotationDeg);
        restoreOutsideRange(g::radarWorldScale, 0.50f, 1.50f, defaults.radar.worldScale);
        restoreOutsideRange(g::radarWorldOffsetX, -0.25f, 0.25f, defaults.radar.worldOffsetX);
        restoreOutsideRange(g::radarWorldOffsetY, -0.25f, 0.25f, defaults.radar.worldOffsetY);
        if (g::webRadarPort < 1025 || g::webRadarPort > 65535)
            g::webRadarPort = static_cast<int>(webradar::cfg::kDefaultListenPort);
        if (g::fpsLimit < 0)
            g::fpsLimit = 0;
        if (g::fpsLimit > 500)
            g::fpsLimit = 500;
        if (g::overlayMonitorIndex < 0)
            g::overlayMonitorIndex = defaults.ui.overlayMonitorIndex;
        if (!app::input::IsSelectableDeviceKind(g::inputDeviceKind))
            g::inputDeviceKind = defaults.ui.inputDeviceKind;
        if (g::inputDeviceMakcuBaud != 0 &&
            !app::input::IsMakcuBaudRate(static_cast<uint32_t>(g::inputDeviceMakcuBaud)))
            g::inputDeviceMakcuBaud = defaults.ui.inputDeviceMakcuBaud;
        if (g::inputDeviceNetPort < 0 || g::inputDeviceNetPort > 65535)
            g::inputDeviceNetPort = defaults.ui.inputDeviceNetPort;
        if (g::inputDeviceNetHost.size() > 64)
            g::inputDeviceNetHost.resize(64);
        if (g::inputDeviceNetKey.size() > 32)
            g::inputDeviceNetKey.resize(32);
        auto sanitizeOverlayPos = [](float& x, float& y, float defaultX, float defaultY) {
            constexpr float kMaxCoord = 12000.0f;
            if (!std::isfinite(x) || std::fabs(x) > kMaxCoord)
                x = defaultX;
            if (!std::isfinite(y) || std::fabs(y) > kMaxCoord)
                y = defaultY;
        };
        sanitizeOverlayPos(g::radarSpectatorListX, g::radarSpectatorListY, defaults.radar.spectatorListX, defaults.radar.spectatorListY);
        sanitizeOverlayPos(g::espBombTimerX, g::espBombTimerY, defaults.esp.bombTimerX, defaults.esp.bombTimerY);
        if (g::menuToggleKey < 0x08 || g::menuToggleKey > 0xFE || g::menuToggleKey == kVkEnd || g::menuToggleKey == kVkInsert)
            g::menuToggleKey = defaults.ui.menuToggleKey;
        if (g::overlayToggleKey < 0x08 || g::overlayToggleKey > 0xFE || g::overlayToggleKey == kVkEnd || g::overlayToggleKey == kVkInsert)
            g::overlayToggleKey = defaults.ui.overlayToggleKey;
        g::espItemEnabledMask.set(0, false);
        for (uint16_t id = 1; id < 1200; ++id) {
            if (app::state::IsKnifeItemId(id))
                g::espItemEnabledMask.set(id, false);
        }
        g::webRadarIntervalMs = std::clamp(
            g::webRadarIntervalMs,
            webradar::cfg::kMinRealtimeIntervalMs,
            webradar::cfg::kMaxRealtimeIntervalMs);
    }

    void ApplyLoadedConfig(const json& root)
    {
        #include "config_parts/config_apply_json_body.inl"
    }

    void ApplyLoadedConfig(const IniDocument& ini)
    {
        LoadBool(ini, "ESP", "Enabled", g::espEnabled);
        LoadBool(ini, "ESP", "Box", g::espBox);
        LoadBool(ini, "ESP", "Health", g::espHealth);
        LoadBool(ini, "ESP", "HealthText", g::espHealthText);
        LoadBool(ini, "ESP", "Armor", g::espArmor);
        LoadBool(ini, "ESP", "ArmorText", g::espArmorText);
        LoadBool(ini, "ESP", "Name", g::espName);
        LoadFloat(ini, "ESP", "NameFontSize", g::espNameFontSize);
        LoadBool(ini, "ESP", "Weapon", g::espWeapon);
        LoadBool(ini, "ESP", "WeaponText", g::espWeaponText);
        LoadFloat(ini, "ESP", "WeaponTextSize", g::espWeaponTextSize);
        LoadColor(ini, "ESP", "WeaponTextColor", g::espWeaponTextColor);
        LoadBool(ini, "ESP", "WeaponIcon", g::espWeaponIcon);
        LoadBool(ini, "ESP", "WeaponIconNoKnife", g::espWeaponIconNoKnife);
        LoadFloat(ini, "ESP", "WeaponIconSize", g::espWeaponIconSize);
        LoadColor(ini, "ESP", "WeaponIconColor", g::espWeaponIconColor);
        LoadBool(ini, "ESP", "WeaponAmmo", g::espWeaponAmmo);
        LoadFloat(ini, "ESP", "WeaponAmmoSize", g::espWeaponAmmoSize);
        LoadColor(ini, "ESP", "WeaponAmmoColor", g::espWeaponAmmoColor);
        LoadBool(ini, "ESP", "Distance", g::espDistance);
        LoadFloat(ini, "ESP", "DistanceSize", g::espDistanceSize);
        LoadBool(ini, "ESP", "Skeleton", g::espSkeleton);
        LoadBool(ini, "ESP", "SkeletonDots", g::espSkeletonDots);
        LoadBool(ini, "ESP", "SkeletonHeadCircle", g::espSkeletonHeadCircle);
        LoadFloat(ini, "ESP", "SkeletonHeadScale", g::espSkeletonHeadScale);
        LoadBool(ini, "ESP", "Snaplines", g::espSnaplines);
        LoadBool(ini, "ESP", "SnapFromTop", g::espSnaplineFromTop);
        LoadBool(ini, "ESP", "VisibilityColoring", g::espVisibilityColoring);
        LoadBool(ini, "ESP", "ShowTeammates", g::espShowTeammates);
        LoadBool(ini, "ESP", "OffscreenArrows", g::espOffscreenArrows);
        LoadBool(ini, "ESP", "Flags", g::espFlags);
        LoadBool(ini, "ESP", "Item", g::espItem);
        LoadBool(ini, "ESP", "ItemText", g::espItemText);
        LoadBool(ini, "ESP", "ItemIcon", g::espItemIcon);
        LoadBool(ini, "ESP", "ItemHighlight", g::espItemHighlight);
        LoadBool(ini, "ESP", "FlagBlind", g::espFlagBlind);
        LoadColor(ini, "ESP", "FlagBlindColor", g::espFlagBlindColor);
        LoadFloat(ini, "ESP", "FlagBlindSize", g::espFlagBlindSize);
        LoadBool(ini, "ESP", "FlagScoped", g::espFlagScoped);
        LoadColor(ini, "ESP", "FlagScopedColor", g::espFlagScopedColor);
        LoadFloat(ini, "ESP", "FlagScopedSize", g::espFlagScopedSize);
        LoadBool(ini, "ESP", "FlagDefusing", g::espFlagDefusing);
        LoadColor(ini, "ESP", "FlagDefusingColor", g::espFlagDefusingColor);
        LoadFloat(ini, "ESP", "FlagDefusingSize", g::espFlagDefusingSize);
        LoadBool(ini, "ESP", "FlagKit", g::espFlagKit);
        LoadColor(ini, "ESP", "FlagKitColor", g::espFlagKitColor);
        LoadFloat(ini, "ESP", "FlagKitSize", g::espFlagKitSize);
        LoadBool(ini, "ESP", "FlagMoney", g::espFlagMoney);
        LoadColor(ini, "ESP", "FlagMoneyColor", g::espFlagMoneyColor);
        LoadFloat(ini, "ESP", "FlagMoneySize", g::espFlagMoneySize);
        LoadBool(ini, "ESP", "World", g::espWorld);
        LoadBool(ini, "ESP", "WorldProjectiles", g::espWorldProjectiles);
        LoadBool(ini, "ESP", "WorldSmokeTimer", g::espWorldSmokeTimer);
        LoadBool(ini, "ESP", "WorldInfernoTimer", g::espWorldInfernoTimer);
        LoadBool(ini, "ESP", "WorldDecoyTimer", g::espWorldDecoyTimer);
        LoadBool(ini, "ESP", "WorldExplosiveTimer", g::espWorldExplosiveTimer);
        LoadBool(ini, "World", "GrenadeHelperEnabled", g::grenadeHelperEnabled);
        LoadBool(ini, "World", "GrenadeHelperVisible", g::grenadeHelperVisible);
        LoadBool(ini, "World", "FilterSmoke", g::grenadeHelperSmoke);
        LoadBool(ini, "World", "FilterMolotov", g::grenadeHelperMolotov);
        LoadBool(ini, "World", "FilterHE", g::grenadeHelperHe);
        LoadBool(ini, "World", "FilterFlash", g::grenadeHelperFlash);
        LoadInt(ini, "World", "ToggleKey", g::grenadeHelperToggleKey);
        LoadInt(ini, "World", "AddKey", g::grenadeHelperAddKey);
        LoadInt(ini, "World", "DeleteKey", g::grenadeHelperDeleteKey);
        LoadFloat(ini, "World", "CircleRadius", g::grenadeHelperRadius);
        LoadFloat(ini, "World", "CircleThickness", g::grenadeHelperThickness);
        LoadFloat(ini, "World", "TextSize", g::grenadeHelperTextSize);
        LoadFloat(ini, "World", "MaxDistance", g::grenadeHelperMaxDistance);
        LoadColor(ini, "World", "CircleColor", g::grenadeHelperCircleColor);
        LoadColor(ini, "World", "ActiveColor", g::grenadeHelperActiveColor);
        LoadColor(ini, "World", "AimColor", g::grenadeHelperAimColor);
        LoadColor(ini, "World", "TextColor", g::grenadeHelperTextColor);
        LoadBool(ini, "ESP", "BombInfo", g::espBombInfo);
        LoadBool(ini, "ESP", "BombText", g::espBombText);
        LoadBool(ini, "ESP", "BombTime", g::espBombTime);
        LoadBool(ini, "ESP", "BombTimerShowWithMenu", g::espBombTimerShowWithMenu);
        LoadFloat(ini, "ESP", "BombTextSize", g::espBombTextSize);
        LoadFloat(ini, "ESP", "BombTimerX", g::espBombTimerX);
        LoadFloat(ini, "ESP", "BombTimerY", g::espBombTimerY);
        LoadDisabledItemIds(ini, "ESP", "ItemHiddenIds", g::espItemEnabledMask);
        LoadFloat(ini, "ESP", "OffscreenSize", g::espOffscreenSize);
        LoadFloat(ini, "ESP", "BoxThickness", g::espBoxThickness);
        LoadInt(ini, "ESP", "BoxStyle", g::espBoxStyle);
        LoadInt(ini, "ESP", "BoxCornerPercent", g::espBoxCornerPercent);
        LoadFloat(ini, "ESP", "SkeletonThickness", g::espSkeletonThickness);
        LoadColor(ini, "ESP", "BoxColor", g::espBoxColor);
        LoadColor(ini, "ESP", "HealthColor", g::espHealthColor);
        LoadColor(ini, "ESP", "HealthLowColor", g::espHealthLowColor);
        LoadInt(ini, "ESP", "HealthColorMode", g::espHealthColorMode);
        LoadColor(ini, "ESP", "VisibleColor", g::espVisibleColor);
        LoadColor(ini, "ESP", "HiddenColor", g::espHiddenColor);
        LoadColor(ini, "ESP", "ArmorColor", g::espArmorColor);
        LoadColor(ini, "ESP", "ArmorLowColor", g::espArmorLowColor);
        LoadInt(ini, "ESP", "ArmorColorMode", g::espArmorColorMode);
        LoadColor(ini, "ESP", "NameColor", g::espNameColor);
        LoadColor(ini, "ESP", "DistanceColor", g::espDistanceColor);
        LoadColor(ini, "ESP", "SkeletonColor", g::espSkeletonColor);
        LoadColor(ini, "ESP", "SnaplineColor", g::espSnaplineColor);
        LoadColor(ini, "ESP", "OffscreenColor", g::espOffscreenColor);
        LoadColor(ini, "ESP", "FlagColor", g::espFlagColor);
        LoadColor(ini, "ESP", "WorldColor", g::espWorldColor);
        LoadColor(ini, "ESP", "WorldSmokeTimerColor", g::espWorldSmokeTimerColor);
        LoadColor(ini, "ESP", "WorldInfernoTimerColor", g::espWorldInfernoTimerColor);
        LoadColor(ini, "ESP", "ItemColor", g::espItemColor);
        LoadColor(ini, "ESP", "BombColor", g::espBombColor);

        LoadBool(ini, "Target", "Enabled", g::targetEnabled);
        LoadBool(ini, "Target", "FovEnabled", g::targetFovEnabled);
        LoadBool(ini, "Target", "FovPerWeapon", g::targetFovPerWeapon);
        LoadInt(ini, "Target", "FovUnit", g::targetSettings.fovUnit);
        LoadFloat(ini, "Target", "FovDegrees", g::targetSettings.fovDegrees);
        LoadFloat(ini, "Target", "FovRadius", g::targetFovRadius);
        LoadColor(ini, "Target", "FovColor", g::targetFovColor);
        LoadBool(ini, "Target", "AimbotEnabled", g::targetAimbotEnabled);
        LoadInt(ini, "Target", "AimKey", g::targetAimKey);
        LoadInt(ini, "Target", "AimActivationMode", g::targetAimActivationMode);
        LoadInt(ini, "Target", "AimBone", g::targetAimBone);
        LoadBool(ini, "Target", "AimVisibleOnly", g::targetAimVisibleOnly);
        LoadBool(ini, "Target", "AimPredictive", g::targetAimPredictive);
        LoadBool(ini, "Target", "AimRecoilControl", g::targetAimRecoilControl);
        LoadBool(ini, "Target", "AimHumanization", g::targetAimHumanization);
        LoadBool(ini, "Target", "AimTargetLock", g::targetAimTargetLock);
        LoadBool(ini, "Target", "TriggerbotEnabled", g::targetTriggerbotEnabled);
        LoadInt(ini, "Target", "TriggerKey", g::targetTriggerKey);
        LoadInt(ini, "Target", "TriggerActivationMode", g::targetTriggerActivationMode);
        LoadBool(ini, "Target", "TriggerAimAssist", g::targetTriggerAimAssist);
        LoadInt(ini, "Target", "TriggerAimBone", g::targetTriggerAimBone);
        LoadBool(ini, "Target", "TriggerAimPredictive", g::targetTriggerAimPredictive);
        LoadBool(ini, "Target", "TriggerAimRecoilControl", g::targetTriggerAimRecoilControl);
        LoadBool(ini, "Target", "TriggerAimHumanization", g::targetTriggerAimHumanization);
        LoadBool(ini, "Target", "TriggerTargetLock", g::targetTriggerTargetLock);
        LoadInt(ini, "Target", "TriggerDelayMs", g::targetTriggerDelayMs);
        LoadBool(ini, "Target", "TriggerVisibleOnly", g::targetTriggerVisibleOnly);
        LoadBool(ini, "Target", "TriggerAutoShot", g::targetTriggerAutoShot);
        for (size_t index = 0; index < g::targetWeaponProfiles.size(); ++index) {
            const std::string prefix = "WeaponProfile" +
                std::to_string(index);
            auto& profile = g::targetWeaponProfiles[index];
            LoadFloat(ini, "Target", "AimSmoothing", profile.aimSmoothing);
            LoadFloat(ini, "Target", "TriggerAimSmoothing", profile.triggerSmoothing);
            LoadFloat(ini, "Target", (prefix + "FovRadius").c_str(), profile.fovRadius);
            LoadFloat(ini, "Target", (prefix + "AimSmoothing").c_str(), profile.aimSmoothing);
            LoadBool(ini, "Target", (prefix + "AimSoftAssist").c_str(), profile.aimSoftAssist);
            LoadInt(ini, "Target", (prefix + "AimMotionStyle").c_str(), profile.aimMotionStyle);
            LoadInt(ini, "Target", (prefix + "AimReactionMs").c_str(), profile.aimReactionMs);
            LoadBool(ini, "Target", (prefix + "TriggerForceCenter").c_str(), profile.triggerForceCenter);
            LoadFloat(ini, "Target", (prefix + "AimAssistStrength").c_str(), profile.aimAssistStrength);
            LoadFloat(ini, "Target", (prefix + "AimAssistMaxSpeed").c_str(), profile.aimAssistMaxSpeed);
            LoadFloat(ini, "Target", (prefix + "AimAssistDeadzone").c_str(), profile.aimAssistDeadzone);
            LoadFloat(ini, "Target", (prefix + "AimRecoilStrength").c_str(), profile.aimRecoilStrength);
            LoadBool(ini, "Target", (prefix + "AimWindMouse").c_str(), profile.aimWindMouse);
            LoadFloat(ini, "Target", (prefix + "AimWindGravity").c_str(), profile.aimWindGravity);
            LoadFloat(ini, "Target", (prefix + "AimWindFluctuation").c_str(), profile.aimWindFluctuation);
            LoadFloat(ini, "Target", (prefix + "AimWindMaxStep").c_str(), profile.aimWindMaxStep);
            LoadFloat(ini, "Target", (prefix + "AimWindDistance").c_str(), profile.aimWindDistance);
            LoadFloat(ini, "Target", (prefix + "TriggerSmoothing").c_str(), profile.triggerSmoothing);
            LoadFloat(ini, "Target", (prefix + "Hitchance").c_str(), profile.hitchance);
            LoadFloat(ini, "Target", (prefix + "MinimumDamage").c_str(), profile.minimumDamage);
            LoadBool(ini, "Target", (prefix + "Autowall").c_str(), profile.autowall);
            profile.aimMinimumDamage = profile.minimumDamage;
            profile.aimAutowall = profile.autowall;
            LoadFloat(ini, "Target", (prefix + "AimMinimumDamage").c_str(), profile.aimMinimumDamage);
            LoadBool(ini, "Target", (prefix + "AimAutowall").c_str(), profile.aimAutowall);
            LoadBool(ini, "Target", (prefix + "AimDamageCheck").c_str(), profile.aimDamageCheck);
            LoadFloat(ini, "Target", (prefix + "TriggerHitchance").c_str(), profile.hitchance);
            LoadBool(ini, "Target", (prefix + "TriggerHitchanceEnabled").c_str(), profile.hitchanceEnabled);
            LoadBool(ini, "Target", (prefix + "TriggerSeedWindowEnabled").c_str(), profile.seedWindowEnabled);
            LoadFloat(ini, "Target", (prefix + "TriggerMinimumDamage").c_str(), profile.minimumDamage);
            LoadBool(ini, "Target", (prefix + "TriggerAutowall").c_str(), profile.autowall);
        }

        LoadBool(ini, "Radar", "Enabled", g::radarEnabled);
        LoadInt(ini, "Radar", "Mode", g::radarMode);
        LoadBool(ini, "Radar", "ShowLocalDot", g::radarShowLocalDot);
        LoadBool(ini, "Radar", "ShowAngles", g::radarShowAngles);
        LoadBool(ini, "Radar", "ShowCrosshair", g::radarShowCrosshair);
        LoadBool(ini, "Radar", "ShowBomb", g::radarShowBomb);
        LoadFloat(ini, "Radar", "Size", g::radarSize);
        LoadFloat(ini, "Radar", "DotSize", g::radarDotSize);
        LoadFloat(ini, "Radar", "WorldRotationDeg", g::radarWorldRotationDeg);
        LoadFloat(ini, "Radar", "WorldScale", g::radarWorldScale);
        LoadFloat(ini, "Radar", "WorldOffsetX", g::radarWorldOffsetX);
        LoadFloat(ini, "Radar", "WorldOffsetY", g::radarWorldOffsetY);
        LoadBool(ini, "Radar", "StaticFlipX", g::radarStaticFlipX);
        LoadColor(ini, "Radar", "BgColor", g::radarBgColor);
        LoadColor(ini, "Radar", "BorderColor", g::radarBorderColor);
        LoadColor(ini, "Radar", "DotColor", g::radarDotColor);
        LoadColor(ini, "Radar", "BombColor", g::radarBombColor);
        LoadColor(ini, "Radar", "AngleColor", g::radarAngleColor);
        LoadBool(ini, "Radar", "SpectatorList", g::radarSpectatorList);
        LoadBool(ini, "Radar", "SpectatorListShowWithMenu", g::radarSpectatorListShowWithMenu);
        LoadFloat(ini, "Radar", "SpectatorListX", g::radarSpectatorListX);
        LoadFloat(ini, "Radar", "SpectatorListY", g::radarSpectatorListY);

        LoadBool(ini, "WEBRadar", "Enabled", g::webRadarEnabled);
        LoadInt(ini, "WEBRadar", "Port", g::webRadarPort);
        LoadString(ini, "WEBRadar", "MapOverride", g::webRadarMapOverride);

        LoadBool(ini, "Screen", "VSync", g::vsyncEnabled);
        LoadInt(ini, "Screen", "FPSLimit", g::fpsLimit);

        LoadBool(ini, "UI", "EspPreviewOpen", g::espPreviewOpen);
        LoadBool(ini, "UI", "RadarCalibrationOpen", g::radarCalibrationOpen);
        LoadBool(ini, "UI", "WebRadarQrOpen", g::webRadarQrOpen);
        LoadBool(ini, "UI", "WebRadarDebugOpen", g::webRadarDebugOpen);
        LoadInt(ini, "UI", "MenuToggleKey", g::menuToggleKey);
        LoadInt(ini, "UI", "OverlayToggleKey", g::overlayToggleKey);
        LoadInt(ini, "UI", "InputDeviceKind", g::inputDeviceKind);
        LoadInt(ini, "UI", "InputDeviceMakcuBaud", g::inputDeviceMakcuBaud);
        LoadString(ini, "UI", "InputDeviceNetHost", g::inputDeviceNetHost);
        LoadInt(ini, "UI", "InputDeviceNetPort", g::inputDeviceNetPort);
        LoadString(ini, "UI", "InputDeviceNetKey", g::inputDeviceNetKey);
    }

    IniDocument ParseIniFile(const std::filesystem::path& path)
    {
        IniDocument ini;
        std::string contents;
        std::error_code ec;
        if (!app::platform::ReadFileBounded(path, kMaxConfigBytes, contents, ec))
            return ini;
        std::istringstream file(std::move(contents));

        std::string currentSection;
        std::string line;
        while (std::getline(file, line)) {
            if (!line.empty() && line.back() == '\r')
                line.pop_back();
            if (line.size() >= 3 &&
                static_cast<unsigned char>(line[0]) == 0xEF &&
                static_cast<unsigned char>(line[1]) == 0xBB &&
                static_cast<unsigned char>(line[2]) == 0xBF) {
                line.erase(0, 3);
            }

            const std::string trimmed = Trim(line);
            if (trimmed.empty() || trimmed[0] == ';' || trimmed[0] == '#')
                continue;

            if (trimmed.front() == '[' && trimmed.back() == ']') {
                currentSection = Trim(std::string_view(trimmed).substr(1, trimmed.size() - 2));
                continue;
            }

            const size_t eq = trimmed.find('=');
            if (eq == std::string::npos)
                continue;

            const std::string key = Trim(std::string_view(trimmed).substr(0, eq));
            const std::string value = Trim(std::string_view(trimmed).substr(eq + 1));
            if (!key.empty())
                ini[currentSection][key] = value;
        }

        return ini;
    }

    bool WriteJsonConfig(const std::filesystem::path& jsonPath, const json& finalRoot)
    {
        if (!IsSupportedConfig(finalRoot))
            return false;
        const auto& path = jsonPath;
        std::error_code ec;
        app::platform::FileTransactionLock transaction(path);
        if (!transaction)
            return false;
        json merged;
        const auto status = InspectConfigDocument(path, merged);
        if (status == ExistingConfigStatus::Missing)
            return app::platform::WriteFileAtomically(path, finalRoot.dump(4), ec);
        if (status != ExistingConfigStatus::Valid || !PreserveConfigBackup(path))
            return false;
        merged.merge_patch(finalRoot);
        return app::platform::WriteFileAtomically(path, merged.dump(4), ec);
    }

    bool SaveJsonConfig(const std::filesystem::path& jsonPath)
    {
        json snapshot;
        {
            std::lock_guard<std::recursive_mutex> lock(g::settingsMutex);
            #include "config_parts/config_save_json_body.inl"
            snapshot = std::move(root);
        }
        return WriteJsonConfig(jsonPath, snapshot);
    }

    bool LoadJsonConfig(const std::filesystem::path& jsonPath)
    {
        json loadedRoot;
        if (!ReadConfigDocument(jsonPath, loadedRoot))
            return false;

        {
            std::lock_guard<std::recursive_mutex> lock(g::settingsMutex);
            const ConfigSnapshot previous = CaptureCurrentConfig();
            try {
                ApplyConfig(GetDefaultConfig());
                ApplyLoadedConfig(loadedRoot);
                ValidateLoadedValues();
            } catch (...) {
                ApplyConfig(previous);
                return false;
            }
            g::configJustLoaded = true;

        }
        return true;
    }

    bool LoadFromLegacyPath(const std::filesystem::path& path)
    {
        const IniDocument ini = ParseIniFile(path);
        if (ini.empty())
            return false;

        {
            std::lock_guard<std::recursive_mutex> lock(g::settingsMutex);
            ApplyConfig(GetDefaultConfig());
            ApplyLoadedConfig(ini);
            ValidateLoadedValues();
            g::configJustLoaded = true;

        }
        return true;
    }

    bool MigrateLegacyProfileToJson(const std::string& profileName)
    {
        if (!IsUsableProfileName(profileName))
            return false;
        const std::string cleanName = SanitizeProfileName(profileName);
        const auto jsonPath = BuildProfilePath(cleanName);
        if (jsonPath.empty()) return false;

        std::error_code ec;
        if (std::filesystem::exists(jsonPath, ec)) {
            json existing;
            return ReadConfigDocument(jsonPath, existing);
        }
        if (ec) return false;

        std::filesystem::path legacySource;
        std::unordered_set<std::filesystem::path> seen;
        for (const auto& candidate : CollectLegacyProfilePathCandidates(cleanName)) {
            if (candidate.empty() || !seen.insert(candidate.lexically_normal()).second)
                continue;

            ec.clear();
            if (std::filesystem::exists(candidate, ec)) {
                legacySource = candidate;
                break;
            }
        }

        if (legacySource.empty())
            return false;

        std::lock_guard<std::recursive_mutex> settingsLock(g::settingsMutex);
        const ConfigSnapshot savedSnapshot = CaptureCurrentConfig();
        const std::string savedActiveProfile = CopyActiveProfile();
        const bool savedJustLoaded = g::configJustLoaded;

        const bool migrated = LoadFromLegacyPath(legacySource) && SaveJsonConfig(jsonPath);

        ApplyConfig(savedSnapshot);
        SetActiveProfile(savedActiveProfile);
        g::configJustLoaded = savedJustLoaded;

        if (migrated)
            DeleteLegacyProfileFiles(cleanName);

        return migrated;
    }

    std::vector<std::string> DiscoverProfiles()
    {
        std::unordered_map<std::string,std::string> profiles, legacy;
        const auto scan = [&](const std::filesystem::path& directory, bool includeJson) {
            if (directory.empty()) return;
            std::error_code ec;
            for (std::filesystem::directory_iterator it(directory, ec), end; !ec && it != end; it.increment(ec)) {
                const auto& path = it->path();
                const auto extension = path.extension();
                const bool ini = _wcsicmp(extension.c_str(), L".ini") == 0;
                if (!ini && (!includeJson || _wcsicmp(extension.c_str(), L".json") != 0)) continue;
                std::error_code statusError;
                if (!it->is_regular_file(statusError)) continue;
                if (ini) {
                    const auto bytes = it->file_size(statusError);
                    if (statusError || bytes == 0 || bytes > kMaxConfigBytes) continue;
                }
                const auto stem = path.stem();
                if (std::any_of(stem.native().begin(), stem.native().end(), [](wchar_t c) { return c > 127; }))
                    continue;
                const auto name = stem.string();
                if (IsUsableProfileName(name)) (ini ? legacy : profiles).try_emplace(ToLower(name), name);
            }
        };
        const auto configDir = GetConfigDirectory();
        const auto legacyDir = GetLegacyProfilesDirectory();
        scan(configDir, true);
        if (legacyDir != configDir) scan(legacyDir, false);
        profiles.merge(legacy);
        std::vector<std::string> result;
        result.reserve(profiles.size());
        for (auto& entry : profiles) result.push_back(std::move(entry.second));
        std::sort(result.begin(), result.end());
        return result;
    }
}

namespace {
    struct ProfileSaveJob {
        std::string profile;
        json root;
        webradar::remote::Settings remote;
        uint64_t sequence = 0;
        std::optional<std::string> protectedPassword;
        std::chrono::steady_clock::time_point retryAt{};
    };

    std::mutex s_asyncSaveMutex;
    std::condition_variable_any s_asyncSaveCv;
    std::unordered_map<std::string, ProfileSaveJob> s_pendingSaves;
    std::unordered_map<std::string, ProfileSaveJob> s_failedSaves;
    std::mutex s_profileWriteMutex;
    std::unordered_map<std::string, uint64_t> s_writtenSequences;
    uint64_t s_remoteWrittenSequence = 0;
    uint64_t s_saveSequence = 0;
    bool s_asyncSaveActive = false;
    bool s_asyncSaveStarted = false;
    std::jthread s_asyncSaveThread;

    ProfileSaveJob CaptureProfileSave(const std::string& profileName)
    {
        std::lock_guard<std::recursive_mutex> lock(g::settingsMutex);
        #include "config_parts/config_save_json_body.inl"
        return {SanitizeProfileName(profileName), std::move(root),
            webradar::remote::CaptureSettingsFromGlobals(false), ++s_saveSequence,
            app::platform::ProtectUserSecret(g::webRadarRemotePassword)};
    }

    bool SaveProfileContents(const ProfileSaveJob& job)
    {
        std::lock_guard<std::mutex> writeLock(s_profileWriteMutex);
        auto& written = s_writtenSequences[ToLower(job.profile)];
        if (job.sequence <= written)
            return true;
        const bool updateRemote = job.sequence > s_remoteWrittenSequence;
        if ((updateRemote && !job.protectedPassword) || !WriteJsonConfig(BuildProfilePath(job.profile), job.root))
            return false;
        if (updateRemote) {
            if (!webradar::remote::SaveProtectedSettings(job.profile, job.remote, *job.protectedPassword))
                return false;
            s_remoteWrittenSequence = job.sequence;
        }
        written = job.sequence;
        {
            std::lock_guard<std::mutex> lock(s_asyncSaveMutex);
            const auto key = ToLower(job.profile);
            const auto failed = s_failedSaves.find(key);
            if (failed != s_failedSaves.end() && failed->second.sequence <= written)
                s_failedSaves.erase(failed);
        }
        DeleteLegacyProfileFiles(job.profile);
        return true;
    }

    void AsyncSaveLoop(const std::stop_token& stopToken) noexcept
    {
        for (;;) {
            ProfileSaveJob job;
            {
                std::unique_lock<std::mutex> lock(s_asyncSaveMutex);
                for (;;) {
                    if (!s_pendingSaves.empty() || stopToken.stop_requested())
                        break;
                    auto nextRetry = std::chrono::steady_clock::time_point::max();
                    const auto now = std::chrono::steady_clock::now();
                    for (auto it = s_failedSaves.begin(); it != s_failedSaves.end();) {
                        if (!it->second.protectedPassword) {
                            ++it;
                            continue;
                        }
                        const auto when = it->second.retryAt;
                        if (when <= now) {
                            s_pendingSaves.insert_or_assign(it->first, std::move(it->second));
                            it = s_failedSaves.erase(it);
                        } else {
                            nextRetry = (std::min)(nextRetry, when);
                            ++it;
                        }
                    }
                    if (!s_pendingSaves.empty())
                        break;
                    if (nextRetry == std::chrono::steady_clock::time_point::max())
                        s_asyncSaveCv.wait(lock, stopToken, [&] { return !s_pendingSaves.empty(); });
                    else
                        s_asyncSaveCv.wait_until(lock, stopToken, nextRetry, [&] { return !s_pendingSaves.empty(); });
                }
                if (s_pendingSaves.empty())
                    break;
                auto it = s_pendingSaves.begin();
                job = std::move(it->second);
                s_pendingSaves.erase(it);
                s_asyncSaveActive = true;
            }
            bool saved = false;
            try {
                saved = SaveProfileContents(job);
            } catch (...) {
                app::diagnostics::WriteFallbackError("Config snapshot save failed");
            }
            {
                std::scoped_lock lock(s_profileWriteMutex, s_asyncSaveMutex);
                const auto key = ToLower(job.profile);
                if (!saved && s_writtenSequences[key] < job.sequence) {
                    job.retryAt = std::chrono::steady_clock::now() + std::chrono::seconds(2);
                    const auto pending = s_pendingSaves.find(key);
                    const auto failed = s_failedSaves.find(key);
                    if ((pending == s_pendingSaves.end() || pending->second.sequence < job.sequence) &&
                        (failed == s_failedSaves.end() || failed->second.sequence < job.sequence))
                        s_failedSaves.insert_or_assign(key, std::move(job));
                }
                s_asyncSaveActive = false;
            }
            s_asyncSaveCv.notify_all();
        }
    }

    void QueueProfileSave(ProfileSaveJob job)
    {
        std::lock_guard<std::mutex> lock(s_asyncSaveMutex);
        const auto key = ToLower(job.profile);
        if (!s_asyncSaveStarted) {
            s_asyncSaveThread = std::jthread(AsyncSaveLoop);
            s_asyncSaveStarted = true;
        }
        s_pendingSaves.insert_or_assign(key, std::move(job));
        s_failedSaves.erase(key);
        s_asyncSaveCv.notify_one();
    }
}

void config::Save()
{
    SaveNamed(CopyActiveProfile());
}

config::AsyncSaveStatus config::GetAsyncSaveStatus()
{
    std::lock_guard<std::mutex> lock(s_asyncSaveMutex);
    return {s_pendingSaves.size(), s_failedSaves.size(), s_asyncSaveActive};
}

void config::SaveAsync()
{
    std::lock_guard<std::recursive_mutex> lock(g::settingsMutex);
    QueueProfileSave(CaptureProfileSave(CopyActiveProfile()));
}

void config::SaveIfDirty(bool checkNow)
{
    constexpr int64_t kDirtyCheckIntervalMs = 200;
    const int64_t nowMs = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
    int64_t nextCheckMs = s_nextDirtyCheckMs.load(std::memory_order_relaxed);
    if (checkNow)
        s_nextDirtyCheckMs.store(nowMs + kDirtyCheckIntervalMs, std::memory_order_relaxed);
    else if (nowMs < nextCheckMs || !s_nextDirtyCheckMs.compare_exchange_strong(
            nextCheckMs, nowMs + kDirtyCheckIntervalMs, std::memory_order_relaxed))
        return;
    std::lock_guard<std::recursive_mutex> lock(g::settingsMutex);
    const std::string activeProfile = CopyActiveProfile();
    const ConfigSnapshot currentSnapshot = CaptureCurrentConfig();
    const webradar::remote::Settings currentRemote = webradar::remote::CaptureSettingsFromGlobals(false);
    const uint64_t passwordRevision = g::webRadarRemotePasswordRevision;
    if (s_hasLastCheckedDirtyState &&
        s_lastCheckedProfile == activeProfile &&
        s_lastCheckedSnapshot == currentSnapshot &&
        s_lastCheckedRemote == currentRemote && s_lastCheckedPasswordRevision == passwordRevision) {
        std::lock_guard<std::mutex> saveLock(s_asyncSaveMutex);
        const auto failed = s_failedSaves.find(ToLower(activeProfile));
        if (failed == s_failedSaves.end() || failed->second.protectedPassword ||
            std::chrono::steady_clock::now() < failed->second.retryAt)
            return;
    }
    s_lastCheckedProfile = activeProfile;
    s_lastCheckedSnapshot = currentSnapshot;
    s_lastCheckedRemote = currentRemote;
    s_lastCheckedPasswordRevision = passwordRevision;
    s_hasLastCheckedDirtyState = true;
    QueueProfileSave(CaptureProfileSave(activeProfile));
}

bool config::FlushAsyncSaves()
{
    SaveAsync();
    {
        std::unique_lock<std::mutex> lock(s_asyncSaveMutex);
        for (auto it = s_failedSaves.begin(); it != s_failedSaves.end();) {
            if (it->second.protectedPassword && !s_pendingSaves.contains(it->first)) {
                s_pendingSaves.emplace(it->first, std::move(it->second));
                it = s_failedSaves.erase(it);
            } else {
                ++it;
            }
        }
        s_asyncSaveCv.notify_one();
        const auto idle = [] {
            return s_pendingSaves.empty() && !s_asyncSaveActive;
        };
        if (!s_asyncSaveCv.wait_for(lock, std::chrono::seconds(3), idle)) {
            app::diagnostics::WriteFallbackError("Waiting for configuration storage to finish during shutdown.");
            s_asyncSaveCv.wait(lock, idle);
        }
        s_asyncSaveThread.request_stop();
        s_asyncSaveCv.notify_one();
    }
    if (s_asyncSaveThread.joinable())
        s_asyncSaveThread.join();
    std::lock_guard<std::mutex> lock(s_asyncSaveMutex);
    s_asyncSaveStarted = false;
    const bool saved = s_failedSaves.empty();
    if (!saved)
        app::diagnostics::WriteFallbackError("Some configuration changes could not be saved.");
    return saved;
}

void config::Load()
{
    const std::string persistedProfile = LoadPersistedActiveProfileName();
    const auto activeProfile = persistedProfile.empty() ? CopyActiveProfile() : persistedProfile;
    if (!LoadNamed(activeProfile) && activeProfile != "KevqDefault")
        LoadNamed("KevqDefault");
}

bool config::SaveNamed(const std::string& profileName)
{
    if (!IsUsableProfileName(profileName))
        return false;
    const std::string cleanName = SanitizeProfileName(profileName);
    if (!SaveProfileContents(CaptureProfileSave(cleanName)))
        return false;

    SetActiveProfile(cleanName);
    PersistActiveProfileName(cleanName);
    return true;
}

bool config::LoadNamed(const std::string& profileName)
{
    if (!IsUsableProfileName(profileName))
        return false;
    {
        std::unique_lock<std::mutex> pendingLock(s_asyncSaveMutex);
        if (!s_asyncSaveCv.wait_for(pendingLock, std::chrono::seconds(3),
                [] { return s_pendingSaves.empty() && !s_asyncSaveActive; }))
            return false;
    }
    std::lock_guard<std::mutex> writeLock(s_profileWriteMutex);
    const auto path = BuildProfilePath(profileName);
    std::error_code ec;
    if (path.empty() || (!std::filesystem::exists(path, ec) && (ec || !MigrateLegacyProfileToJson(profileName))))
        return false;
    if (!LoadJsonConfig(path))
        return false;

    SetActiveProfile(profileName);
    webradar::remote::LoadSettings(profileName);
    PersistActiveProfileName(profileName);
    return true;
}

std::vector<std::string> config::ListProfiles()
{
    return DiscoverProfiles();
}

std::string config::GetActiveProfile()
{
    return CopyActiveProfile();
}
