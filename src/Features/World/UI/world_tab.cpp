#include "Features/World/UI/world_tab.h"

#include "Features/World/grenade_helper.h"
#include "Features/ESP/weapon_catalog.h"
#include "app/Core/globals.h"
#include "app/Localization/localization.h"
#include "app/UI/MenuShell/ui_icons.h"
#include "app/UI/MenuShell/ui_widgets.h"

#include <imgui.h>

#include <algorithm>
#include <array>
#include <cfloat>
#include <cstdio>
#include <cstdint>

namespace
{
    enum class WorldSettingsPanel : uint8_t
    {
        None,
        WorldEsp,
        DroppedItems,
        GrenadeHelper,
    };


    bool DrawFeatureRow(
        const char* id,
        const char* label,
        ui::icons::Icon icon,
        bool* enabled,
        bool settingsSelected,
        bool showSettings = true)
    {
        const float width = std::max(260.0f, ImGui::GetContentRegionAvail().x - 2.0f);
        const auto row = ui::widgets::BeginControlRow(
            id,
            "",
            width,
            50.0f,
            enabled && *enabled,
            enabled && *enabled ? 255 : 210);
        const bool settingsClicked = ui::widgets::FeatureControls(
            row, label, enabled, icon, g::fontUiIcons, settingsSelected, showSettings);
        ui::widgets::EndControlRow(row);
        return settingsClicked;
    }

    using DroppedCategory = esp::weapons::DroppedWeaponCategory;

    struct DroppedCategoryRow
    {
        DroppedCategory category;
        const char* label;
    };

    constexpr std::array kDroppedCategories = {
        DroppedCategoryRow{ DroppedCategory::Pistols, "Pistols" },
        DroppedCategoryRow{ DroppedCategory::Rifles, "Rifles" },
        DroppedCategoryRow{ DroppedCategory::Snipers, "Sniper Rifles" },
        DroppedCategoryRow{ DroppedCategory::Smgs, "SMGs" },
        DroppedCategoryRow{ DroppedCategory::Shotguns, "Shotguns" },
        DroppedCategoryRow{ DroppedCategory::MachineGuns, "Machine Guns" },
        DroppedCategoryRow{ DroppedCategory::Equipment, "Equipment" },
    };

    void SetDroppedCategoryEnabled(DroppedCategory category, bool enabled)
    {
        for (uint16_t itemId = 1; itemId < g::espItemEnabledMask.size(); ++itemId) {
            if (esp::weapons::DroppedWeaponCategoryFromItemId(itemId) == category)
                g::espItemEnabledMask.set(itemId, enabled);
        }
    }

    void SetAllDroppedItemsEnabled(bool enabled)
    {
        for (uint16_t itemId = 1; itemId < g::espItemEnabledMask.size(); ++itemId) {
            if (esp::weapons::IsDroppedWeaponItemId(itemId))
                g::espItemEnabledMask.set(itemId, enabled);
        }
    }

