#include "Features/Settings/UI/settings_tab.h"

#include "Features/Settings/UI/settings_sections.h"
#include "app/UI/MenuShell/menu_state.h"
#include "app/UI/MenuShell/ui_widgets.h"
#include "app/Core/globals.h"
#include "app/UI/MenuShell/tab_page.h"
#include "app/UI/MenuShell/version_notice.h"
#include "app/Localization/localization.h"

#include <imgui.h>

void ui::tabs::SettingsTab::Render(MenuState& state, IStatusSink& statusSink)
{
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(12, 10));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(18, 16));
    ImGui::BeginChild("##settingschild", {0,0}, 0, ImGuiWindowFlags_NoBackground);
    const float available = ImGui::GetContentRegionAvail().x;
    const bool split = available >= 590;
    const float width = split ? std::floor((available-12)*0.5f) : available;
    const auto card = [&](const char* id, float w, auto&& content) {
        if (ImGui::BeginChild(id, {w,0}, ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY |
                ImGuiChildFlags_AlwaysAutoResize, ImGuiWindowFlags_NoScrollbar)) {
            content();
        }
        ImGui::EndChild();
    };
    if (state.settingsPage == MenuState::SettingsPage::General) {
        ImGui::BeginGroup();
        card("##display",width,[&] {
            settings_sections::RenderScreenSection();
        });
        card("##interface",width,[&] {
            ui::widgets::SectionTitle("Interface");
            settings_sections::RenderLanguageSection(statusSink);
            ui::widgets::ToggleRow("menu_motion","Menu animations",&g::uiSettings.menuMotion);
        });
        ImGui::EndGroup();
        if (split) ImGui::SameLine(0,12);
        ImGui::BeginGroup();
        card("##keys",width,[&] {
            settings_sections::RenderControlsSection(state,statusSink);
        });
        card("##system",width,[&] {
            ui::widgets::SectionTitle("System");
            if (ui::widgets::FullButton(state.debugOpen ? "Close Debug / Telemetry" : "Open Debug / Telemetry"))
                state.debugOpen = !state.debugOpen;
            ui::RenderVersionNotice(app::updates::GetStatus(),true);
        });
        const float inset = ImGui::GetStyle().WindowPadding.x;
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + inset);
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + width - 2 * inset);
        ImGui::TextDisabled("%s", "Telegram: @ne_sravnim | Discord: Corakevq");
        ImGui::PopTextWrapPos();
        ImGui::EndGroup();
    } else if (state.settingsPage == MenuState::SettingsPage::Profiles) {
        card("##profiles",available,[&] { settings_sections::RenderProfilesSection(state,statusSink); });
    } else {
        card("##devices",available,[&] { settings_sections::RenderInputDeviceSection(statusSink); });
    }
    ImGui::EndChild();
    if (state.debugOpen) settings_sections::RenderDebugWindow(&state.debugOpen);
    ImGui::PopStyleVar(2);
}
