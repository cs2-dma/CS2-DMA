#pragma once

#include "app/Localization/localization.h"
#include "app/UI/MenuShell/ui_style.h"
#include "app/UI/MenuShell/ui_icons.h"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace ui::widgets {

class PanelStyle final {
public:
    PanelStyle()
    {
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14, 12));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 16.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 8.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8, 8));
        ImGui::PushStyleColor(ImGuiCol_WindowBg, IM_COL32(12,12,14,255));
        ImGui::PushStyleColor(ImGuiCol_TitleBg, IM_COL32(15,15,17,255));
        ImGui::PushStyleColor(ImGuiCol_TitleBgActive, IM_COL32(21,21,24,255));
        ImGui::PushStyleColor(ImGuiCol_TitleBgCollapsed, IM_COL32(15,15,17,255));
        ImGui::PushStyleColor(ImGuiCol_Border, IM_COL32(255,255,255,26));
    }
    ~PanelStyle()
    {
        ImGui::PopStyleColor(5);
        ImGui::PopStyleVar(5);
    }
    PanelStyle(const PanelStyle&) = delete;
    PanelStyle& operator=(const PanelStyle&) = delete;
};

inline bool BeginPanel(const char* name, bool* open, ImGuiWindowFlags flags = 0)
{
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(14,10));
    const bool visible = ImGui::Begin(name, open, flags);
    ImGui::PopStyleVar();
    return visible;
}

inline ImVec2 Pixel(float x, float y)
{
    return ImVec2(std::floor(x) + 0.5f, std::floor(y) + 0.5f);
}

inline float AnimateFloat(ImGuiID id, float target, float response = 18.0f)
{
    target = std::clamp(target, 0.0f, 1.0f);
    ImGuiStorage* storage = ImGui::GetStateStorage();
    if (!storage)
        return target;

    float& current = *storage->GetFloatRef(id, target);
    if (!theme::Motion() || !std::isfinite(current))
        current = target;
    if (current == target)
        return target;

    const float deltaTime = std::clamp(ImGui::GetIO().DeltaTime, 0.0f, 0.05f);
    const float blend = 1.0f - std::exp(-std::max(1.0f, response) * deltaTime);
    current += (target - current) * blend;
    if (std::abs(target - current) < 0.001f)
        current = target;

    return current;
}

inline int LerpByte(int from, int to, float amount)
{
    const float value =
        static_cast<float>(from) +
        static_cast<float>(to - from) * std::clamp(amount, 0.0f, 1.0f);
    return std::clamp(static_cast<int>(std::round(value)), 0, 255);
}

inline ImU32 FeatureInk(float enabled, bool icon = false)
{
    const int tone = icon ? LerpByte(147,214,enabled) : LerpByte(173,239,enabled);
    return ImGui::GetColorU32(IM_COL32(tone,tone,tone+3,255));
}

inline void FeatureLabel(const char* label, ImVec2 origin, ImVec2 end, float enabled, bool hovered)
{
    const char* text = app::localization::Get(label);
    const ImVec4 clip(origin.x,origin.y,(std::max)(origin.x,end.x),end.y);
    ImGui::GetWindowDrawList()->AddText(nullptr,0,origin,FeatureInk(enabled),text,nullptr,0,&clip);
    if (hovered && ImGui::GetMousePos().x < end.x && ImGui::CalcTextSize(text).x > clip.z-clip.x)
        ImGui::SetTooltip("%s",text);
}

inline bool SettingsGear(ImFont* fallback, bool selected, bool parentHovered)
{
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton("##settings", {26,26});
    const bool pressed = ImGui::IsItemClicked(ImGuiMouseButton_Left);
    if (!ImGui::IsItemVisible()) return pressed;
    const bool hover = ImGui::IsItemHovered();
    const float focus = AnimateFloat(ImGui::GetID("##gear_focus"), hover || selected ? 1.f : 0.f, 23);
    const float amount = AnimateFloat(ImGui::GetID("##gear_lit"),
        hover || selected ? 1.f : parentHovered ? 0.6f : 0.f, 22);
    const int tone = LerpByte(142,246,amount);
    const auto ink = ImGui::GetColorU32(IM_COL32(tone,tone,tone+3,255));
    auto* draw = ImGui::GetWindowDrawList();
    if (focus > 0.001f) {
        const ImVec2 end(pos.x+26,pos.y+26);
        draw->AddRectFilled(pos,end,ImGui::GetColorU32(IM_COL32(255,255,255,int(focus*(selected?29:16)))),8);
        draw->AddRect(pos,end,ImGui::GetColorU32(IM_COL32(255,255,255,int(focus*(selected?44:25)))),8);
    }
    if (!icons::DrawOutline(draw,icons::Outline::Settings,{pos.x+13,pos.y+13},17,ink,
            theme::Motion() ? 0.45f*focus : 0.f))
        (void)icons::DrawCentered(draw,fallback,icons::Icon::Sliders,pos,26,16,ink);
    if (hover) ImGui::SetItemTooltip("%s", app::localization::Get("Feature settings"));
    return pressed;
}

