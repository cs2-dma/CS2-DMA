#include "app/UI/MenuShell/ui_icons.h"
#include "app/UI/MenuShell/ui_style.h"
#include "app/Core/globals.h"

#include <cmath>
#include <limits>
#include <Windows.h>

ImFont* ui::icons::LoadFont(ImGuiIO& io, const wchar_t* resourceName, const ImWchar* ranges)
{
    const HMODULE module = GetModuleHandleW(nullptr);
    const auto resource = FindResourceW(module, resourceName, RT_RCDATA);
    const auto length = resource ? SizeofResource(module, resource) : 0;
    if (!length || length > static_cast<DWORD>((std::numeric_limits<int>::max)()))
        return nullptr;
    const auto loaded = LoadResource(module, resource);
    void* data = loaded ? LockResource(loaded) : nullptr;
    if (!data)
        return nullptr;
    ImFontConfig config{};
    config.FontDataOwnedByAtlas = false;
    config.OversampleH = 2;
    config.OversampleV = 2;
    config.PixelSnapH = true;
    return io.Fonts->AddFontFromMemoryTTF(data, static_cast<int>(length), 20.0f, &config, ranges);
}

int ui::icons::LoadBrand(ImGuiIO& io)
{
    constexpr int side = 48;
    auto icon = static_cast<HICON>(LoadImageW(GetModuleHandleW(nullptr), L"IDI_APPICON",
        IMAGE_ICON, side, side, LR_DEFAULTCOLOR));
    if (!icon) return -1;
    ICONINFO info{};
    const bool ok = GetIconInfo(icon, &info) != 0;
    DestroyIcon(icon);
    if (!ok) return -1;
    BITMAPINFO bitmap{};
    bitmap.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bitmap.bmiHeader.biWidth = side;
    bitmap.bmiHeader.biHeight = -side;
    bitmap.bmiHeader.biPlanes = 1;
    bitmap.bmiHeader.biBitCount = 32;
    bitmap.bmiHeader.biCompression = BI_RGB;
    std::array<RGBQUAD, side * side> pixels{};
    HDC dc = CreateCompatibleDC(nullptr);
    const bool read = dc && info.hbmColor && GetDIBits(dc, info.hbmColor, 0, side,
        pixels.data(), &bitmap, DIB_RGB_COLORS) == side;
    if (dc) DeleteDC(dc);
    if (info.hbmMask) DeleteObject(info.hbmMask);
    if (info.hbmColor) DeleteObject(info.hbmColor);
    if (!read) return -1;
    ImFontAtlasRect box{};
    auto* atlas = io.Fonts;
    const int id = atlas->AddCustomRect(side, side, &box);
    if (id < 0) return -1;
    if (atlas->TexData->BytesPerPixel != 4) {
        atlas->RemoveCustomRect(id);
        return -1;
    }
    atlas->TexPixelsUseColors = true;
    for (int y = 0; y < side; ++y) {
        auto* row = static_cast<ImU32*>(atlas->TexData->GetPixelsAt(box.x, box.y + y));
        for (int x = 0; x < side; ++x) {
            const auto& px = pixels[y * side + x];
            row[x] = IM_COL32(px.rgbRed, px.rgbGreen, px.rgbBlue, px.rgbReserved);
        }
    }
    return id;
}

static bool DrawGlyph(
    ImDrawList* drawList,
    ImFont* font,
    ImWchar code,
    const ImVec2& boxMin,
    float boxSize,
    float glyphSize,
    ImU32 color) noexcept
{
    if (!drawList || !font || boxSize <= 0.0f || glyphSize <= 0.0f)
        return false;

    ImFontBaked* baked = font->GetFontBaked(glyphSize);
    ImFontGlyph* glyph = baked ? baked->FindGlyphNoFallback(code) : nullptr;
    if (!glyph || !glyph->Visible || baked->Size <= 0.0f)
        return false;

    const float scale = glyphSize / baked->Size;
    const float glyphWidth = (glyph->X1 - glyph->X0) * scale;
    const float glyphHeight = (glyph->Y1 - glyph->Y0) * scale;
    const ImVec2 origin(
        std::round(boxMin.x + (boxSize - glyphWidth) * 0.5f - glyph->X0 * scale),
        std::round(boxMin.y + (boxSize - glyphHeight) * 0.5f - glyph->Y0 * scale));

    font->RenderChar(drawList, glyphSize, origin, color, code);
    return true;
}

bool ui::icons::DrawOutline(ImDrawList* list, Outline icon, ImVec2 center, float size, ImU32 tint, float radians) noexcept
{
    const int first = list ? list->VtxBuffer.Size : 0;
    if (!DrawGlyph(list, g::fontState.fontMenuOutline, static_cast<ImWchar>(icon),
            {center.x - size * 0.5f, center.y - size * 0.5f}, size, size, tint))
        return false;
    if (std::abs(radians) > 0.001f) {
        const float c = std::cos(radians), s = std::sin(radians);
        for (int i = first; i < list->VtxBuffer.Size; ++i) {
            auto& v = list->VtxBuffer[i].pos;
            const float x = v.x - center.x, y = v.y - center.y;
            v = {center.x + x * c - y * s, center.y + x * s + y * c};
        }
    }
    return true;
}

bool ui::icons::DrawCentered(ImDrawList* list, ImFont* font, Icon icon, const ImVec2& boxMin,
    float boxSize, float glyphSize, ImU32 color) noexcept
{
    if (theme::InMenu() && g::fontState.fontMenuOutline) {
        Outline outline{};
        switch (icon) {
        case Icon::ArrowsFullscreen: outline = Outline::ArrowsFullscreen; break;
        case Icon::BoundingBoxCircles: outline = Outline::BoundingBoxCircles; break;
        case Icon::Crosshair: outline = Outline::Crosshair; break;
        case Icon::Display: outline = Outline::Display; break;
        case Icon::Eye: outline = Outline::Eye; break;
        case Icon::Flag: outline = Outline::Flag; break;
        case Icon::Globe: outline = Outline::Globe; break;
        case Icon::HeartPulse: outline = Outline::HeartPulse; break;
        case Icon::People: outline = Outline::People; break;
        case Icon::PersonArmsUp: outline = Outline::PersonArmsUp; break;
        case Icon::Radar: outline = Outline::Radar; break;
        case Icon::Rulers: outline = Outline::Rulers; break;
        case Icon::Shield: outline = Outline::Shield; break;
        case Icon::Sliders: outline = Outline::Settings; break;
        case Icon::Stopwatch: outline = Outline::Stopwatch; break;
        case Icon::EyeSlash: outline = Outline::EyeSlash; break;
        case Icon::Tools: outline = Outline::Tools; break;
        case Icon::CashStack: outline = Outline::CashStack; break;
        case Icon::ArrowRepeat: outline = Outline::ArrowRepeat; break;
        case Icon::ShieldCheck: outline = Outline::ShieldCheck; break;
        case Icon::BoxSeam: outline = Outline::BoxSeam; break;
        case Icon::HourglassSplit: outline = Outline::HourglassSplit; break;
        }
        if (DrawGlyph(list, g::fontState.fontMenuOutline, static_cast<ImWchar>(outline),
                boxMin, boxSize, glyphSize, color))
            return true;
    }
    return DrawGlyph(list, font, Codepoint(icon), boxMin, boxSize, glyphSize, color);
}
