#pragma once

#include <imgui.h>

#include <array>

namespace ui::icons
{
    // Bootstrap Icons v1.13.1 subset. See the bundled MIT license.
    inline constexpr wchar_t kFontResourceName[] = L"BOOTSTRAP_ICONS_TTF";
    inline constexpr wchar_t kOutlineResourceName[] = L"LUCIDE_MENU_TTF";
    enum class Outline : ImWchar {
        ArrowsFullscreen = 0xE112,
        BoundingBoxCircles = 0xE061,
        Crosshair = 0xE0AC,
        Display = 0xE11D,
        Eye = 0xE0BA,
        Flag = 0xE0D1,
        Globe = 0xE0E8,
        HeartPulse = 0xE36E,
        People = 0xE1A4,
        PersonArmsUp = 0xE21E,
        Radar = 0xE497,
        Rulers = 0xE14B,
        Shield = 0xE158,
        Sliders = 0xE29A,
        Stopwatch = 0xE1E0,
        EyeSlash = 0xE0BB,
        Tools = 0xE1B1,
        CashStack = 0xE052,
        ArrowRepeat = 0xE145,
        ShieldCheck = 0xE1FF,
        BoxSeam = 0xE129,
        HourglassSplit = 0xE296,
        Settings = 0xE154,
        Layers = 0xE529,
        Activity = 0xE038,
        Focus = 0xE257,
        Info = 0xE0F9,
    };
    inline constexpr ImWchar kOutlineRanges[] = {
        0xE038, 0xE038,
        0xE052, 0xE052,
        0xE061, 0xE061,
        0xE0AC, 0xE0AC,
        0xE0BA, 0xE0BA,
        0xE0BB, 0xE0BB,
        0xE0D1, 0xE0D1,
        0xE0E8, 0xE0E8,
        0xE0F9, 0xE0F9,
        0xE112, 0xE112,
        0xE11D, 0xE11D,
        0xE129, 0xE129,
        0xE145, 0xE145,
        0xE14B, 0xE14B,
        0xE154, 0xE154,
        0xE158, 0xE158,
        0xE1A4, 0xE1A4,
        0xE1B1, 0xE1B1,
        0xE1E0, 0xE1E0,
        0xE1FF, 0xE1FF,
        0xE21E, 0xE21E,
        0xE257, 0xE257,
        0xE296, 0xE296,
        0xE29A, 0xE29A,
        0xE36E, 0xE36E,
        0xE497, 0xE497,
        0xE529, 0xE529,
        0
    };

    ImFont* LoadFont(ImGuiIO& io, const wchar_t* resourceName, const ImWchar* ranges);
    int LoadBrand(ImGuiIO& io);
    bool DrawOutline(ImDrawList* list, Outline icon, ImVec2 center, float size, ImU32 tint, float radians = 0.0f) noexcept;


    enum class Icon : ImWchar
    {
        ArrowsFullscreen = 0xF14D,
        BoundingBoxCircles = 0xF1B5,
        Crosshair = 0xF794,
        Display = 0xF302,
        Eye = 0xF341,
        Flag = 0xF3CC,
        Globe = 0xF3EF,
        HeartPulse = 0xF76F,
        People = 0xF4D0,
        PersonArmsUp = 0xF8F6,
        Radar = 0xF8CF,
        Rulers = 0xF523,
        Shield = 0xF53F,
        Sliders = 0xF56B,
        Stopwatch = 0xF597,
        EyeSlash = 62272,
        Tools = 62939,
        CashStack = 62022,
        ArrowRepeat = 61744,
        ShieldCheck = 62767,
        BoxSeam = 61895,
        HourglassSplit = 62495
    };

    [[nodiscard]] constexpr ImWchar Codepoint(Icon icon) noexcept
    {
        return static_cast<ImWchar>(icon);
    }

    inline constexpr std::array<Icon, 22> kAllIcons = {
        Icon::EyeSlash, Icon::Tools, Icon::CashStack, Icon::ArrowRepeat,
        Icon::ShieldCheck, Icon::BoxSeam, Icon::HourglassSplit,
        Icon::ArrowsFullscreen,
        Icon::BoundingBoxCircles,
        Icon::Crosshair,
        Icon::Display,
        Icon::Eye,
        Icon::Flag,
        Icon::Globe,
        Icon::HeartPulse,
        Icon::People,
        Icon::PersonArmsUp,
        Icon::Radar,
        Icon::Rulers,
        Icon::Shield,
        Icon::Sliders,
        Icon::Stopwatch
    };

    inline constexpr ImWchar kGlyphRanges[] = {
        Codepoint(Icon::ArrowRepeat), Codepoint(Icon::ArrowRepeat),
        Codepoint(Icon::ArrowsFullscreen), Codepoint(Icon::ArrowsFullscreen),
        Codepoint(Icon::BoundingBoxCircles), Codepoint(Icon::BoundingBoxCircles),
        Codepoint(Icon::BoxSeam), Codepoint(Icon::BoxSeam),
        Codepoint(Icon::CashStack), Codepoint(Icon::CashStack),
        Codepoint(Icon::Display), Codepoint(Icon::Display),
        Codepoint(Icon::EyeSlash), Codepoint(Icon::EyeSlash),
        Codepoint(Icon::Eye), Codepoint(Icon::Eye),
        Codepoint(Icon::Flag), Codepoint(Icon::Flag),
        Codepoint(Icon::Globe), Codepoint(Icon::Globe),
        Codepoint(Icon::HourglassSplit), Codepoint(Icon::HourglassSplit),
        Codepoint(Icon::People), Codepoint(Icon::People),
        Codepoint(Icon::Rulers), Codepoint(Icon::Rulers),
        Codepoint(Icon::ShieldCheck), Codepoint(Icon::ShieldCheck),
        Codepoint(Icon::Shield), Codepoint(Icon::Shield),
        Codepoint(Icon::Sliders), Codepoint(Icon::Sliders),
        Codepoint(Icon::Stopwatch), Codepoint(Icon::Stopwatch),
        Codepoint(Icon::Tools), Codepoint(Icon::Tools),
        Codepoint(Icon::HeartPulse), Codepoint(Icon::HeartPulse),
        Codepoint(Icon::Crosshair), Codepoint(Icon::Crosshair),
        Codepoint(Icon::Radar), Codepoint(Icon::Radar),
        Codepoint(Icon::PersonArmsUp), Codepoint(Icon::PersonArmsUp),
        0
    };

    [[nodiscard]] bool DrawCentered(
        ImDrawList* drawList,
        ImFont* font,
        Icon icon,
        const ImVec2& boxMin,
        float boxSize,
        float glyphSize,
        ImU32 color) noexcept;
}
