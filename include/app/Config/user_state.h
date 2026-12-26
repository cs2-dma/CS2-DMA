#pragma once

#include "app/Config/project_paths.h"
#include "app/Platform/file_replace.h"
#include "app/Core/fallback_log.h"
#include "app/Config/profile_name_utils.h"

#include <json/json.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <mutex>
#include <string>
#include <string_view>

namespace app::user_state
{
    inline constexpr auto kDefaultActiveProfile = app::profile_name::kDefaultProfileName;
    inline std::recursive_mutex s_stateMutex;

    struct RadarCalibrationRecord
    {
        float rotationDeg = 0.0f;
        float scale = 1.0f;
        float baseOffsetX = 0.0f;
        float baseOffsetY = 0.0f;
        float offsetX = 0.0f;
        float offsetY = 0.0f;
        bool hasOverview = false;
        float overviewPosX = 0.0f;
        float overviewPosY = 0.0f;
        float overviewScale = 0.0f;
    };

    inline std::filesystem::path GetPath()
    {
        const auto settingsDir = app::paths::GetSettingsDirectory();
        if (settingsDir.empty())
            return {};
        return settingsDir / "user_state.json";
    }

    inline std::filesystem::path GetLegacyActiveProfilePath()
    {
        const auto settingsDir = app::paths::GetSettingsDirectory();
        if (settingsDir.empty())
            return {};
        return settingsDir / "active_profile.json";
    }

    enum class ReadStatus { Valid, Missing, InvalidPath, AccessDenied, IoError, TooLarge, Corrupt, UnsupportedVersion };

    struct ReadResult
    {
        nlohmann::ordered_json root = nlohmann::ordered_json::object();
        ReadStatus status = ReadStatus::Missing;
        explicit operator bool() const noexcept
        {
            return status == ReadStatus::Valid || status == ReadStatus::Missing;
        }
    };

    inline ReadResult ReadRoot()
    {
        std::lock_guard<std::recursive_mutex> lock(s_stateMutex);
        ReadResult result;
        result.status = ReadStatus::InvalidPath;
        try {
            const auto path = GetPath();
            if (!path.empty()) {
                std::string text;
                std::error_code ec;
                if (!app::platform::ReadFileBounded(path, 1024u * 1024u, text, ec)) {
                    result.status = ec == std::errc::no_such_file_or_directory ? ReadStatus::Missing :
                        ec == std::errc::permission_denied ? ReadStatus::AccessDenied :
                        ec == std::errc::file_too_large ? ReadStatus::TooLarge : ReadStatus::IoError;
                } else {
                    bool tooDeep = false;
                    auto root = nlohmann::ordered_json::parse(text, [&](int depth, auto, auto&) {
                        tooDeep = tooDeep || depth > 64;
                        return !tooDeep;
                    }, false);
                    result.status = ReadStatus::Corrupt;
                    if (!tooDeep && root.is_object()) {
                        const auto version = root.find("schemaVersion");
                        if (version != root.end() && (!version->is_number_integer() || *version < 0 || *version > 1))
                            result.status = ReadStatus::UnsupportedVersion;
                        else {
                            result.root = std::move(root);
                            result.status = ReadStatus::Valid;
                        }
                    }
                }
            }
        } catch (...) {
            result.status = ReadStatus::IoError;
        }
        static ReadStatus previous = ReadStatus::Valid;
        if (!result && previous != result.status) {
            const char* reason = "I/O error";
            switch (result.status) {
            case ReadStatus::InvalidPath: reason = "invalid data path"; break;
            case ReadStatus::AccessDenied: reason = "access denied"; break;
            case ReadStatus::TooLarge: reason = "size limit exceeded"; break;
            case ReadStatus::Corrupt: reason = "invalid document"; break;
            case ReadStatus::UnsupportedVersion: reason = "unsupported version"; break;
            default: break;
            }
            app::diagnostics::WriteFallbackError("User state was not read; existing file will not be overwritten", reason);
        }
        previous = result.status;
        return result;
    }

    inline bool WriteRoot(const nlohmann::ordered_json& root)
    {
        std::lock_guard<std::recursive_mutex> lock(s_stateMutex);
        const auto path = GetPath();
        if (path.empty() || !root.is_object())
            return false;

        app::platform::FileTransactionLock transaction(path);
        if (!transaction)
            return false;

        if (root.empty()) {
            std::error_code ec;
            return app::platform::DeleteFileIfExists(path, ec);
        }

        std::error_code ec;
        return app::platform::WriteFileAtomically(path, root.dump(4) + '\n', ec);
    }

