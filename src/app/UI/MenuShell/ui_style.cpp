#include "app/UI/MenuShell/ui_style.h"

#include "app/UI/MenuShell/menu_controller.h"

#include <imgui.h>

ui::theme::Scope::Scope(bool useMotion)
{
    inMenu = true;
    motion = useMotion;
    const auto color = [this](ImGuiCol index, ImU32 value) {
        ImGui::PushStyleColor(index, value);
        ++colors_;
    };
    const auto style = [this](ImGuiStyleVar index, float value) {
        ImGui::PushStyleVar(index, value);
        ++vars_;
    };
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {18, 16});
    ++vars_;
    style(ImGuiStyleVar_WindowRounding, 28);
    style(ImGuiStyleVar_ChildRounding, 16);
    style(ImGuiStyleVar_FrameRounding, 8);
    style(ImGuiStyleVar_PopupRounding, 12);
    style(ImGuiStyleVar_ScrollbarSize, 7);
    style(ImGuiStyleVar_GrabRounding, 6);
    style(ImGuiStyleVar_TabBarBorderSize, 0);
    style(ImGuiStyleVar_TabRounding, 8);
    style(ImGuiStyleVar_TabBorderSize, 0);
    style(ImGuiStyleVar_PopupBorderSize, 1);
    color(ImGuiCol_Text, IM_COL32(244,244,244,255));
    color(ImGuiCol_TextDisabled, IM_COL32(166,166,167,255));
    color(ImGuiCol_WindowBg, IM_COL32(13,13,15,255));
    color(ImGuiCol_ChildBg, IM_COL32(5,5,8,186));
    color(ImGuiCol_PopupBg, IM_COL32(17,17,19,255));
    color(ImGuiCol_Border, IM_COL32(255,255,255,21));
    color(ImGuiCol_FrameBg, IM_COL32(255,255,255,10));
    color(ImGuiCol_FrameBgHovered, IM_COL32(255,255,255,19));
    color(ImGuiCol_FrameBgActive, IM_COL32(255,255,255,26));
    color(ImGuiCol_InputTextCursor, IM_COL32(240,240,242,255));
    color(ImGuiCol_TextLink, IM_COL32(223,223,227,255));
    color(ImGuiCol_TreeLines, IM_COL32(255,255,255,55));
    color(ImGuiCol_CheckboxSelectedBg, IM_COL32(255,255,255,32));
    color(ImGuiCol_DragDropTargetBg, IM_COL32(255,255,255,20));
    color(ImGuiCol_TextSelectedBg, IM_COL32(255,255,255,52));
    color(ImGuiCol_NavCursor, IM_COL32(235,235,237,185));
    color(ImGuiCol_DragDropTarget, IM_COL32(235,235,237,210));
    color(ImGuiCol_TitleBgCollapsed, IM_COL32(14,14,16,255));
    color(ImGuiCol_MenuBarBg, IM_COL32(16,16,18,255));
    color(ImGuiCol_TableHeaderBg, IM_COL32(255,255,255,13));
    color(ImGuiCol_TableBorderStrong, IM_COL32(255,255,255,28));
    color(ImGuiCol_TableBorderLight, IM_COL32(255,255,255,17));
    color(ImGuiCol_TableRowBgAlt, IM_COL32(255,255,255,6));
    color(ImGuiCol_ModalWindowDimBg, IM_COL32(0,0,0,150));
    color(ImGuiCol_SeparatorHovered, IM_COL32(255,255,255,63));
    color(ImGuiCol_SeparatorActive, IM_COL32(255,255,255,106));
    color(ImGuiCol_TabSelectedOverline, IM_COL32(230,230,232,230));
    color(ImGuiCol_TabDimmedSelectedOverline, IM_COL32(181,181,183,160));
    color(ImGuiCol_TitleBg, IM_COL32(14,14,16,255));
    color(ImGuiCol_TitleBgActive, IM_COL32(20,20,22,255));
    color(ImGuiCol_ScrollbarBg, IM_COL32(0,0,3,0));
    color(ImGuiCol_ScrollbarGrab, IM_COL32(255,255,255,41));
    color(ImGuiCol_ScrollbarGrabHovered, IM_COL32(255,255,255,73));
    color(ImGuiCol_ScrollbarGrabActive, IM_COL32(255,255,255,101));
    color(ImGuiCol_CheckMark, IM_COL32(231,231,233,255));
    color(ImGuiCol_SliderGrab, IM_COL32(141,141,142,130));
    color(ImGuiCol_SliderGrabActive, IM_COL32(150,150,151,184));
    color(ImGuiCol_Button, IM_COL32(255,255,255,10));
    color(ImGuiCol_ButtonHovered, IM_COL32(255,255,255,19));
    color(ImGuiCol_ButtonActive, IM_COL32(111,111,112,146));
    color(ImGuiCol_Header, IM_COL32(255,255,255,16));
    color(ImGuiCol_HeaderHovered, IM_COL32(255,255,255,23));
    color(ImGuiCol_HeaderActive, IM_COL32(119,119,120,102));
    color(ImGuiCol_Separator, IM_COL32(255,255,255,20));
    color(ImGuiCol_Tab, IM_COL32(255,255,255,9));
    color(ImGuiCol_TabHovered, IM_COL32(255,255,255,23));
    color(ImGuiCol_TabSelected, IM_COL32(255,255,255,34));
    color(ImGuiCol_TabDimmed, IM_COL32(27,27,29,255));
    color(ImGuiCol_TabDimmedSelected, IM_COL32(45,45,47,255));
    color(ImGuiCol_ResizeGrip, IM_COL32(255,255,255,30));
    color(ImGuiCol_ResizeGripHovered, IM_COL32(255,255,255,88));
    color(ImGuiCol_ResizeGripActive, IM_COL32(130,130,131,170));
}