    void DrawDroppedItemsSettings()
    {
        ImGui::BeginDisabled(!g::espItem);
        ui::widgets::ToggleRow("item_name", "Weapon Name", &g::espItemText);
        ui::widgets::ToggleRow("item_icon", "Weapon Icon", &g::espItemIcon);
        ui::widgets::ToggleRow("item_highlight", "Weapon Highlight", &g::espItemHighlight);
        ui::widgets::ColorRow(
            "item_color",
            "Dropped Item Color",
            g::espItemColor,
            ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_NoInputs);

        ImGui::SeparatorText(KEVQ_TR("Categories"));
        if (ui::widgets::Button(KEVQ_TR("Select All"), ImVec2(112.0f, 30.0f)))
            SetAllDroppedItemsEnabled(true);
        ImGui::SameLine();
        if (ui::widgets::Button(KEVQ_TR("Clear All"), ImVec2(112.0f, 30.0f)))
            SetAllDroppedItemsEnabled(false);

        if (ImGui::BeginTable(
                "##dropped_categories",
                2,
                ImGuiTableFlags_SizingStretchSame | ImGuiTableFlags_NoPadOuterX)) {
            for (size_t categoryIndex = 0;
                 categoryIndex < kDroppedCategories.size();
                 ++categoryIndex) {
                const DroppedCategoryRow& row = kDroppedCategories[categoryIndex];
                bool hasItems = false;
                bool anyEnabled = false;
                bool allEnabled = true;
                for (uint16_t itemId = 1;
                     itemId < g::espItemEnabledMask.size();
                     ++itemId) {
                    if (esp::weapons::DroppedWeaponCategoryFromItemId(itemId) != row.category)
                        continue;
                    hasItems = true;
                    const bool enabled = g::espItemEnabledMask.test(itemId);
                    anyEnabled = anyEnabled || enabled;
                    allEnabled = allEnabled && enabled;
                }
                if (!hasItems)
                    continue;

                if ((categoryIndex % 2u) == 0u)
                    ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(static_cast<int>(categoryIndex % 2u));
                bool categoryEnabled = allEnabled;
                ImGui::PushID(static_cast<int>(categoryIndex));
                if (ImGui::Checkbox(KEVQ_TR(row.label), &categoryEnabled))
                    SetDroppedCategoryEnabled(row.category, categoryEnabled);
                ImGui::PopID();
                if (anyEnabled && !allEnabled) {
                    ImGui::SameLine();
                    ImGui::TextDisabled("%s", KEVQ_TR("Partial"));
                }
            }
            ImGui::EndTable();
        }

        ImGui::SeparatorText(KEVQ_TR("Individual Weapons"));
        if (ImGui::BeginChild(
                "##dropped_weapon_list",
                ImVec2(0.0f, 220.0f),
                ImGuiChildFlags_Borders)) {
            if (ImGui::BeginTable(
                    "##dropped_weapon_grid",
                    2,
                    ImGuiTableFlags_SizingStretchSame | ImGuiTableFlags_NoPadOuterX)) {
                int visibleIndex = 0;
                for (uint16_t itemId = 1;
                     itemId < g::espItemEnabledMask.size();
                     ++itemId) {
                    if (!esp::weapons::IsDroppedWeaponItemId(itemId))
                        continue;
                    const char* weaponName = esp::weapons::WeaponNameFromItemId(itemId);
                    if (!weaponName)
                        continue;
                    if ((visibleIndex % 2) == 0)
                        ImGui::TableNextRow();
                    ImGui::TableSetColumnIndex(visibleIndex % 2);
                    bool enabled = g::espItemEnabledMask.test(itemId);
                    ImGui::PushID(static_cast<int>(itemId));
                    if (ImGui::Checkbox(weaponName, &enabled))
                        g::espItemEnabledMask.set(itemId, enabled);
                    ImGui::PopID();
                    ++visibleIndex;
                }
                ImGui::EndTable();
            }
        }
        ImGui::EndChild();
        ImGui::EndDisabled();
    }
}

