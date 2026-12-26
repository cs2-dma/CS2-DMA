#include "Features/ESP/UI/esp_sections.h"
#include "Features/ESP/Render/presentation_policy.h"

#include "app/Core/globals.h"
#include "app/UI/MenuShell/ui_icons.h"
#include "app/UI/MenuShell/ui_widgets.h"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <utility>
#include <string>

namespace
{
    using ui::widgets::AnimateFloat;
    using ui::widgets::Pixel;
    using ui::widgets::ToggleSwitch;
    using ui::icons::Icon;

    constexpr ImGuiColorEditFlags kPickerFlags =
        ImGuiColorEditFlags_AlphaBar |
        ImGuiColorEditFlags_AlphaPreviewHalf;

    constexpr ImGuiColorEditFlags kInlineColorFlags =
        kPickerFlags | ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoLabel;

    constexpr float kSliderWidth = 160.0f;
    constexpr float kEspRowHeight = 44.0f;
    constexpr float kEspRowGap = 4.0f;
    constexpr float kEspColumnGap = 18.0f;
    

    std::string s_activeSettingsWindow = "";

    ImVec2 Add(const ImVec2& p, float x, float y)
    {
        return Pixel(p.x + x, p.y + y);
    }

    void DrawUiIcon(
        ImDrawList* drawList,
        Icon icon,
        const ImVec2& pos,
        float boxSize,
        ImU32 color,
        float glyphSize = 18.0f)
    {
        if (ui::icons::DrawCentered(
                drawList,
                g::fontUiIcons,
                icon,
                Pixel(pos.x, pos.y),
                boxSize,
                glyphSize,
                color)) {
            return;
        }

        const ImVec2 center = Pixel(pos.x + boxSize * 0.5f, pos.y + boxSize * 0.5f);
        drawList->AddCircle(center, std::max(2.0f, boxSize * 0.24f), color, 16, 1.35f);
        drawList->AddCircleFilled(center, 1.35f, color, 10);
    }

    void ColorRow(const char* id, const char* label, float* color);