ui::theme::Scope::~Scope()
{
    if (colors_) ImGui::PopStyleColor(colors_);
    if (vars_) ImGui::PopStyleVar(vars_);
    inMenu = oldScope_;
    motion = oldMotion_;
}

void ui::ApplyStyle()
{
    ImGui::StyleColorsDark();

    ImGuiStyle& s = ImGui::GetStyle();
    s.WindowPadding = ImVec2(8, 12);
    s.FramePadding = ImVec2(8, 6);
    s.ItemSpacing = ImVec2(10, 7);
    s.ItemInnerSpacing = ImVec2(7, 5);
    s.ScrollbarSize = 13.0f;
    s.GrabMinSize = 10.0f;

    s.WindowRounding = 8.0f;
    s.ChildRounding = 7.0f;
    s.FrameRounding = 5.0f;
    s.PopupRounding = 6.0f;
    s.ScrollbarRounding = 6.0f;
    s.GrabRounding = 5.0f;
    s.TabRounding = 5.0f;

    s.WindowBorderSize = 1.0f;
    s.ChildBorderSize = 1.0f;
    s.FrameBorderSize = 1.0f;
    s.PopupBorderSize = 1.0f;
    s.TabBorderSize = 0.0f;
    s.WindowTitleAlign = ImVec2(0.00f, 0.50f);

    ImVec4* c = s.Colors;
    c[ImGuiCol_Text] = ImVec4(0.90f, 0.90f, 0.90f, 1.00f);
    c[ImGuiCol_TextDisabled] = ImVec4(0.58f, 0.58f, 0.58f, 1.00f);
    c[ImGuiCol_WindowBg] = ImVec4(0.03f, 0.03f, 0.03f, 0.98f);
    c[ImGuiCol_ChildBg] = ImVec4(0.06f, 0.06f, 0.06f, 0.96f);
    c[ImGuiCol_PopupBg] = ImVec4(0.08f, 0.08f, 0.08f, 0.98f);
    c[ImGuiCol_Border] = ImVec4(0.20f, 0.20f, 0.20f, 0.75f);
    c[ImGuiCol_BorderShadow] = ImVec4(0.00f, 0.00f, 0.00f, 0.00f);

    c[ImGuiCol_FrameBg] = ImVec4(0.10f, 0.10f, 0.10f, 1.00f);
    c[ImGuiCol_FrameBgHovered] = ImVec4(0.15f, 0.15f, 0.15f, 1.00f);
    c[ImGuiCol_FrameBgActive] = ImVec4(0.19f, 0.19f, 0.19f, 1.00f);

    c[ImGuiCol_TitleBg] = ImVec4(0.02f, 0.02f, 0.02f, 1.00f);
    c[ImGuiCol_TitleBgActive] = ImVec4(0.05f, 0.05f, 0.05f, 1.00f);
    c[ImGuiCol_TitleBgCollapsed] = ImVec4(0.02f, 0.02f, 0.02f, 0.85f);

    c[ImGuiCol_MenuBarBg] = ImVec4(0.06f, 0.06f, 0.06f, 1.00f);

    c[ImGuiCol_ScrollbarBg] = ImVec4(0.03f, 0.03f, 0.03f, 0.70f);
    c[ImGuiCol_ScrollbarGrab] = ImVec4(0.18f, 0.18f, 0.18f, 0.95f);
    c[ImGuiCol_ScrollbarGrabHovered] = ImVec4(0.25f, 0.25f, 0.25f, 1.00f);
    c[ImGuiCol_ScrollbarGrabActive] = ImVec4(0.30f, 0.30f, 0.30f, 1.00f);

    c[ImGuiCol_CheckMark] = ImVec4(0.92f, 0.92f, 0.92f, 1.00f);
    c[ImGuiCol_SliderGrab] = ImVec4(0.70f, 0.70f, 0.70f, 1.00f);
    c[ImGuiCol_SliderGrabActive] = ImVec4(0.88f, 0.88f, 0.88f, 1.00f);

    c[ImGuiCol_Button] = ImVec4(0.14f, 0.14f, 0.14f, 1.00f);
    c[ImGuiCol_ButtonHovered] = ImVec4(0.20f, 0.20f, 0.20f, 1.00f);
    c[ImGuiCol_ButtonActive] = ImVec4(0.27f, 0.27f, 0.27f, 1.00f);

    c[ImGuiCol_Header] = ImVec4(0.14f, 0.14f, 0.14f, 0.95f);
    c[ImGuiCol_HeaderHovered] = ImVec4(0.20f, 0.20f, 0.20f, 0.98f);
    c[ImGuiCol_HeaderActive] = ImVec4(0.25f, 0.25f, 0.25f, 1.00f);

    c[ImGuiCol_Separator] = ImVec4(0.22f, 0.22f, 0.22f, 0.65f);
    c[ImGuiCol_SeparatorHovered] = ImVec4(0.30f, 0.30f, 0.30f, 0.80f);
    c[ImGuiCol_SeparatorActive] = ImVec4(0.36f, 0.36f, 0.36f, 1.00f);

    c[ImGuiCol_Tab] = ImVec4(0.09f, 0.09f, 0.09f, 1.00f);
    c[ImGuiCol_TabHovered] = ImVec4(0.16f, 0.16f, 0.16f, 1.00f);
    c[ImGuiCol_TabSelected] = ImVec4(0.13f, 0.13f, 0.13f, 1.00f);
    c[ImGuiCol_TabDimmed] = ImVec4(0.07f, 0.07f, 0.07f, 1.00f);
    c[ImGuiCol_TabDimmedSelected] = ImVec4(0.11f, 0.11f, 0.11f, 1.00f);

    c[ImGuiCol_ResizeGrip] = ImVec4(0.28f, 0.28f, 0.28f, 0.35f);
    c[ImGuiCol_ResizeGripHovered] = ImVec4(0.40f, 0.40f, 0.40f, 0.70f);
    c[ImGuiCol_ResizeGripActive] = ImVec4(0.52f, 0.52f, 0.52f, 0.95f);
}

std::string_view ui::RenderMenu()
{
    static ui::MenuController controller;
    return controller.Render();
}