inline void Chevron(ImDrawList* draw, float x, float y, float open, ImU32 color)
{
    const float turn = 1.9f-3.8f*open;
    draw->PathLineTo({x-4,y-turn});
    draw->PathLineTo({x,y+turn});
    draw->PathLineTo({x+4,y-turn});
    draw->PathStroke(color,1.35f);
}

inline bool Disclosure(const char* label, ImGuiTreeNodeFlags flags = 0)
{
    const ImGuiID anim = ImGui::GetID(label) ^ 0xD23966F3u;
    const ImU32 ink = ImGui::GetColorU32(ImGuiCol_Text);
    ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(0,0,0,0));
    const bool open = ImGui::CollapsingHeader(label,flags);
    ImGui::PopStyleColor();
    if (ImGui::IsItemVisible()) {
        auto* draw = ImGui::GetWindowDrawList();
        const auto min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
        const float center = (min.y+max.y)*0.5f;
        const float amount = AnimateFloat(anim,open ? 1.f : 0.f,24);
        const float right = max.x-16;
        const ImVec4 clip(min.x,min.y,(std::max)(min.x,right-10),max.y);
        draw->AddText(nullptr,0.f,{min.x+12,center-ImGui::GetFontSize()*0.5f},ink,
            label,std::strstr(label,"##"),0.f,&clip);
        if (max.x-min.x > 28)
            Chevron(draw,right,center,amount,ImGui::GetColorU32(ImGuiCol_TextDisabled));
    }
    return open;
}

inline bool BeginMenuList(const char* id, const char* value)
{
    auto* draw = ImGui::GetWindowDrawList();
    const auto pos = ImGui::GetCursorScreenPos();
    const float width = ImGui::CalcItemWidth();
    const float height = ImGui::GetFrameHeight();
    const float x = pos.x+width-15;
    const float y = pos.y+height*0.5f;
    const auto ink = ImGui::GetColorU32(ImGuiCol_Text);
    const auto muted = ImGui::GetColorU32(ImGuiCol_TextDisabled);
    const auto fontSize = ImGui::GetFontSize();
    auto* font = ImGui::GetFont();
    const ImVec4 clip(pos.x,pos.y,(std::max)(pos.x,x-10),pos.y+height);
    const bool visible = ImGui::IsRectVisible({width,height});
    const bool open = ImGui::BeginCombo(id,"",ImGuiComboFlags_NoArrowButton);
    if (!visible) return open;
    if (width > 34 && value)
        draw->AddText(font,fontSize,{pos.x+10,y-fontSize*0.5f},ink,value,nullptr,0.f,&clip);
    if (width > 22)
        Chevron(draw,x,y,open ? 1.f : 0.f,open ? ink : muted);
    return open;
}

inline constexpr ImVec2 kTabPadding{15,7};

inline bool BeginPanelTabs(const char* id, ImGuiTabBarFlags flags = 0)
{
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, kTabPadding);
    const bool visible = ImGui::BeginTabBar(id,flags);
    ImGui::PopStyleVar();
    return visible;
}