void ui::tabs::WorldTab::Render(MenuState& state, IStatusSink& statusSink)
{
    (void)state;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12.0f, 12.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(10.0f, 8.0f));
    ImGui::BeginChild("##worldchild", ImVec2(0, 0), ImGuiChildFlags_Borders);

    static WorldSettingsPanel activePanel = WorldSettingsPanel::None;
    const bool stacked = ImGui::GetContentRegionAvail().x < 540.0f;
    if (ImGui::BeginTable(
            "##world_features",
            stacked ? 1 : 2,
            ImGuiTableFlags_SizingStretchSame | ImGuiTableFlags_NoPadOuterX)) {
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        if (DrawFeatureRow(
                "world_esp",
                "World ESP",
                ui::icons::Icon::Globe,
                &g::espWorld,
                activePanel == WorldSettingsPanel::WorldEsp)) {
            activePanel = activePanel == WorldSettingsPanel::WorldEsp
                ? WorldSettingsPanel::None
                : WorldSettingsPanel::WorldEsp;
        }
        ImGui::TableNextColumn();
        if (DrawFeatureRow(
                "dropped_items",
                "Dropped Items",
                ui::icons::Icon::Display,
                &g::espItem,
                activePanel == WorldSettingsPanel::DroppedItems)) {
            activePanel = activePanel == WorldSettingsPanel::DroppedItems
                ? WorldSettingsPanel::None
                : WorldSettingsPanel::DroppedItems;
        }
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        if (DrawFeatureRow(
                "grenade_helper",
                "Grenade Helper",
                ui::icons::Icon::Crosshair,
                &g::grenadeHelperEnabled,
                activePanel == WorldSettingsPanel::GrenadeHelper)) {
            activePanel = activePanel == WorldSettingsPanel::GrenadeHelper
                ? WorldSettingsPanel::None
                : WorldSettingsPanel::GrenadeHelper;
        }
        ImGui::EndTable();
    }

    ImGui::EndChild();
    ImGui::PopStyleVar(2);

    if (activePanel == WorldSettingsPanel::None)
        return;

    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    const auto screen = viewport->WorkSize;
    const auto widths = activePanel == WorldSettingsPanel::GrenadeHelper ? ImVec2(760, 920) :
        activePanel == WorldSettingsPanel::DroppedItems ? ImVec2(480, 620) : ImVec2(380, 560);
    const float maxWidth = std::clamp(screen.x - 16.0f, 1.0f, widths.y);
    const float startX = std::min(ImGui::GetWindowPos().x + 550.f,
        viewport->WorkPos.x + std::max(8.f,screen.x-maxWidth-8.f));
    ImGui::SetNextWindowPos({startX,viewport->GetWorkCenter().y}, ImGuiCond_Appearing, {0,0.5f});
    ImGui::SetNextWindowSizeConstraints(ImVec2(std::min(widths.x, maxWidth), 0.0f),
        ImVec2(maxWidth, std::max(1.0f, screen.y - 16.0f)));
    const ui::widgets::PanelStyle style;

    bool open = true;
    if (activePanel == WorldSettingsPanel::WorldEsp) {
        char title[128] = {};
        std::snprintf(
            title,
            sizeof(title),
            "%s###world_esp_settings_window",
            KEVQ_TR("World ESP Settings"));
        if (ui::widgets::BeginPanel(title, &open, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_AlwaysAutoResize)) {
            ImGui::BeginDisabled(!g::espWorld);
            ui::widgets::ToggleRow("projectiles", "Projectiles", &g::espWorldProjectiles);
            ui::widgets::ToggleRow("smoke_timer", "Smoke Timer", &g::espWorldSmokeTimer);
            ui::widgets::ColorRow("smoke_timer_color", "Smoke Label Color", g::espWorldSmokeTimerColor, ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_NoInputs);
            ui::widgets::ToggleRow("molotov_timer", "Molotov Timer", &g::espWorldInfernoTimer);
            ui::widgets::ColorRow("molotov_timer_color", "Molotov Label Color", g::espWorldInfernoTimerColor, ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_NoInputs);
            ui::widgets::ToggleRow("decoy_timer", "Decoy Timer", &g::espWorldDecoyTimer);
            ui::widgets::ColorRow("world_color", "World Color", g::espWorldColor, ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_NoInputs);
            ImGui::EndDisabled();
        }
        ImGui::End();
    } else if (activePanel == WorldSettingsPanel::DroppedItems) {
        char title[128] = {};
        std::snprintf(
            title,
            sizeof(title),
            "%s###dropped_items_settings_window",
            KEVQ_TR("Dropped Items Settings"));
        if (ui::widgets::BeginPanel(
                title,
                &open,
                ImGuiWindowFlags_NoCollapse |
                    ImGuiWindowFlags_AlwaysAutoResize)) {
            DrawDroppedItemsSettings();
        }
        ImGui::End();
    } else {
        char title[128] = {};
        std::snprintf(
            title,
            sizeof(title),
            "%s###grenade_helper_settings_window",
            KEVQ_TR("Grenade Helper Settings"));
        if (ui::widgets::BeginPanel(title, &open, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_AlwaysAutoResize)) {
            if (ui::widgets::BeginPanelTabs("##grenade_helper_tabs")) {
                if (ui::widgets::BeginPanelTab(KEVQ_TR("Options"))) {
                    ImGui::BeginDisabled(!g::grenadeHelperEnabled);
                    world::grenade_helper::RenderSettings(statusSink);
                    ImGui::EndDisabled();
                    ImGui::EndTabItem();
                }
                if (ui::widgets::BeginPanelTab(KEVQ_TR("Lineups"))) {
                    world::grenade_helper::RenderSpotList(statusSink);
                    ImGui::EndTabItem();
                }
                ImGui::EndTabBar();
            }
        }
        ImGui::End();
    }

    if (!open)
        activePanel = WorldSettingsPanel::None;
}