    inline void RemoveLegacyActiveProfileFile()
    {
        std::lock_guard<std::recursive_mutex> lock(s_stateMutex);
        const auto path = GetLegacyActiveProfilePath();
        if (path.empty())
            return;

        std::error_code ec;
        std::filesystem::remove(path, ec);
    }

    inline bool IsDefaultRadarCalibration(const RadarCalibrationRecord& record)
    {
        constexpr float kEpsilon = 0.0001f;
        return std::fabs(record.rotationDeg) <= kEpsilon &&
               std::fabs(record.scale - 1.0f) <= kEpsilon &&
               std::fabs(record.baseOffsetX) <= kEpsilon &&
               std::fabs(record.baseOffsetY) <= kEpsilon &&
               std::fabs(record.offsetX) <= kEpsilon &&
               std::fabs(record.offsetY) <= kEpsilon &&
               !record.hasOverview &&
               std::fabs(record.overviewPosX) <= kEpsilon &&
               std::fabs(record.overviewPosY) <= kEpsilon &&
               std::fabs(record.overviewScale) <= kEpsilon;
    }

    inline void PruneRoot(nlohmann::ordered_json& root)
    {
        auto activeIt = root.find("active_profile");
        if (activeIt != root.end()) {
            if (!activeIt->is_string() || activeIt->get<std::string>().empty() ||
                activeIt->get<std::string>() == kDefaultActiveProfile) {
                root.erase(activeIt);
            }
        }

        auto radarIt = root.find("radar_maps");
        if (radarIt != root.end()) {
            if (!radarIt->is_object() || radarIt->empty())
                root.erase(radarIt);
        }
    }

    inline bool UpdatePreference(const char* key, std::string_view value, std::string_view defaultValue)
    {
        std::lock_guard<std::recursive_mutex> lock(s_stateMutex);
        app::platform::FileTransactionLock transaction(GetPath());
        if (!transaction)
            return false;
        auto document = ReadRoot();
        if (!document)
            return false;
        auto& root = document.root;
        const auto current = root.find(key);
        if (value.empty() || value == defaultValue) {
            if (current == root.end()) return true;
            root.erase(current);
        } else {
            if (current != root.end() && current->is_string() &&
                current->get_ref<const std::string&>() == value) return true;
            root[key] = std::string(value);
        }

        PruneRoot(root);
        return WriteRoot(root);
    }

    inline bool SaveActiveProfile(std::string_view profileName)
    {
        std::lock_guard<std::recursive_mutex> lock(s_stateMutex);
        if (!profileName.empty() && !app::profile_name::IsUsableProfileName(profileName))
            return false;
        if (!UpdatePreference("active_profile", profileName, kDefaultActiveProfile))
            return false;

        RemoveLegacyActiveProfileFile();
        return true;
    }

    inline bool LoadLanguageCode(std::string* outCode)
    {
        std::lock_guard<std::recursive_mutex> lock(s_stateMutex);
        if (!outCode)
            return false;

        const auto document = ReadRoot();
        if (!document)
            return false;
        const auto& root = document.root;
        const auto it = root.find("language");
        if (it == root.end() || !it->is_string())
            return false;

        *outCode = it->get<std::string>();
        return !outCode->empty();
    }

    inline bool SaveLanguageCode(std::string_view code)
    {
        return UpdatePreference("language", code, "en");
    }

    inline bool LoadActiveProfile(std::string* outProfile)
    {
        std::lock_guard<std::recursive_mutex> lock(s_stateMutex);
        if (!outProfile)
            return false;

        const auto document = ReadRoot();
        if (!document)
            return false;
        const auto& root = document.root;
        auto it = root.find("active_profile");
        if (it != root.end() && it->is_string()) {
            *outProfile = it->get<std::string>();
            return app::profile_name::IsUsableProfileName(*outProfile);
        }

        const auto legacyPath = GetLegacyActiveProfilePath();
        if (legacyPath.empty())
            return false;

        std::string contents;
        std::error_code readError;
        if (!app::platform::ReadFileBounded(legacyPath, 1024u * 1024u, contents, readError))
            return false;

        nlohmann::ordered_json legacyRoot = nlohmann::ordered_json::parse(contents, nullptr, false);
        if (legacyRoot.is_discarded() || !legacyRoot.is_object())
            return false;

        auto legacyIt = legacyRoot.find("active_profile");
        if (legacyIt == legacyRoot.end() || !legacyIt->is_string())
            return false;

        *outProfile = legacyIt->get<std::string>();
        if (!app::profile_name::IsUsableProfileName(*outProfile))
            return false;

        SaveActiveProfile(*outProfile);
        return true;
    }

