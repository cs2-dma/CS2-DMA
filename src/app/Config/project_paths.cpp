#include "app/Config/project_paths.h"

#include <Windows.h>

#include <array>
#include <string>
#include <system_error>

namespace
{
    bool EnsureDirectoryImpl(const std::filesystem::path& directory)
    {
        if (directory.empty())
            return false;

        std::error_code ec;
        std::filesystem::create_directories(directory, ec);
        return !ec && std::filesystem::is_directory(directory, ec) && !ec;
    }

    bool LooksLikeProjectRoot(const std::filesystem::path& directory)
    {
        if (directory.empty())
            return false;

        std::error_code ec;
        const bool hasProjectFile = std::filesystem::exists(directory / "KevqDMA.vcxproj", ec);
        ec.clear();
        const bool hasSourceLayout =
            std::filesystem::exists(directory / "src", ec) &&
            std::filesystem::exists(directory / "include", ec) &&
            std::filesystem::exists(directory / "src" / "assets", ec);
        return hasProjectFile || hasSourceLayout;
    }

    std::filesystem::path FindProjectRootFrom(std::filesystem::path current)
    {
        for (int depth = 0; depth < 8 && !current.empty(); ++depth)
        {
            if (LooksLikeProjectRoot(current))
                return current;
            current = current.parent_path();
        }

        return {};
    }
}

std::filesystem::path app::paths::GetExecutableDirectory()
{
    static const std::filesystem::path kExecutableDirectory = []() -> std::filesystem::path {
        for (size_t capacity = 256; capacity <= 32768; capacity *= 2) {
            std::wstring exePath(capacity, L'\0');
            const DWORD len = GetModuleFileNameW(nullptr, exePath.data(), static_cast<DWORD>(capacity));
            if (len == 0)
                return {};
            if (len < capacity) {
                exePath.resize(len);
                const auto directory = std::filesystem::path(exePath).parent_path();
                return directory.is_absolute() ? directory : std::filesystem::path{};
            }
        }
        return {};
    }();

    return kExecutableDirectory;
}

std::filesystem::path app::paths::FindProjectRoot()
{
    static const std::filesystem::path kProjectRoot = []() -> std::filesystem::path {
        auto fromExe = FindProjectRootFrom(GetExecutableDirectory());
        if (!fromExe.empty())
            return fromExe;

        std::error_code ec;
        const auto cwd = std::filesystem::current_path(ec);
        if (!ec)
            return FindProjectRootFrom(cwd);

        return {};
    }();

    return kProjectRoot;
}

std::filesystem::path app::paths::GetRuntimeDataDirectory()
{
    static const std::filesystem::path kDataDirectory = []() -> std::filesystem::path {
        const auto exeDir = GetExecutableDirectory();
        if (exeDir.empty())
            return {};

        const auto dataDir = exeDir / "data";
        return EnsureDirectoryImpl(dataDir) ? dataDir : std::filesystem::path{};
    }();

    return kDataDirectory;
}

std::filesystem::path app::paths::GetWebMenuAccessPath()
{
    std::array<wchar_t, 32768> buffer{};
    const auto size = GetEnvironmentVariableW(L"LOCALAPPDATA", buffer.data(), static_cast<DWORD>(buffer.size()));
    if (!size || size >= buffer.size()) return {};
    const auto dir = std::filesystem::path(buffer.data()) / "KevqDMA";
    if (!dir.is_absolute() || !EnsureDirectoryImpl(dir)) return {};
    return dir / "webmenu-access.json";
}

std::filesystem::path app::paths::GetConfigDirectory()
{
    static const std::filesystem::path kConfigDirectory = []() -> std::filesystem::path {
        const auto dataDirectory = GetRuntimeDataDirectory();
        if (dataDirectory.empty())
            return {};
        const auto directory = dataDirectory / "config";
        return EnsureDirectoryImpl(directory) ? directory : std::filesystem::path{};
    }();

    return kConfigDirectory;
}

std::filesystem::path app::paths::GetOffsetsDirectory()
{
    static const std::filesystem::path kOffsetsDirectory = []() -> std::filesystem::path {
        const auto dataDirectory = GetRuntimeDataDirectory();
        if (dataDirectory.empty())
            return {};
        const auto directory = dataDirectory / "offsets";
        return EnsureDirectoryImpl(directory) ? directory : std::filesystem::path{};
    }();

    return kOffsetsDirectory;
}

std::filesystem::path app::paths::GetSettingsDirectory()
{
    static const std::filesystem::path kSettingsDirectory = []() -> std::filesystem::path {
        const auto dataDirectory = GetRuntimeDataDirectory();
        if (dataDirectory.empty())
            return {};
        const auto directory = dataDirectory / "settings";
        return EnsureDirectoryImpl(directory) ? directory : std::filesystem::path{};
    }();

    return kSettingsDirectory;
}

std::filesystem::path app::paths::GetLegacyProfilesDirectory()
{
    const auto exeDir = GetExecutableDirectory();
    if (exeDir.empty())
        return {};

    return exeDir / "profiles";
}

std::filesystem::path app::paths::ResolveWebRadarAssetDirectory()
{
    static const std::filesystem::path kWebRadarAssetDirectory = []() -> std::filesystem::path {
        const auto exeDir = GetExecutableDirectory();
        const auto projectRoot = FindProjectRoot();

        const std::array<std::filesystem::path, 4> candidates = {
            exeDir.empty() ? std::filesystem::path{} : exeDir / "assets" / "webradar",
            exeDir.empty() ? std::filesystem::path{} : exeDir / ".." / "assets" / "webradar",
            exeDir.empty() ? std::filesystem::path{} : exeDir / ".." / ".." / "assets" / "webradar",
            projectRoot.empty() ? std::filesystem::path{} : projectRoot / "src" / "Features" / "WebRadar" / "Assets",
        };

        for (const auto& rawCandidate : candidates)
        {
            if (rawCandidate.empty())
                continue;

            std::error_code ec;
            const auto candidate = std::filesystem::weakly_canonical(rawCandidate, ec);
            const auto& path = ec ? rawCandidate : candidate;
            if (std::filesystem::exists(path, ec) && std::filesystem::is_directory(path, ec))
                return path;
        }

        return {};
    }();

    return kWebRadarAssetDirectory;
}

std::filesystem::path app::paths::ResolveWebRadarAssetPath(const std::filesystem::path& relativePath)
{
    const auto directory = ResolveWebRadarAssetDirectory();
    if (directory.empty())
        return {};

    return directory / relativePath;
}

