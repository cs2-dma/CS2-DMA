#pragma once

#include "app/Platform/win_handle.h"
#include <imgui.h>

#include <cstdio>
#include <filesystem>
#include <limits>
#include <map>
#include <memory>

namespace app::platform
{
    class FontFiles
    {
        struct Unmap {
            void operator()(void* address) const noexcept { UnmapViewOfFile(address); }
        };
        struct Source {
            std::unique_ptr<void, Unmap> bytes;
            int size = 0;
        };

        ImFontAtlas& atlas_;
        std::map<std::filesystem::path, Source> sources_;

        static Source Map(const std::filesystem::path& path)
        {
            UniqueWinHandle file(CreateFileW(path.c_str(), GENERIC_READ,
                FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
            LARGE_INTEGER size{};
            if (!file || !GetFileSizeEx(file.Get(), &size) || size.QuadPart <= 100 ||
                size.QuadPart > (std::numeric_limits<int>::max)())
                return {};
            UniqueWinHandle section(CreateFileMappingW(file.Get(), nullptr, PAGE_READONLY, 0, 0, nullptr));
            Source source;
            source.size = static_cast<int>(size.QuadPart);
            if (section)
                source.bytes.reset(MapViewOfFile(section.Get(), FILE_MAP_READ, 0, 0, 0));
            return source;
        }

    public:
        explicit FontFiles(ImFontAtlas& atlas) : atlas_(atlas) {}

        ImFont* AddFontFromFileTTF(const char* path, float size, const ImFontConfig* base, const ImWchar* ranges)
        {
            if (!path || !*path)
                return nullptr;
            const auto [it, inserted] = sources_.try_emplace(std::filesystem::path(path));
            auto& source = it->second;
            if (inserted)
                source = Map(it->first);
            if (!source.size)
                return nullptr;
            if (!source.bytes)
                return atlas_.AddFontFromFileTTF(path, size, base, ranges);
            ImFontConfig config = base ? *base : ImFontConfig{};
            config.FontDataOwnedByAtlas = false;
            if (!config.Name[0])
                std::snprintf(config.Name, sizeof(config.Name), "%s", it->first.filename().string().c_str());
            return atlas_.AddFontFromMemoryTTF(source.bytes.get(), source.size, size, &config, ranges);
        }

        ImFont* AddFontDefault(const ImFontConfig* config) { return atlas_.AddFontDefault(config); }
    };
}