    template <typename ExtraFn>
    void DrawOptionRow(const char* id,
                       Icon icon,
                       const char* label,
                       bool* enabled,
                       float* color,
                       ExtraFn&& extraFn,
                       bool showSettings = true,
                       float forcedWidth = 0.0f)
    {
        ImGui::PushID(id);

        const float availableWidth = forcedWidth > 0.0f ? forcedWidth : ImGui::GetContentRegionAvail().x - 2.0f;
        const float rowWidth = std::max(1.0f, availableWidth);
        const ImVec2 cursorPos = ImGui::GetCursorScreenPos();
        const ImVec2 rowPos = Pixel(cursorPos.x, cursorPos.y);
        const ImVec2 rowMax = Pixel(rowPos.x + rowWidth, rowPos.y + kEspRowHeight);
        ImDrawList* drawList = ImGui::GetWindowDrawList();
        const bool isEnabled = enabled && *enabled;
        const bool rowHovered = ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect(rowPos, rowMax);
        const bool settingsOpen = showSettings && s_activeSettingsWindow == id;
        const float enabledAmount = AnimateFloat(
            ImGui::GetID("##enabled_animation"),
            isEnabled ? 1.0f : 0.0f,
            16.0f);
        const float hoverAmount = AnimateFloat(
            ImGui::GetID("##hover_animation"),
            rowHovered ? 1.0f : 0.0f,
            20.0f);
        const float settingsAmount = AnimateFloat(
            ImGui::GetID("##settings_animation"),
            settingsOpen ? 1.0f : 0.0f,
            18.0f);

        ui::widgets::RowSurface(rowPos, rowMax, enabledAmount, hoverAmount, settingsAmount);

        const float contentAmount = std::max(
            enabledAmount,
            std::max(hoverAmount * 0.45f, settingsAmount * 0.35f));
        constexpr float iconSize = 20.0f;
        const ImVec2 iconPos(rowPos.x + 17.0f, rowPos.y + (kEspRowHeight - iconSize) * 0.5f);
        DrawUiIcon(
            drawList,
            icon,
            iconPos,
            iconSize,
            ui::widgets::FeatureInk(contentAmount, true));

        const float rightPad = 12.0f;
        const float settingsWidth = showSettings ? 32.0f : 0.0f;
        const float toggleX = rowMax.x - rightPad - settingsWidth - 38.0f - (showSettings ? 8.0f : 0.0f);
        const ImVec2 labelPos(rowPos.x + 55.0f, rowPos.y + (kEspRowHeight - ImGui::GetFontSize()) * 0.5f);
        ui::widgets::FeatureLabel(label, labelPos, {toggleX-8,rowMax.y}, contentAmount, rowHovered);
        ImGui::SetCursorScreenPos(ImVec2(toggleX, rowPos.y + (kEspRowHeight - 22.0f) * 0.5f));
        ToggleSwitch("toggle", enabled);

        if (showSettings) {
            ImGui::SetCursorScreenPos(ImVec2(rowMax.x - rightPad - 26.0f, rowPos.y + (kEspRowHeight - 26.0f) * 0.5f));
            ImGui::PushID("settings");
            const bool pressed = ui::widgets::SettingsGear(g::fontUiIcons, settingsOpen, rowHovered);
            ImGui::PopID();
            if (pressed) {
                if (s_activeSettingsWindow == id) {
                    s_activeSettingsWindow = "";
                } else {
                    s_activeSettingsWindow = id;
                }
            }
        }

        ImGui::SetCursorScreenPos(ImVec2(rowPos.x, rowMax.y + kEspRowGap));
        ImGui::Dummy(ImVec2(rowWidth, 1.0f));

        if (s_activeSettingsWindow == id) {
            const ui::widgets::PanelStyle style;

            char windowTitle[128];
            std::snprintf(
                windowTitle,
                sizeof(windowTitle),
                KEVQ_TR("%s Settings###%s_settings_win"),
                app::localization::Get(label),
                id);

            const ImGuiViewport* viewport = ImGui::GetMainViewport();
            const float desiredWidth = std::strcmp(id, "flags") == 0 ? 960.0f : 520.0f;
            const float popupWidth = std::min(desiredWidth, std::max(1.0f, viewport->WorkSize.x - 24.0f));
            const float popupHeight = std::max(1.0f, viewport->WorkSize.y - 24.0f);
            ImGui::SetNextWindowPos(ImVec2(viewport->WorkPos.x + viewport->WorkSize.x * 0.5f,
                viewport->WorkPos.y + 12.0f), ImGuiCond_Appearing, ImVec2(0.5f, 0.0f));
            ImGui::SetNextWindowSizeConstraints(ImVec2(popupWidth, 0.0f), ImVec2(popupWidth, popupHeight));

            bool open = true;
            if (ui::widgets::BeginPanel(windowTitle, &open, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_AlwaysAutoResize)) {
                if (color)
                    ColorRow("accent", "Accent Color", color);

                extraFn();
            }
            ImGui::End();

            if (!open) {
                s_activeSettingsWindow = "";
            }
        }

        ImGui::PopID();
    }

    struct SettingsRowLayout {
        float width = 0.0f;
        float height = 0.0f;
        ImVec2 min = {};
        ImVec2 max = {};
    };

    SettingsRowLayout BeginSettingsRow(
        const char* id,
        const char* label,
        float minimumWidth,
        float height,
        bool active,
        int inactiveBorderAlpha,
        int inactiveLabelAlpha)
    {
        ImGui::PushID(id);
        SettingsRowLayout row;
        row.width = std::max(1.0f, ImGui::GetContentRegionAvail().x);
        row.height = height;
        row.min = Pixel(ImGui::GetCursorScreenPos().x, ImGui::GetCursorScreenPos().y);
        row.max = Pixel(row.min.x + row.width, row.min.y + row.height);
        ImDrawList* drawList = ImGui::GetWindowDrawList();
        (void)inactiveBorderAlpha;
        ui::widgets::DrawRowFrame(row.min, row.max, active, ImGui::IsWindowHovered() &&
            ImGui::IsMouseHoveringRect(row.min, row.max));
        // Reserve the controls' portion even with long translations/high DPI.
        const float controlsWidth = minimumWidth >= 430.0f ? 272.0f :
            minimumWidth >= 340.0f ? kSliderWidth + 24.0f : minimumWidth >= 320.0f ? 104.0f : 62.0f;
        const ImVec4 labelClip(row.min.x, row.min.y, std::max(row.min.x, row.max.x - controlsWidth), row.max.y);
        drawList->AddText(
            nullptr, 0.0f,
            ImVec2(row.min.x + 12.0f, row.min.y + (row.height - ImGui::GetFontSize()) * 0.5f),
            ImGui::GetColorU32(ImGuiCol_Text, active ? 1.f : inactiveLabelAlpha/255.f),
            app::localization::Get(label), nullptr, 0.0f, &labelClip);
        if (ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect(row.min, ImVec2(row.max.x - controlsWidth, row.max.y)) &&
            ImGui::CalcTextSize(app::localization::Get(label)).x > labelClip.z-labelClip.x-12)
            ImGui::SetTooltip("%s", app::localization::Get(label));
        return row;
    }