inline bool BeginPanelTab(const char* label, ImGuiTabItemFlags flags = 0)
{
    const auto id = ImGui::GetID(label);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,kTabPadding);
    for (auto role : {ImGuiCol_Tab, ImGuiCol_TabHovered, ImGuiCol_TabSelected,
                      ImGuiCol_TabDimmed, ImGuiCol_TabDimmedSelected})
        ImGui::PushStyleColor(role,IM_COL32(0,0,0,0));
    const bool selected = ImGui::BeginTabItem(label,nullptr,flags);
    ImGui::PopStyleColor(5);
    ImGui::PopStyleVar();
    if (ImGui::IsItemVisible()) {
        const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
        if (b.x-a.x > 1.f && b.y-a.y > 1.f) {
            const float focus = AnimateFloat(id ^ 0xE4A23917u,
                selected ? 1.f : ImGui::IsItemHovered() ? 0.48f : 0.f,26);
            auto* draw = ImGui::GetWindowDrawList();
            draw->AddRectFilled(a,b,ImGui::GetColorU32(IM_COL32(255,255,255,LerpByte(7,29,focus))),9);
            draw->AddRect(a,b,ImGui::GetColorU32(IM_COL32(255,255,255,LerpByte(13,45,focus))),9);
        }
    }
    return selected;
}

inline void SectionTitle(const char* label)
{
    ImGui::TextColored({0.87f, 0.87f, 0.88f, 1}, "%s", app::localization::Get(label));
    ImGui::Dummy({0, 1});
}

inline bool ToggleSwitch(const char* id, bool* value)
{
    if (!value)
        return false;

    ImGui::PushID(id);
    const ImVec2 size(40.0f, 22.0f);
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton("##toggle", size);
    const bool clicked = ImGui::IsItemClicked(ImGuiMouseButton_Left);
    if (clicked)
        *value = !*value;

    const bool hovered = ImGui::IsItemHovered();
    const float valueAmount = AnimateFloat(
        ImGui::GetID("##value_animation"),
        *value ? 1.0f : 0.0f,
        18.0f);
    const float hoverAmount = AnimateFloat(
        ImGui::GetID("##hover_animation"),
        hovered ? 1.0f : 0.0f,
        22.0f);

    ImDrawList* drawList = ImGui::GetWindowDrawList();
    const float press = AnimateFloat(ImGui::GetID("##press"), ImGui::IsItemActive() ? 1.0f : 0.0f, 32);
    const ImVec2 end(pos.x + size.x, pos.y + size.y);
    const float v = valueAmount;
    const float lift = hoverAmount * 0.04f;
    const float fill = 0.105f + 0.8f*v + lift;
    const auto track = ImGui::GetColorU32(ImVec4(fill,fill,fill+0.008f,1));
    if (v > 0.01f) {
        for (float r : {8.0f, 5.0f, 3.0f})
            drawList->AddRectFilled({pos.x-r,pos.y-r},{end.x+r,end.y+r},
                ImGui::GetColorU32(IM_COL32(232,234,245,int((11-r)*v))), 11+r);
    }
    drawList->AddRectFilled(pos, end, track, 11);
    drawList->AddRect(pos, end, ImGui::GetColorU32(IM_COL32(255,255,255,int(24+v*70+hoverAmount*38))),11);
    const float extra = 2.6f * press + 1.8f * (1-std::abs(v*2-1));
    const float left = pos.x + 2.5f + v * (18-extra);
    const float right = left + 17 + extra;
    drawList->AddRectFilled({left,pos.y+3.5f}, {right,pos.y+20.5f},
        ImGui::GetColorU32(IM_COL32(0,0,0,48)), 8.5f);
    drawList->AddRectFilled({left,pos.y+2.5f}, {right,pos.y+19.5f},
        ImGui::GetColorU32(IM_COL32(LerpByte(245,24,v),LerpByte(245,24,v),LerpByte(245,26,v),255)), 8.5f);
    ImGui::PopID();
    return clicked;
}

inline void RowSurface(const ImVec2& min, const ImVec2& max, float active, float hover, float selected = 0)
{
    const float focus = (std::max)(hover, selected);
    if (focus < 0.001f) return;
    auto* list = ImGui::GetWindowDrawList();
    list->AddRectFilled(min, max, ImGui::GetColorU32(IM_COL32(255,255,255,int((9+active*3)*focus))), 8);
}

inline void DrawRowFrame(const ImVec2& min, const ImVec2& max, bool active, bool hovered)
{
    RowSurface(min, max, active ? 1.0f : 0.0f, AnimateFloat(ImGui::GetID("##row_over"), hovered ? 1.0f : 0.0f, 26));
}

struct ControlRowLayout {
    float width = 0.0f;
    float height = 0.0f;
    ImVec2 min = {};
    ImVec2 max = {};
};