    inline bool LoadRadarCalibration(const std::string& mapKey, RadarCalibrationRecord* outRecord)
    {
        std::lock_guard<std::recursive_mutex> lock(s_stateMutex);
        if (mapKey.empty() || !outRecord)
            return false;

        const auto document = ReadRoot();
        if (!document)
            return false;
        const auto& root = document.root;
        auto radarIt = root.find("radar_maps");
        if (radarIt == root.end() || !radarIt->is_object())
            return false;

        auto mapIt = radarIt->find(mapKey);
        if (mapIt == radarIt->end() || !mapIt->is_object())
            return false;

        const auto readFloat = [&](const char* key, float fallback) -> float {
            auto valueIt = mapIt->find(key);
            if (valueIt == mapIt->end() || !valueIt->is_number())
                return fallback;
            const float value = valueIt->get<float>();
            return std::isfinite(value) ? value : fallback;
        };

        outRecord->rotationDeg = std::clamp(readFloat("rotation_deg", 0.0f), -180.0f, 180.0f);
        outRecord->scale = std::clamp(readFloat("scale", 1.0f), 0.50f, 1.50f);
        outRecord->baseOffsetX = std::clamp(readFloat("base_offset_x", 0.0f), -0.25f, 0.25f);
        outRecord->baseOffsetY = std::clamp(readFloat("base_offset_y", 0.0f), -0.25f, 0.25f);
        outRecord->offsetX = std::clamp(readFloat("offset_x", 0.0f), -0.25f, 0.25f);
        outRecord->offsetY = std::clamp(readFloat("offset_y", 0.0f), -0.25f, 0.25f);
        outRecord->overviewPosX = readFloat("overview_pos_x", 0.0f);
        outRecord->overviewPosY = readFloat("overview_pos_y", 0.0f);
        outRecord->overviewScale = readFloat("overview_scale", 0.0f);
        outRecord->hasOverview = outRecord->overviewScale > 0.01f;
        return true;
    }

    inline bool SaveRadarCalibration(const std::string& mapKey, const RadarCalibrationRecord& record)
    {
        std::lock_guard<std::recursive_mutex> lock(s_stateMutex);
        if (mapKey.empty())
            return false;

        for (const float value : {record.rotationDeg, record.scale, record.baseOffsetX, record.baseOffsetY,
                record.offsetX, record.offsetY, record.overviewPosX, record.overviewPosY, record.overviewScale}) {
            if (!std::isfinite(value))
                return false;
        }

        app::platform::FileTransactionLock transaction(GetPath());
        if (!transaction)
            return false;
        auto document = ReadRoot();
        if (!document)
            return false;
        auto& root = document.root;
        nlohmann::ordered_json& radarMaps = root["radar_maps"];
        if (!radarMaps.is_object())
            radarMaps = nlohmann::ordered_json::object();

        RadarCalibrationRecord clamped = record;
        clamped.rotationDeg = std::clamp(record.rotationDeg, -180.0f, 180.0f);
        clamped.scale = std::clamp(record.scale, 0.50f, 1.50f);
        clamped.baseOffsetX = std::clamp(record.baseOffsetX, -0.25f, 0.25f);
        clamped.baseOffsetY = std::clamp(record.baseOffsetY, -0.25f, 0.25f);
        clamped.offsetX = std::clamp(record.offsetX, -0.25f, 0.25f);
        clamped.offsetY = std::clamp(record.offsetY, -0.25f, 0.25f);
        clamped.overviewScale = record.hasOverview ? record.overviewScale : 0.0f;
        clamped.hasOverview = record.hasOverview && std::fabs(clamped.overviewScale) > 0.0001f;

        if (IsDefaultRadarCalibration(clamped)) {
            radarMaps.erase(mapKey);
        }
        else {
            radarMaps[mapKey] = {
                { "rotation_deg", clamped.rotationDeg },
                { "scale", clamped.scale },
                { "base_offset_x", clamped.baseOffsetX },
                { "base_offset_y", clamped.baseOffsetY },
                { "offset_x", clamped.offsetX },
                { "offset_y", clamped.offsetY },
                { "overview_pos_x", clamped.overviewPosX },
                { "overview_pos_y", clamped.overviewPosY },
                { "overview_scale", clamped.hasOverview ? clamped.overviewScale : 0.0f },
            };
        }

        PruneRoot(root);

        return WriteRoot(root);
    }
}