    void EndSettingsRow(const SettingsRowLayout& row)
    {
        ImGui::SetCursorScreenPos(ImVec2(row.min.x, row.max.y + 7.0f));
        ImGui::Dummy(ImVec2(row.width, 1.0f));
        ImGui::PopID();
    }

    void ColorRow(const char* id, const char* label, float* color)
    {
        const SettingsRowLayout row =
            BeginSettingsRow(id, label, 300.0f, 34.0f, false, 120, 235);
        ImGui::SetCursorScreenPos(ImVec2(row.max.x - 40.0f, row.min.y + 5.0f));
        ImGui::SetNextItemWidth(26.0f);
        ImGui::ColorEdit4("##c", color, kInlineColorFlags);
        EndSettingsRow(row);
    }

    bool ToggleSetting(const char* id, const char* label, bool* toggle)
    {
        const bool isOn = toggle && *toggle;
        const SettingsRowLayout row =
            BeginSettingsRow(id, label, 300.0f, 34.0f, isOn, 116, 218);
        ImGui::SetCursorScreenPos(ImVec2(row.max.x - 50.0f, row.min.y + 7.0f));
        const bool changed = ToggleSwitch("toggle", toggle);
        EndSettingsRow(row);
        return changed;
    }

    void ToggleColorRow(const char* id, const char* label, bool* toggle, float* color)
    {
        const bool isOn = toggle && *toggle;
        const SettingsRowLayout row =
            BeginSettingsRow(id, label, 320.0f, 34.0f, isOn, 116, 218);
        ImGui::SetCursorScreenPos(ImVec2(row.max.x - 92.0f, row.min.y + 7.0f));
        ToggleSwitch("toggle", toggle);
        ImGui::SetCursorScreenPos(ImVec2(row.max.x - 40.0f, row.min.y + 5.0f));
        ImGui::SetNextItemWidth(26.0f);
        ImGui::ColorEdit4("##c", color, kInlineColorFlags);
        EndSettingsRow(row);
    }

    void SliderSettingsRow(
        const char* id,
        const char* label,
        float* value,
        float minValue,
        float maxValue,
        const char* format)
    {
        const SettingsRowLayout row =
            BeginSettingsRow(id, label, 340.0f, 38.0f, false, 116, 230);
        ImGui::SetCursorScreenPos(ImVec2(row.max.x - kSliderWidth - 12.0f, row.min.y + 8.0f));
        ImGui::SetNextItemWidth(kSliderWidth);
        ImGui::SliderFloat(
            "##s",
            value,
            minValue,
            maxValue,
            app::localization::Get(format));
        ui::widgets::SliderTrack(*value, minValue, maxValue);
        EndSettingsRow(row);
    }

    void SizeRow(const char* id, const char* label, float* size, float minValue, float maxValue)
    {
        SliderSettingsRow(id, label, size, minValue, maxValue, *size == 0.0f ? "Default" : "%.0f");
    }

    void ThicknessRow(const char* id, const char* label, float* value, float minValue, float maxValue)
    {
        SliderSettingsRow(id, label, value, minValue, maxValue, "%.2f");
    }