inline ControlRowLayout BeginControlRow(
    const char* id,
    const char* label,
    float width,
    float height,
    bool active,
    int labelAlpha,
    float controlSpace = 0.0f)
{
    ImGui::PushID(id);
    ControlRowLayout row;
    row.width = width;
    row.height = height;
    row.min = Pixel(ImGui::GetCursorScreenPos().x, ImGui::GetCursorScreenPos().y);
    row.max = Pixel(row.min.x + row.width, row.min.y + row.height);
    if (ImGui::IsRectVisible(row.min, row.max)) {
        DrawRowFrame(row.min, row.max, active, ImGui::IsMouseHoveringRect(row.min, row.max) &&
            ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem));
        const ImVec4 clip(row.min.x, row.min.y, row.max.x - controlSpace, row.max.y);
        ImGui::GetWindowDrawList()->AddText(nullptr, 0.0f,
            ImVec2(row.min.x + 4.0f, row.min.y + (row.height - ImGui::GetFontSize()) * 0.5f),
            ImGui::GetColorU32(IM_COL32(244, 245, 245, labelAlpha)), app::localization::Get(label),
            nullptr, 0.0f, controlSpace > 0.0f ? &clip : nullptr);
    }
    return row;
}

inline void EndControlRow(const ControlRowLayout& row)
{
    ImGui::SetCursorScreenPos(row.min);
    ImGui::Dummy(ImVec2(row.width, row.height));
    ImGui::PopID();
}

inline bool FeatureControls(const ControlRowLayout& row, const char* label, bool* enabled,
    icons::Icon icon, ImFont* font, bool selected, bool showSettings)
{
    const bool hovered = ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect(row.min,row.max);
    const float lit = AnimateFloat(ImGui::GetID("##lit"),
        enabled && *enabled ? 1.f : hovered || selected ? 0.45f : 0.f,20);
    const float center = row.min.y + row.height*0.5f;
    const float toggleX = row.max.x - (showSettings ? 88.f : 50.f);
    (void)icons::DrawCentered(ImGui::GetWindowDrawList(),font,icon,
        {row.min.x+14,center-10},20,18,FeatureInk(lit,true));
    FeatureLabel(label,{row.min.x+48,center-ImGui::GetFontSize()*0.5f},
        {toggleX-8,row.max.y},lit,hovered);
    ImGui::SetCursorScreenPos({toggleX,center-11});
    ToggleSwitch("toggle",enabled);
    if (!showSettings) return false;
    ImGui::SetCursorScreenPos({row.max.x-38,center-13});
    return SettingsGear(font,selected,hovered);
}

inline bool ToggleRow(const char* id, const char* label, bool* value)
{
    const float rowWidth = std::max(66.0f, ImGui::GetContentRegionAvail().x - 2.0f);
    const bool active = value && *value;
    const ControlRowLayout row =
        BeginControlRow(id, label, rowWidth, 42.0f, active, active ? 255 : 210, 60.0f);
    ImGui::SetCursorScreenPos(ImVec2(row.max.x - 42.0f, row.min.y + (row.height - 22.0f) * 0.5f));
    const bool changed = ToggleSwitch("toggle", value);
    EndControlRow(row);
    return changed;
}

template <typename LeftFn, typename RightFn>
inline void TwoColumnRows(const char* id, LeftFn&& leftFn, RightFn&& rightFn)
{
    if (ImGui::GetContentRegionAvail().x < 420.0f) {
        ImGui::PushID(id);
        leftFn();
        rightFn();
        ImGui::PopID();
        return;
    }
    if (ImGui::BeginTable(id, 2, ImGuiTableFlags_SizingStretchSame | ImGuiTableFlags_NoPadOuterX)) {
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        leftFn();
        ImGui::TableSetColumnIndex(1);
        rightFn();
        ImGui::EndTable();
    }
}

inline ControlRowLayout BeginSliderRow(const char* id, const char* label)
{
    const float rowWidth = std::max(100.0f, ImGui::GetContentRegionAvail().x - 2.0f);
    const float sliderWidth = std::min(rowWidth * 0.55f, std::clamp(rowWidth - 170.0f, 120.0f, 190.0f));
    const ControlRowLayout row = BeginControlRow(id, label, rowWidth, 42.0f, false, 225, sliderWidth + 20.0f);
    ImGui::SetCursorScreenPos(ImVec2(row.max.x - sliderWidth - 12.0f, row.min.y + 10.0f));
    ImGui::SetNextItemWidth(sliderWidth);
    return row;
}