    void IntSliderSettingsRow(
        const char* id,
        const char* label,
        int* value,
        int minValue,
        int maxValue,
        const char* format)
    {
        const SettingsRowLayout row =
            BeginSettingsRow(id, label, 340.0f, 38.0f, false, 116, 230);
        ImGui::SetCursorScreenPos(ImVec2(row.max.x - kSliderWidth - 12.0f, row.min.y + 8.0f));
        ImGui::SetNextItemWidth(kSliderWidth);
        ImGui::SliderInt("##s", value, minValue, maxValue, format);
        ui::widgets::SliderTrack(*value, minValue, maxValue);
        EndSettingsRow(row);
    }

    void ChoiceSettingsRow(
        const char* id,
        const char* label,
        int* value,
        const char* const* options,
        int optionCount)
    {
        const int selected = std::clamp(value ? *value : 0, 0, optionCount - 1);
        const SettingsRowLayout row =
            BeginSettingsRow(id, label, 340.0f, 38.0f, false, 116, 230);
        ImGui::SetCursorScreenPos(ImVec2(row.max.x - kSliderWidth - 12.0f, row.min.y + 7.0f));
        ImGui::SetNextItemWidth(kSliderWidth);
        if (ui::widgets::BeginMenuList("##choice", app::localization::Get(options[selected]))) {
            for (int i = 0; i < optionCount; ++i) {
                const bool isSelected = i == selected;
                if (ImGui::Selectable(app::localization::Get(options[i]), isSelected) && value)
                    *value = i;
                if (isSelected)
                    ImGui::SetItemDefaultFocus();
            }
            ImGui::EndCombo();
        }
        EndSettingsRow(row);
    }

    void FlagSettingsRow(const char* id, const char* label, bool* toggle, float* color, float* size)
    {
        const bool isOn = toggle && *toggle;
        const SettingsRowLayout row =
            BeginSettingsRow(id, label, 430.0f, 38.0f, isOn, 116, 218);
        ImGui::SetCursorScreenPos(ImVec2(row.max.x - 260.0f, row.min.y + 9.0f));
        ToggleSwitch("toggle", toggle);
        ImGui::SetCursorScreenPos(ImVec2(row.max.x - 210.0f, row.min.y + 7.0f));
        ImGui::SetNextItemWidth(26.0f);
        ImGui::ColorEdit4("##c", color, kInlineColorFlags);
        ImGui::SetCursorScreenPos(ImVec2(row.max.x - 170.0f, row.min.y + 9.0f));
        ImGui::SetNextItemWidth(158.0f);
        ImGui::SliderFloat(
            "##s",
            size,
            0.0f,
            24.0f,
            *size == 0.0f ? KEVQ_TR("Default") : "%.0f");
        ui::widgets::SliderTrack(*size, 0, 24);
        EndSettingsRow(row);
    }

    void BarSettings(bool armor)
    {
        auto& p = g::espSettings.presentation;
        static constexpr const char* sides[] = {"Left", "Right", "Top", "Bottom"};
        static constexpr const char* values[] = {"Always", "When not full", "Off"};
        int& mode = armor ? p.armorValueMode : p.healthValueMode;
        mode = esp::render::ValueMode(mode, armor ? g::espArmorText : g::espHealthText);
        ChoiceSettingsRow("side", "Position", armor ? &p.armorSide : &p.healthSide, sides, 4);
        ThicknessRow("width", "Bar width", armor ? &p.armorWidth : &p.healthWidth, 1, 8);
        ChoiceSettingsRow("values", "Values", &mode, values, 3);
        if (armor) {
            static constexpr const char* styles[] = {"Bar", "Shield + value"};
            ChoiceSettingsRow("armor_style", "Display", &p.armorStyle, styles, 2);
        } else ToggleSetting("trail", "Damage trail", &p.healthTrail);
    }

    float EspGridColumnWidth()
    {
        const float availableWidth = std::max(1.0f, ImGui::GetContentRegionAvail().x);
        const float minimumColumnWidth = std::max(280.0f, ImGui::GetFontSize() * 19.0f);
        return availableWidth >= minimumColumnWidth * 2.0f + kEspColumnGap
            ? std::floor((availableWidth - kEspColumnGap) * 0.5f) : availableWidth;
    }

    template <typename LeftFn, typename RightFn>
    void RenderEspGridPair(float columnWidth, LeftFn&& leftFn, RightFn&& rightFn)
    {
        const ImVec2 start = ImGui::GetCursorScreenPos();
        const bool twoColumns = ImGui::GetContentRegionAvail().x >= columnWidth * 2.0f + kEspColumnGap - 1.0f;
        leftFn(columnWidth);
        ImGui::SetCursorScreenPos(twoColumns ? ImVec2(start.x + columnWidth + kEspColumnGap, start.y)
            : ImVec2(start.x, start.y + kEspRowHeight + kEspRowGap));
        rightFn(columnWidth);
        ImGui::SetCursorScreenPos(ImVec2(start.x, start.y + (kEspRowHeight + kEspRowGap) * (twoColumns ? 1.0f : 2.0f)));
        ImGui::Dummy(ImVec2(0.0f, 0.0f));
    }
}

void ui::tabs::esp_sections::RenderCoreSection()
{
    if (!g::espEnabled) {
        s_activeSettingsWindow.clear();
        DrawOptionRow("enable", Icon::Radar, "Enable ESP", &g::espEnabled, nullptr, [] {}, false);
        return;
    }

    const float columnWidth = EspGridColumnWidth();
    RenderEspGridPair(
        columnWidth,
        [](float width) { DrawOptionRow("enable", Icon::Radar, "Enable ESP", &g::espEnabled, nullptr, [] {}, false, width); },
        [](float width) { DrawOptionRow("preview", Icon::Display, "ESP Preview", &g::espPreviewOpen, nullptr, [] {}, false, width); });
}