inline void SliderTrack(double value, double minimum, double maximum)
{
    if (!ImGui::IsItemVisible() || maximum <= minimum || !std::isfinite(value))
        return;
    const auto a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
    if (b.x - a.x < 20.0f)
        return;
    const float amount = static_cast<float>(std::clamp((value - minimum) / (maximum - minimum), 0.0, 1.0));
    auto* draw = ImGui::GetWindowDrawList();
    const float x = std::lerp(a.x + 6, b.x - 6, amount);
    draw->AddRectFilled({a.x + 6,b.y-3}, {b.x-6,b.y-1}, ImGui::GetColorU32(IM_COL32(55,55,58,240)), 1);
    if (amount > 0.0f)
        draw->AddRectFilled({a.x+6,b.y-3}, {x,b.y-1}, ImGui::GetColorU32(IM_COL32(218,218,222,255)), 1);
}

inline bool SliderFloatRow(const char* id, const char* label, float* value, float minValue, float maxValue, const char* format)
{
    const ControlRowLayout row = BeginSliderRow(id, label);
    const bool changed = ImGui::SliderFloat(
        "##slider",
        value,
        minValue,
        maxValue,
        app::localization::Get(format));
    SliderTrack(*value, minValue, maxValue);
    EndControlRow(row);
    return changed;
}

inline bool SliderIntRow(const char* id, const char* label, int* value, int minValue, int maxValue, const char* format)
{
    const ControlRowLayout row = BeginSliderRow(id, label);
    const bool changed = ImGui::SliderInt(
        "##slider",
        value,
        minValue,
        maxValue,
        app::localization::Get(format));
    SliderTrack(*value, minValue, maxValue);
    EndControlRow(row);
    return changed;
}

inline bool CompactInputIntRowAt(const char* id, const char* label, int* value, float rowWidth, float inputX)
{
    rowWidth = std::max(100.0f, std::min(rowWidth, ImGui::GetContentRegionAvail().x));
    const float inputWidth = std::min(114.0f, rowWidth * 0.48f);
    inputX = std::clamp(inputX, 20.0f, rowWidth - inputWidth - 12.0f);
    const ControlRowLayout row = BeginControlRow(id, label, rowWidth, 42.0f, false, 225, rowWidth - inputX + 6.0f);
    ImGui::SetCursorScreenPos(ImVec2(row.min.x + inputX, row.min.y + 9.0f));
    ImGui::SetNextItemWidth(inputWidth);
    const bool changed = ImGui::InputInt("##input", value, 0, 0);
    EndControlRow(row);
    return changed;
}

inline void ColorRow(const char* id, const char* label, float* color, ImGuiColorEditFlags flags)
{
    const float rowWidth = std::max(66.0f, ImGui::GetContentRegionAvail().x - 2.0f);
    const ControlRowLayout row = BeginControlRow(id, label, rowWidth, 42.0f, false, 225, 50.0f);
    ImGui::SetCursorScreenPos(ImVec2(row.max.x - 42.0f, row.min.y + 8.0f));
    ImGui::SetNextItemWidth(28.0f);
    ImGui::ColorEdit4("##color", color, flags);
    EndControlRow(row);
}

inline bool Button(const char* label, ImVec2 size)
{
    const bool clicked = ImGui::Button(label, size);
    if (ImGui::IsItemVisible()) {
        ImGui::PushID(label);
        const float hover = AnimateFloat(ImGui::GetID("##border"),
            ImGui::IsItemActive() ? 1.0f : ImGui::IsItemHovered() ? 0.65f : 0.0f, 28.0f);
        ImGui::PopID();
        if (hover > 0.001f)
            ImGui::GetWindowDrawList()->AddRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(),
                ImGui::GetColorU32(IM_COL32(208,208,212,int(188*hover))), ImGui::GetStyle().FrameRounding);
    }
    return clicked;
}

inline bool FullButton(const char* label, float height = 32.0f)
{
    const float width = ImGui::GetContentRegionAvail().x;
    return Button(app::localization::Get(label), ImVec2(width, height));
}

inline bool CompactButton(const char* label, float width, float height = 32.0f)
{
    width = std::max(120.0f, width);
    return Button(app::localization::Get(label), ImVec2(width, height));
}

}