void ui::tabs::esp_sections::RenderOptionsGrid()
{
    if (!g::espEnabled)
        return;
    const float columnWidth = EspGridColumnWidth();
    const auto renderPair = [columnWidth](auto&& leftFn, auto&& rightFn) {
        RenderEspGridPair(columnWidth, std::forward<decltype(leftFn)>(leftFn), std::forward<decltype(rightFn)>(rightFn));
    };

    renderPair(
        [] (float width) { DrawOptionRow("box", Icon::BoundingBoxCircles, "ESP Box", &g::espBox, g::espBoxColor, [] {
                static constexpr const char* kBoxStyles[] = { "Corners", "Full", "Dashed" };
                ChoiceSettingsRow("style", "Box Style", &g::espBoxStyle, kBoxStyles, 3);
                if (g::espBoxStyle == 0)
                    IntSliderSettingsRow("corner", "Corner Length", &g::espBoxCornerPercent, 10, 45, "%d%%");
                ThicknessRow("thick", "Thickness", &g::espBoxThickness, 0.5f, 4.0f);
            }, true, width); },
        [] (float width) { DrawOptionRow("skeleton", Icon::PersonArmsUp, "Skeleton", &g::espSkeleton, g::espSkeletonColor, [] {
                ToggleSetting("dots", "Show Dots", &g::espSkeletonDots);
                ToggleSetting("head_circle", "Head circle", &g::espSkeletonHeadCircle);
                if (g::espSkeletonHeadCircle)
                    ThicknessRow("head_scale", "Head circle scale", &g::espSkeletonHeadScale, 0.5f, 2.0f);
                ThicknessRow("thick", "Thickness", &g::espSkeletonThickness, 0.5f, 4.0f);
            }, true, width); });

    renderPair(
        [] (float width) { DrawOptionRow("health", Icon::HeartPulse, "Health Bar", &g::espHealth, nullptr, [] {
                static constexpr const char* kColorModes[] = { "Dynamic", "Solid", "Gradient" };
                ChoiceSettingsRow("mode", "Color Mode", &g::espHealthColorMode, kColorModes, 3);
                if (g::espHealthColorMode != 0)
                    ColorRow("accent", "Accent Color", g::espHealthColor);
                if (g::espHealthColorMode == 2)
                    ColorRow("low", "Low Color", g::espHealthLowColor);
                BarSettings(false);
            }, true, width); },
        [] (float width) { DrawOptionRow("teammates", Icon::People, "Show Teammates", &g::espShowTeammates, nullptr, [] {
            ImGui::TextDisabled(
                "%s",
                KEVQ_TR("Uses the same ESP options as enemies."));
            }, true, width); });

    renderPair(
        [] (float width) { DrawOptionRow("armor", Icon::Shield, "Armor Bar", &g::espArmor, nullptr, [] {
                static constexpr const char* kColorModes[] = { "Dynamic", "Solid", "Gradient" };
                ChoiceSettingsRow("mode", "Color Mode", &g::espArmorColorMode, kColorModes, 3);
                if (g::espArmorColorMode != 0)
                    ColorRow("accent", "Accent Color", g::espArmorColor);
                if (g::espArmorColorMode == 2)
                    ColorRow("low", "Low Color", g::espArmorLowColor);
                BarSettings(true);
            }, true, width); },
        [] (float width) { DrawOptionRow("flags", Icon::Flag, "Player Flags", &g::espFlags, nullptr, [] {
                const bool wide = ImGui::GetContentRegionAvail().x >= 880.0f;
                if (!ImGui::BeginTable("flag_settings_layout", wide ? 2 : 1,
                    ImGuiTableFlags_SizingStretchSame | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_PadOuterX)) return;
                ImGui::TableNextColumn();
                FlagSettingsRow("name", "Name", &g::espName, g::espNameColor, &g::espNameFontSize);
                FlagSettingsRow("distance", "Distance", &g::espDistance, g::espDistanceColor, &g::espDistanceSize);
                FlagSettingsRow("blind", "Blind", &g::espFlagBlind, g::espFlagBlindColor, &g::espFlagBlindSize);
                FlagSettingsRow("scoped", "Scoped", &g::espFlagScoped, g::espFlagScopedColor, &g::espFlagScopedSize);
                FlagSettingsRow("defusing", "Defusing", &g::espFlagDefusing, g::espFlagDefusingColor, &g::espFlagDefusingSize);
                FlagSettingsRow("kit", "Kit", &g::espFlagKit, g::espFlagKitColor, &g::espFlagKitSize);
                FlagSettingsRow("money", "Money", &g::espFlagMoney, g::espFlagMoneyColor, &g::espFlagMoneySize);
                auto& p = g::espSettings.presentation;
                ToggleSetting("reload", "Reloading", &p.flagReload);
                ToggleSetting("c4", "C4 carrier", &p.flagBomb);
                ImGui::TableNextColumn();
                ToggleSetting("money_compact", "Compact money", &p.compactMoney);
                ToggleSetting("elevation", "Height indicator", &p.distanceHeight);
                static constexpr const char* styles[] = {"Text", "Icons", "Icons + text"};
                static constexpr const char* sides[] = {"Left", "Right"};
                static constexpr const char* nameSides[] = {"Top", "Bottom", "Left", "Right"};
                ChoiceSettingsRow("flag_style", "Status display", &p.flagsStyle, styles, 3);
                ChoiceSettingsRow("flag_side", "Status position", &p.flagsSide, sides, 2);
                ChoiceSettingsRow("name_side", "Name position", &p.nameSide, nameSides, 4);
                SliderSettingsRow("name_width", "Name max width", &p.nameMaxWidth, 50, 300, "%.0f px");
                IntSliderSettingsRow("flag_limit", "Status limit", &p.flagsLimit, 1, 7, "%d");
                if (ui::widgets::Disclosure(KEVQ_TR("Status priority"))) {
                    static constexpr const char* names[] = {"Defusing", "Reloading", "Blind", "Scoped", "C4", "Kit", "Money"};
                    p.flagsOrder = esp::render::NormalizeFlagOrder(p.flagsOrder);
                    for (int i = 0; i < 7; ++i) {
                        ImGui::PushID(i);
                        int selected = p.flagsOrder[i] > 5 ? p.flagsOrder[i] - 1 : p.flagsOrder[i];
                        const std::string label = std::to_string(i+1);
                        ChoiceSettingsRow("order", label.c_str(), &selected, names, 7);
                        if (selected >= 5) ++selected;
                        if (selected != p.flagsOrder[i]) {
                            auto found = std::find(p.flagsOrder.begin(), p.flagsOrder.end(), selected);
                            if (found != p.flagsOrder.end()) std::swap(p.flagsOrder[i], *found);
                        }
                        ImGui::PopID();
                    }
                }
                ImGui::EndTable();
            }, true, width); });

    renderPair(
        [] (float width) { DrawOptionRow("vis", Icon::Eye, "Visibility Colors", &g::espVisibilityColoring, g::espVisibleColor, [] {
                ColorRow("occ", "Occluded", g::espHiddenColor);
                auto& p = g::espSettings.presentation;
                ColorRow("unknown", "Unknown", p.unknownColor);
                ToggleSetting("box", "Color box", &p.visibilityBox);
                ToggleSetting("bones", "Color skeleton", &p.visibilitySkeleton);
                ToggleSetting("arrows", "Color arrows", &p.visibilityArrows);
            }, true, width); },
        [] (float width) { DrawOptionRow("weapon", Icon::Crosshair, "Weapon Label", &g::espWeapon, nullptr, [] {
                ToggleColorRow("txt", "Label Text", &g::espWeaponText, g::espWeaponTextColor);
                SizeRow("txtsz", "Text Size", &g::espWeaponTextSize, 0.0f, 24.0f);
                ImGui::Separator();
                ToggleColorRow("icon", "Icon Weapon", &g::espWeaponIcon, g::espWeaponIconColor);
                static constexpr const char* weapons[] = {"Active weapon", "Primary inventory weapon"};
                int weaponMode = g::espWeaponIconNoKnife ? 1 : 0;
                ChoiceSettingsRow("weapon_mode", "Weapon source", &weaponMode, weapons, 2);
                g::espWeaponIconNoKnife = weaponMode == 1;
                SizeRow("iconsz", "Icon Size", &g::espWeaponIconSize, 10.0f, 30.0f);
                ImGui::Separator();
                ToggleColorRow("ammo", "Weapon Ammo", &g::espWeaponAmmo, g::espWeaponAmmoColor);
                SizeRow("ammosz", "Ammo Size", &g::espWeaponAmmoSize, 0.0f, 24.0f);
            }, true, width); });

    renderPair(
        [] (float width) { DrawOptionRow("bomb", Icon::Stopwatch, "Bomb ESP", &g::espBombInfo, g::espBombColor, [] {
                ToggleSetting("text", "Show Text", &g::espBombText);
                ToggleSetting("timer", "Bomb Time", &g::espBombTime);
                ImGui::BeginDisabled(!g::espBombTime);
                ToggleSetting("timer_menu", "Show With Menu", &g::espBombTimerShowWithMenu);
                ImGui::EndDisabled();
                SizeRow("bmbtxtsz", "Text Size", &g::espBombTextSize, 0.0f, 24.0f);
            }, true, width); },
        [] (float width) { DrawOptionRow("snap", Icon::Rulers, "Snap Lines", &g::espSnaplines, g::espSnaplineColor, [] {
                auto& p = g::espSettings.presentation;
                if (p.snapOrigin < 0) p.snapOrigin = g::espSnaplineFromTop ? 0 : 1;
                static constexpr const char* origins[] = {"Top", "Bottom", "Center"};
                static constexpr const char* ends[] = {"Feet", "Body center"};
                ChoiceSettingsRow("origin", "Start", &p.snapOrigin, origins, 3);
                ChoiceSettingsRow("end", "End", &p.snapEndpoint, ends, 2);
                ThicknessRow("thickness", "Thickness", &p.snapThickness, 0.5f, 4);
                SliderSettingsRow("opacity", "Opacity", &p.snapOpacity, 0, 1, "%.2f");
                SliderSettingsRow("distance", "Max distance", &p.snapMaxDistance, 1, 500, "%.0f m");
                ToggleSetting("nearest", "Nearest only", &p.snapNearest);
                if (!p.snapNearest) IntSliderSettingsRow("limit", "Maximum lines", &p.snapLimit, 1, 64, "%d");
            }, true, width); });

    renderPair(
        [] (float width) { DrawOptionRow("arrows", Icon::ArrowsFullscreen, "Screen Arrows", &g::espOffscreenArrows, g::espOffscreenColor, [] {
                SizeRow("sz", "Arrow Size", &g::espOffscreenSize, 6.0f, 36.0f);
            }, true, width); },
        [] (float) {});


}

#ifdef KEVQ_UI_SMOKE_TESTS
namespace ui::tabs::esp_sections::testing {
    void OpenSettings(const char* id) { s_activeSettingsWindow = id ? id : ""; }
}
#endif
