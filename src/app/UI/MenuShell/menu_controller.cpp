#include "app/Core/build_info.h"
#include "app/UI/MenuShell/menu_controller.h"
#include "app/UI/MenuShell/menu_metrics.h"
#include "app/UI/MenuShell/version_notice.h"

#include "app/Config/config.h"
#include "app/Core/globals.h"
#include "app/Input/input_device.h"
#include "app/Localization/localization.h"
#include "app/UI/MenuShell/ui_icons.h"
#include "app/UI/MenuShell/ui_widgets.h"
#include "Features/Settings/UI/settings_tab.h"
#include "Features/ESP/UI/esp_tab.h"
#include "Features/Target/UI/target_tab.h"
#include "Features/Radar/UI/radar_tab.h"
#include "Features/WebRadar/UI/webradar_tab.h"
#include "Features/World/UI/world_tab.h"
#include "Features/World/grenade_helper.h"
#include "Features/ESP/esp.h"

#include <Windows.h>

#include <algorithm>
#include <array>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cctype>
#include <cstring>
#include <string>

#include <imgui.h>

namespace
{
    const char* GetStatusText(const esp::DmaHealthStats& stats)
    {
        if (stats.recovering)
            return "Recovering...";
        if (stats.consecutiveFailures > 0)
            return "Read failure";
        if (stats.consecutiveDegraded > 0)
            return "Degraded";
        switch (stats.gameStatus) {
        case esp::GameStatus::Ok:       return "OK";
        case esp::GameStatus::WaitCs2:  return "Wait cs2.exe";
        default:                        return "Unknown";
        }
    }

    ImVec4 GetStatusColor(const esp::DmaHealthStats& stats)
    {
        if (stats.recovering)
            return ImVec4(0.88f, 0.72f, 0.38f, 1.0f);
        if (stats.consecutiveFailures > 0)
            return ImVec4(0.95f, 0.38f, 0.36f, 1.0f);
        if (stats.consecutiveDegraded > 0)
            return ImVec4(0.88f, 0.72f, 0.38f, 1.0f);
        return stats.gameStatus == esp::GameStatus::Ok
            ? ImVec4(0.91f, 0.91f, 0.93f, 1.0f)
            : ImVec4(0.62f, 0.62f, 0.65f, 1.0f);
    }

    using Glyph = ui::icons::Outline;
    struct Page {
        const char* label;
        Glyph icon;
        void (*render)(ui::MenuState&, ui::IStatusSink&);
        ui::MenuState::SettingsPage section = ui::MenuState::SettingsPage::General;
    };
    constexpr Page pages[] = {
        {"ESP", Glyph::Focus, ui::tabs::EspTab::Render},
        {"Target", Glyph::Crosshair, ui::tabs::TargetTab::Render},
        {"Radar", Glyph::Radar, ui::tabs::RadarTab::Render},
        {"WEBRadar", Glyph::Globe, ui::tabs::WebRadarTab::Render},
        {"World", Glyph::Layers, ui::tabs::WorldTab::Render},
        {"General", Glyph::Sliders, ui::tabs::SettingsTab::Render},
        {"Profiles", Glyph::People, ui::tabs::SettingsTab::Render, ui::MenuState::SettingsPage::Profiles},
        {"Input Device", Glyph::Tools, ui::tabs::SettingsTab::Render, ui::MenuState::SettingsPage::Device}
    };
    static_assert(std::size(pages) == ui::metrics::kTabs.size());
    static_assert([] {
        for (size_t i = 0; i < std::size(pages); ++i) {
            const std::string_view label = pages[i].label;
            if (ui::metrics::kTabs[i] != (label == "General" ? "Settings" : label)) return false;
        }
        return true;
    }());
    constexpr ImU32 accent = IM_COL32(242,242,245,255);
    constexpr ImU32 dim = IM_COL32(154,154,158,255);
    constexpr ImU32 hairline = IM_COL32(255,255,255,16);

    void MenuText(ImDrawList* draw, ImVec2 p, const char* text, float size, ImU32 tint, bool bold = false)
    {
        auto* face = bold ? g::fontUiSemibold : g::fontDefault;
        draw->AddText(face ? face : ImGui::GetFont(), size, p, tint, text);
    }

    void Halo(ImDrawList* draw, ImVec2 center, ImVec2 size, ImU32 tint)
    {
        constexpr int n = 40;
        static const auto ring = [] {
            std::array<ImVec2, n> points{};
            for (int i = 0; i < n; ++i) {
                const float angle = i * (6.2831853f / n);
                points[i] = {std::cos(angle), std::sin(angle)};
            }
            return points;
        }();
        const auto uv = ImGui::GetFontTexUvWhitePixel();
        draw->PrimReserve(n * 3, n + 1);
        const auto start = draw->_VtxCurrentIdx;
        for (int i = 0; i < n; ++i) {
            draw->PrimWriteIdx(static_cast<ImDrawIdx>(start));
            draw->PrimWriteIdx(static_cast<ImDrawIdx>(start + 1 + i));
            draw->PrimWriteIdx(static_cast<ImDrawIdx>(start + 1 + (i+1)%n));
        }
        draw->PrimWriteVtx(center, uv, tint);
        for (const auto& point : ring) {
            draw->PrimWriteVtx({center.x + size.x * point.x, center.y + size.y * point.y},
                uv, tint & ~IM_COL32_A_MASK);
        }
    }

    void Atmosphere(ImDrawList* draw, ImVec2 p, ImVec2 size)
    {
        const double t = ui::theme::Motion() ? ImGui::GetTime() : 0.0;
        const float cx = p.x + size.x * 0.37f;
        const float cy = p.y + size.y * 0.48f;
        Halo(draw,{cx-104,cy-32},{size.x*0.36f, size.y*0.42f},IM_COL32(190,190,192,45));
        Halo(draw,{cx+130,cy+40},{size.x*0.35f, size.y*0.34f},IM_COL32(167,167,171,33));
        Halo(draw,{cx-171,cy+20},{104,208},IM_COL32(212,212,218,52));
        Halo(draw,{cx-111,cy+70},{86,147},IM_COL32(2,2,3,204));
        const float drift = static_cast<float>(std::fmod(0.54*t, 6.283185307179586));
        const float turn = static_cast<float>(std::fmod(0.12*t, 6.283185307179586));
        const float fall = static_cast<float>(std::fmod(t, 250.0)*0.004);
        for (int i = 1; i <= 42; ++i) {
            const float phase = 0.373f*i + (i%3+1)*fall;
            const float offset = (phase - std::floor(phase))*size.y;
            const float edge = (std::min)(offset, size.y-offset);
            if (edge <= 18.f) continue;
            const float opacity = (std::min)(1.f, (edge-18.f)/16.f);
            const float column = 0.618034f*i;
            const float x = p.x + 20 + (column-std::floor(column))*(size.x-40) + std::sin(drift+i)*5;
            const float y = p.y + offset;
            if (i%7 != 0) {
                draw->AddCircleFilled({x,y}, i%5 ? 1.2f : 1.8f,
                    i%4 ? IM_COL32(172,172,179,int(62*opacity)) : IM_COL32(220,220,225,int(85*opacity)), 8);
                continue;
            }
            const float r = 5.0f + (i%4);
            const ImU32 shade = IM_COL32(226,226,231,int(48*opacity));
            for (int ray=0;ray<3;++ray) {
                const float angle = ray * 1.04719755f + i + turn;
                const float dx = r*std::cos(angle), dy = r*std::sin(angle);
                draw->AddLine({x-dx,y-dy},{x+dx,y+dy},shade);
                for (float side : {-1.f,1.f}) {
                    const float u = side*dx, v = side*dy;
                    for (float j : {-0.23f,0.23f})
                        draw->AddLine({x+u*0.43f,y+v*0.43f},{x+u*0.72f+j*v,y+v*0.72f-j*u},shade);
                }
            }
        }
    }

    bool Hotspot(const char* id, ImVec2 p, ImVec2 size, float& amount)
    {
        ImGui::SetCursorScreenPos(p);
        const bool clicked = ImGui::InvisibleButton(id, size, ImGuiButtonFlags_EnableNav);
        const bool over = ImGui::IsItemHovered();
        if (over) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        ImGui::PushID(id);
        amount = ui::widgets::AnimateFloat(ImGui::GetID("##over"), over ? 1.f : 0.f, 24);
        ImGui::PopID();
        return clicked;
    }

    void Chevron(ImDrawList* draw, float x, float y, float open, ImU32 color)
    {
        const float h = 1.65f - open*3.3f;
        draw->AddLine({x-3.5f,y-h},{x,y+h},color,1.3f);
        draw->AddLine({x,y+h},{x+3.5f,y-h},color,1.3f);
    }

    constexpr float kRailWidth = 80.f;
    constexpr float kParentX = 39.f;

    struct BranchAnchor {
        int group = 0;
        int row = 0;
        float parentY = 0;
        float stride = 0;
        float clipBottom = 0;
    };
    using BranchAnchors = std::array<BranchAnchor, std::size(pages)>;

    void DrawBranch(ImDrawList* draw, float left, const BranchAnchor& anchor, float position, bool entering)
    {
        const float x = std::floor(left + kParentX) + 0.5f;
        const float top = std::floor(anchor.parentY) + 12.5f;
        const float height = anchor.stride * position - 12.f;
        if (height <= 0.f || anchor.clipBottom <= top)
            return;

        const float remaining = (anchor.row-position)*anchor.stride;
        const float extension = entering ? std::clamp(1.f-remaining/14.f,0.f,1.f) : 1.f;
        const float radius = 8.f * extension;
        const float y = top + height;
        const auto ink = ImGui::GetColorU32(dim,0.62f * (std::min)(height/8.f,1.f));
        draw->PushClipRect({x-2,top-1},{x+16,anchor.clipBottom},true);
        draw->PathLineTo({x,top});
        draw->PathLineTo({x,y-radius});
        if (extension > 0.f) {
            draw->PathBezierCubicCurveTo({x,y-radius*0.448f},{x+radius*0.448f,y},{x+radius,y},8);
            draw->PathLineTo({x+13.f*extension,y});
        }
        draw->PathStroke(ink,1.4f);
        draw->PopClipRect();
    }

    BranchAnchors Sidebar(ImVec2 p, ImVec2 size, bool rail, bool& collapsed, bool& visuals,
        bool& features, int& selected, const esp::DmaHealthStats& stats)
    {
        BranchAnchors anchors{};
        auto* draw = ImGui::GetWindowDrawList();
        const float right = p.x + size.x;
        const float bottom = p.y + size.y;
        const float middle = p.x + size.x*0.5f;
        const bool tiny = size.y < 510;
        const float header = tiny ? 52.f : 88.f;
        const float footer = tiny ? 46.f : 86.f;
        const bool compact = size.x < 232.f;
        const float logoX = rail ? middle : p.x + (compact ? 36.f : 42.f);
        const float logoY = p.y + header*0.5f;
        const float radius = tiny ? 15.f : 21.f;
        draw->AddRectFilled(p,{right,bottom},IM_COL32(5,5,6,200),28,ImDrawFlags_RoundCornersLeft);
        draw->AddLine({right,p.y},{right,bottom},hairline);
        draw->AddLine({p.x,p.y+header},{right,p.y+header},hairline);
        draw->AddLine({p.x,bottom-footer},{right,bottom-footer},hairline);
        ImFontAtlasRect logo{};
        auto* atlas = ImGui::GetIO().Fonts;
        if (g::fontState.menuLogoRect >= 0 && atlas->GetCustomRect(g::fontState.menuLogoRect, &logo)) {
            draw->AddImageRounded(atlas->TexRef,{logoX-radius,logoY-radius},{logoX+radius,logoY+radius},
                logo.uv0, logo.uv1, IM_COL32_WHITE, radius*0.5f);
        } else {
            MenuText(draw,{logoX-11,logoY-11},">_",20,IM_COL32_WHITE,true);
        }
        float hover = 0;
        const float buttonLeft = rail ? p.x+6 : right-(compact ? 36.f : 46.f);
        if (!rail) {
            constexpr char brand[] = "KevqDMA";
            const char* tag = app::build_info::VersionTag().c_str();
            ImFont* font = g::fontUiSemibold ? g::fontUiSemibold : ImGui::GetFont();
            const float brandX = logoX + (compact ? 30.f : 35.f);
            const float brandSize = compact ? 18.f : 20.f;
            const float tagSize = compact ? 14.f : 15.f;
            const float tagX = brandX + font->CalcTextSizeA(brandSize,FLT_MAX,0,brand).x + (compact ? 7.f : 10.f);
            const float tagWidth = font->CalcTextSizeA(tagSize,FLT_MAX,0,tag).x;
            const bool overVersion = ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect(
                {tagX-2,logoY-10},{(std::min)(tagX+tagWidth+2,buttonLeft),logoY+10});
            draw->PushClipRect({brandX,p.y},{buttonLeft,p.y+header},true);
            MenuText(draw,{brandX,logoY-brandSize*0.5f},brand,brandSize,IM_COL32_WHITE,true);
            MenuText(draw,{tagX,logoY-tagSize*0.5f+1},tag,tagSize,overVersion ? accent : dim,true);
            draw->PopClipRect();
            if (overVersion) ImGui::SetTooltip("%s",app::build_info::RuntimeTitle().c_str());
        }
        if (Hotspot("##brand",{buttonLeft,logoY-23},{right-6-buttonLeft,46},hover))
            collapsed = !collapsed;
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s",app::build_info::RuntimeTitle().c_str());
        if (!rail) {
            const ImU32 c = hover > 0.2f ? IM_COL32_WHITE : dim;
            const float foldX = (buttonLeft+right-6)*0.5f;
            Chevron(draw,foldX,logoY-4,1,c);
            Chevron(draw,foldX,logoY+4,0,c);
        }

        const float stride = (std::min)(40.0f, (size.y-header-footer-20)/(rail?8.f:10.f));
        const float height = (std::max)(18.f, stride-4);
        const float margin = rail ? 12.f : 16.f;
        float y = p.y + header + (tiny ? 8.f : 12.f);
        const auto entry = [&](int id, const char* name, Glyph icon, bool nested, bool* expanded = nullptr) {
            const bool current = !expanded && selected==id;
            const bool parentActive = (id==8 && (selected==0 || selected==2 || selected==4)) ||
                (id==9 && (selected==1 || selected==3));
            ImGui::PushID(id);
            const bool hit = Hotspot("##page",{p.x+margin,y},{size.x-2*margin,height},hover);
            const float selectedAmount = ui::widgets::AnimateFloat(ImGui::GetID("##chosen"),current?1.f:0.f,24);
            const float cy = y + height*0.5f;
            const float opacity = (std::max)(selectedAmount,hover*0.5f);
            if (opacity>0.001f) {
                const ImVec2 a{p.x+margin,y}, b{right-margin,y+height};
                draw->AddRectFilled(a,b,IM_COL32(255,255,255,int(opacity*20)),11);
                draw->AddRect(a,b,IM_COL32(255,255,255,int(opacity*20)),11);
            }
            if (current && (!nested || rail)) {
                auto* store = ImGui::GetStateStorage();
                constexpr ImGuiID railY = 0xA93AB46Bu;
                const float dest = cy-p.y;
                const float prior = store->GetFloat(railY,dest);
                const float delta = ImGui::GetIO().DeltaTime;
                const float next = ui::theme::Motion() && std::abs(dest-prior) < size.y*0.8f
                    ? std::lerp(prior,dest,1.0f-std::exp(-29.f*delta)) : dest;
                store->SetFloat(railY,next);
                draw->AddRectFilled({p.x+margin,p.y+next-10},{p.x+margin+3,p.y+next+10},accent,2);
            }
            const auto color = current || parentActive || hover>0.45f ? IM_COL32_WHITE :
                (nested ? IM_COL32(153,153,157,255) : IM_COL32(185,185,189,255));
            if (rail || !nested)
                ui::icons::DrawOutline(draw,icon,{rail ? middle : p.x+kParentX,cy},17,color,
                    ui::theme::Motion() && icon==Glyph::Sliders ? 0.16f*hover : 0);
            if (!rail)
                MenuText(draw,{p.x+60,cy-9},app::localization::Get(name),17,color,current || parentActive);
            else if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s",app::localization::Get(name));
            if (expanded) {
                if (hit) *expanded = !*expanded;
                Chevron(draw,right-35,cy,ui::widgets::AnimateFloat(ImGui::GetID("##fold"),*expanded?1.f:0.f,20),dim);
            } else if (hit)
                selected = id;
            ImGui::PopID();
            y += stride;
        };
        const auto page = [&](int i, bool nested=false) {entry(i,pages[i].label,pages[i].icon,nested);};
        page(5);
        page(6);
        const auto group = [&](int id, const char* name, Glyph icon, bool& open,
                               std::initializer_list<int> children) {
            if (rail) {
                for (int child : children) page(child,true);
                return;
            }
            const float parentY = y + height*0.5f;
            entry(id,name,icon,false,&open);
            ImGui::PushID(id);
            const float reveal = ui::widgets::AnimateFloat(ImGui::GetID("##height"),open ? 1.f : 0.f,27);
            ImGui::PopID();
            if (reveal <= 0) return;
            const float start = y;
            const float end = start + stride*static_cast<float>(children.size())*reveal;
            ImGui::PushClipRect({p.x,start-2},{right,end},true);
            int row = 0;
            for (int child : children) {
                anchors[child] = {id,++row,parentY,stride,end};
                page(child,true);
            }
            ImGui::PopClipRect();
            y = end;
        };
        group(8,"Visuals",Glyph::Eye,visuals,{0,2,4});
        group(9,"Features",Glyph::Layers,features,{3,1});
        page(7);
        const auto tint = GetStatusColor(stats);
        const float footerY = bottom - (tiny ? 24.f : 43.f);
        const float half = tiny ? 18.f : 30.f;
        if (Hotspot("##active_profile",{p.x+11,footerY-half},{size.x-22,half*2},hover))
            selected = 6;
        const ImVec2 user{rail ? middle : p.x+43,footerY};
        draw->AddRectFilled({p.x+11,footerY-half},{right-11,footerY+half},
            IM_COL32(255,255,255,11+int(13*hover)),16);
        draw->AddRect({p.x+11,footerY-half},{right-11,footerY+half},hairline,16);
        if (!rail) draw->AddCircleFilled(user,21,IM_COL32(255,255,255,21));
        draw->AddCircleFilled({user.x,user.y-4},3.5f,IM_COL32_WHITE);
        draw->AddRectFilled({user.x-6,user.y+1},{user.x+6,user.y+6},IM_COL32_WHITE,3,ImDrawFlags_RoundCornersTop);
        draw->AddCircleFilled({user.x+12,user.y+12},4,ImGui::GetColorU32(tint));
        if (!rail) {
            const auto active = config::GetActiveProfile();
            draw->PushClipRect({user.x+31,footerY-21},{right-50,footerY+21},true);
            MenuText(draw,{user.x+31,footerY-17},active.c_str(),16,IM_COL32_WHITE,true);
            MenuText(draw,{user.x+31,footerY+3},app::localization::Get("Active Profile"),13,dim);
            draw->PopClipRect();
            ui::icons::DrawOutline(draw,Glyph::Settings,{right-35,footerY},17,dim,
                ui::theme::Motion() ? hover*0.55f : 0);
        }
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s   %s %u   %s %u",app::localization::Get(GetStatusText(stats)),app::localization::Get("Failures"),
                static_cast<unsigned>(stats.consecutiveFailures),app::localization::Get("Degraded"),
                static_cast<unsigned>(stats.consecutiveDegraded));
        return anchors;
    }

    bool PageHeader(ImVec2 origin, float width, int& page, std::array<char,96>& query)
    {
        auto* draw = ImGui::GetWindowDrawList();
        const float y = origin.y+41;
        const float right = origin.x+width;
        MenuText(draw,{origin.x,y-17},app::localization::Get(pages[page].label),30,IM_COL32_WHITE,true);
        float hover = 0;
        const bool close = Hotspot("##close_window",{right-32,y-17},{32,34},hover);
        const ImU32 c = hover > 0.15f ? IM_COL32_WHITE : dim;
        draw->AddLine({right-21,y-5},{right-11,y+5},c,1.5f);
        draw->AddLine({right-21,y+5},{right-11,y-5},c,1.5f);
        const ImVec2 a{right-74,y-18}, b{right-38,y+18};
        const bool search = Hotspot("##search",a,{36,36},hover);
        draw->AddRectFilled(a,b,IM_COL32(255,255,255,int(hover*15)),13);
        draw->AddRect(a,b,IM_COL32(255,255,255,20+int(hover*40)),13);
        draw->AddCircle({right-58,y-1},5.6f,dim,18,1.45f);
        draw->AddLine({right-54,y+3},{right-50,y+7},dim,1.45f);
        if (search) {
            query.fill(0);
            ImGui::OpenPopup("##pages");
        }
        ImGui::SetNextWindowPos({right,y+22}, ImGuiCond_Appearing, {1,0});
        ImGui::SetNextWindowSize({(std::min)(width,282.0f),0});
        if (ImGui::BeginPopup("##pages")) {
            if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
            ImGui::SetNextItemWidth(-1);
            const bool enter = ImGui::InputTextWithHint("##query",app::localization::Get("Search pages"),
                query.data(),query.size(),ImGuiInputTextFlags_EnterReturnsTrue);
            int hits = 0;
            for (int i : {5,6,0,2,4,3,1,7}) {
                const char* translated = app::localization::Get(pages[i].label);
                const auto match = [&](std::string_view s) {
                    std::string_view term(query.data());
                    return term.empty() || std::search(s.begin(),s.end(),term.begin(),term.end(),
                        [](unsigned char l,unsigned char r){return std::tolower(l)==std::tolower(r);}) != s.end();
                };
                if (!match(translated) && !match(pages[i].label)) continue;
                if (ImGui::Selectable(translated, page==i) || (enter && hits==0)) {
                    page = i;
                    ImGui::CloseCurrentPopup();
                }
                ++hits;
            }
            if (!hits) ImGui::TextDisabled("%s",app::localization::Get("No matches"));
            ImGui::EndPopup();
        }
        return close;
    }

    void RenderStatusToast(const ui::MenuState& state)
    {
        const float now = static_cast<float>(ImGui::GetTime());
        if (state.statusText.empty() || now > state.statusUntil)
            return;

        const float fadeIn = std::clamp((now - state.statusShownAt) / 0.16f, 0.0f, 1.0f);
        const float fadeOut = std::clamp((state.statusUntil - now) / 0.22f, 0.0f, 1.0f);
        const float alpha = ui::theme::Motion() ? (std::min)(fadeIn, fadeOut) : 1.0f;
        if (alpha <= 0.0f)
            return;

        ImDrawList* drawList = ImGui::GetForegroundDrawList();
        const ImVec2 padding(12.0f, 9.0f);
        const float accentWidth = 26.0f;
        const ImVec2 windowPos = ImGui::GetWindowPos();
        const ImVec2 windowSize = ImGui::GetWindowSize();
        const float maxBoxWidth = std::max(120.0f, windowSize.x - 36.0f);
        const float maxTextWidth = std::max(
            60.0f,
            maxBoxWidth - padding.x * 2.0f - accentWidth);
        const ImVec2 textSize = ImGui::CalcTextSize(
            state.statusText.c_str(),
            nullptr,
            false,
            maxTextWidth);
        const ImVec2 boxSize(
            std::min(maxBoxWidth, textSize.x + padding.x * 2.0f + accentWidth),
            textSize.y + padding.y * 2.0f);
        const ImVec2 boxMin(
            windowPos.x + windowSize.x - boxSize.x - 18.0f,
            windowPos.y + (windowSize.y - boxSize.y - 18 + 9 * (1-alpha)));
        const ImVec2 boxMax(boxMin.x + boxSize.x, boxMin.y + boxSize.y);

        const ImU32 bgColor = ImGui::GetColorU32(ImVec4(0.08f, 0.08f, 0.09f, 0.92f * alpha));
        const ImU32 borderColor = ImGui::GetColorU32(ImVec4(0.25f, 0.25f, 0.27f, 0.95f * alpha));
        const ImU32 accentColor = ImGui::GetColorU32(ImVec4(0.91f, 0.91f, 0.94f, 0.95f * alpha));
        const ImU32 textColor = ImGui::GetColorU32(ImVec4(0.94f, 0.94f, 0.95f, 0.98f * alpha));
        const ImU32 shadowColor = ImGui::GetColorU32(ImVec4(0.0f, 0.0f, 0.0f, 0.18f * alpha));

        drawList->AddRectFilled(
            ImVec2(boxMin.x + 1.0f, boxMin.y + 2.0f),
            ImVec2(boxMax.x + 1.0f, boxMax.y + 2.0f),
            shadowColor,
            10.0f);
        drawList->AddRectFilled(boxMin, boxMax, bgColor, 10.0f);
        drawList->AddRect(boxMin, boxMax, borderColor, 10.0f, 1.0f, 0);
        ui::icons::DrawOutline(drawList, ui::icons::Outline::Info,
                {boxMin.x+20, boxMin.y + boxSize.y*0.5f}, 18, accentColor);
        drawList->AddText(
            nullptr,
            0.0f,
            ImVec2(boxMin.x + padding.x + accentWidth, boxMin.y + padding.y),
            textColor,
            state.statusText.c_str(),
            nullptr,
            maxTextWidth);
    }
}

float ui::MenuController::AnimateBranch(int group, int row)
{
    if (!group) {
        branch_ = {};
        return 0.f;
    }
    const double now = ImGui::GetTime();
    if (branch_.group != group || branch_.target != row) {
        branch_.from = branch_.group == group ? branch_.position : 0.f;
        branch_.since = now;
        branch_.group = group;
        branch_.target = row;
    }
    const float target = static_cast<float>(row);
    if (!theme::Motion() || branch_.from == target || now-branch_.since >= 0.20) {
        branch_.position = branch_.from = target;
        return target;
    }
    const float t = std::clamp(static_cast<float>((now-branch_.since)/0.20),0.f,1.f);
    const float ease = 1.f - (1.f-t)*(1.f-t)*(1.f-t);
    branch_.position = std::lerp(branch_.from,target,ease);
    return branch_.position;
}

std::string_view ui::MenuController::Render()
{
    if (!g::menuOpen) {
        state_.CancelControlCapture();
        tabs::TargetTab::CancelKeyCapture();
        return {};
    }

    const theme::Scope appearance(g::uiSettings.menuMotion);

    static const std::string menuTitle = app::build_info::RuntimeTitle() + "###main_menu";
    const ImVec2 displaySize = ImGui::GetIO().DisplaySize;
    if (displaySize.x > 0.0f && displaySize.y > 0.0f) {
        const bool resized = displaySize.x != displayWidth_ || displaySize.y != displayHeight_;
        displayWidth_ = displaySize.x;
        displayHeight_ = displaySize.y;
        const ImVec2 maximum(std::min(1220.0f, displaySize.x), std::min(900.0f, displaySize.y));
        ImGui::SetNextWindowSize(ImVec2(1000, 700), ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowSizeConstraints(
            ImVec2(std::min(640.0f, maximum.x), std::min(520.0f, maximum.y)), maximum);
        const ImVec2 centeredPos(displaySize.x * 0.5f, displaySize.y * 0.5f);
        ImGui::SetNextWindowPos(
            centeredPos,
            resized ? ImGuiCond_Always : ImGuiCond_Appearing,
            ImVec2(0.5f, 0.5f));
    }
    bool menuOpenLocal = g::menuOpen.load(std::memory_order_relaxed);
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoTitleBar |
        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;
    if (!ImGui::Begin(menuTitle.c_str(), &menuOpenLocal, flags)) {
        state_.CancelControlCapture();
        tabs::TargetTab::CancelKeyCapture();
        g::menuOpen.store(menuOpenLocal, std::memory_order_relaxed);
        ImGui::End();
        return {};
    }
    g::menuOpen.store(menuOpenLocal, std::memory_order_relaxed);

    if (displaySize.x > 0.0f && displaySize.y > 0.0f) {
        const ImVec2 windowPos = ImGui::GetWindowPos();
        const ImVec2 windowSize = ImGui::GetWindowSize();
        const bool offscreenHorizontally =
            (windowPos.x + windowSize.x) < 24.0f || windowPos.x > (displaySize.x - 24.0f);
        const bool offscreenVertically =
            (windowPos.y + windowSize.y) < 24.0f || windowPos.y > (displaySize.y - 24.0f);
        if (offscreenHorizontally || offscreenVertically) {
            ImGui::SetWindowPos(ImVec2(
                (displaySize.x - windowSize.x) * 0.5f,
                (displaySize.y - windowSize.y) * 0.5f));
        }
    }

    const auto p = ImGui::GetWindowPos();
    const auto size = ImGui::GetWindowSize();
    const bool rail = collapsed_ || size.x < 855 || size.y < 568;
    const float sidebar = rail ? kRailWidth : std::floor(size.x * 0.236f);
    const float padding = rail ? 14.f : 28.f;
    const float width = (std::max)(80.f, size.x - sidebar - padding*2);
    const ImVec2 origin{p.x+sidebar+padding,p.y};
    auto* draw = ImGui::GetWindowDrawList();
    draw->PushClipRect(p,{p.x+size.x,p.y+size.y},false);
    Atmosphere(draw,p,size);
    const int previous = current_;
    const auto anchors = Sidebar(p,{sidebar,size.y},rail,collapsed_,visuals_,features_,current_,esp::GetDmaHealthStats());
    if (PageHeader(origin,width,current_,search_)) {
        menuOpenLocal = false;
        g::menuOpen.store(false, std::memory_order_relaxed);
    }
    const auto& anchor = anchors[current_];
    const float position = AnimateBranch(anchor.group,anchor.row);
    DrawBranch(draw,p.x,anchor,position,branch_.from == 0.f);
    draw->PopClipRect();
    if (current_ != previous) {
        if (current_ == 0 || current_ == 2 || current_ == 4) visuals_=true;
        if (current_ == 1 || current_ == 3) features_=true;
        switched_ = ImGui::GetTime();
    }
    const float elapsed = static_cast<float>(ImGui::GetTime()-switched_);
    const float ease = theme::Motion() ? std::pow((std::max)(0.f,1.f-elapsed/0.16f),3.f) : 0.f;
    const float top = size.y < 480 ? 62.f : 72.f;
    ImGui::SetCursorScreenPos({origin.x,origin.y+top+ease*5.f});
    ImGui::PushID(current_);
    ImGui::PushFont(g::fontUiSemibold ? g::fontUiSemibold : ImGui::GetFont(), 17.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha,ImGui::GetStyle().Alpha * (1.f-0.36f*ease));
    const auto& tab = pages[current_];
    const auto renderedTab = metrics::kTabs[current_];
    state_.settingsPage = tab.section;
    if (renderedTab == "Settings" && menuOpenLocal) {
        HandleMenuKeyCapture();
        HandleOverlayKeyCapture();
    } else {
        state_.CancelControlCapture();
    }
    if (ImGui::BeginChild("##content",{width,(std::max)(1.f,size.y-top-padding-5)},0,
            ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
        ui::RenderVersionNotice(app::updates::GetStatus(), false);
        tab.render(state_,*this);
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopFont();
    ImGui::PopID();
    if (renderedTab != "Target") tabs::TargetTab::CancelKeyCapture();

    world::grenade_helper::RenderPopups(*this);

    RenderStatusToast(state_);

    ImGui::End();
    return renderedTab;
}

void ui::MenuController::SetStatus(const std::string& text)
{
    state_.statusText = app::localization::GetCopy(text);
    state_.statusShownAt = static_cast<float>(ImGui::GetTime());
    state_.statusUntil = static_cast<float>(ImGui::GetTime()) + 2.5f;
}

namespace
{
    bool IsForbiddenCaptureVk(int vk)
    {
        switch (vk) {
        case VK_LBUTTON:
        case VK_RBUTTON:
        case VK_MBUTTON:
        case VK_XBUTTON1:
        case VK_XBUTTON2:
        case VK_LWIN:
        case VK_RWIN:
        case VK_SHIFT:
        case VK_CONTROL:
        case VK_MENU:
        case VK_LSHIFT:
        case VK_RSHIFT:
        case VK_LCONTROL:
        case VK_RCONTROL:
        case VK_LMENU:
        case VK_RMENU:
        case VK_END:
        case VK_CANCEL:
        case VK_PACKET:
        case VK_PROCESSKEY:
        case VK_KANA:
#if VK_HANGUL != VK_KANA
        case VK_HANGUL:
#endif
        case VK_JUNJA:
        case VK_FINAL:
        case VK_HANJA:
#if VK_KANJI != VK_HANJA
        case VK_KANJI:
#endif
        case VK_CONVERT:
        case VK_NONCONVERT:
        case VK_ACCEPT:
        case VK_MODECHANGE:
        case VK_APPS:
        case VK_SLEEP:
        case VK_NUMLOCK:
        case VK_SCROLL:
            return true;
        default:
            break;
        }
        if (vk >= 0xE0)
            return true;
        return false;
    }
    bool HandleControlKeyCapture(
        bool& waiting,
        bool& armed,
        app::input::KeyCaptureState& capture,
        int& targetKey)
    {
        if (!waiting) {
            armed = false;
            return false;
        }
        const auto snapshot = app::input::ReadControlKeySnapshot();
        if (!armed) {
            capture.Begin(snapshot);
            armed = true;
            return false;
        }
        const int vk = capture.Observe(snapshot);
        if (vk <= 0 || IsForbiddenCaptureVk(vk))
            return false;
        targetKey = vk;
        waiting = false;
        armed = false;
        return true;
    }
}

void ui::MenuController::HandleMenuKeyCapture()
{
    if (HandleControlKeyCapture(
            state_.waitingForMenuKey,
            state_.menuKeyCaptureArmed,
            state_.menuKeyCapture,
            g::menuToggleKey)) {
        SetStatus("Menu key updated.");
    }
}

void ui::MenuController::HandleOverlayKeyCapture()
{
    if (HandleControlKeyCapture(
            state_.waitingForOverlayKey,
            state_.overlayKeyCaptureArmed,
            state_.overlayKeyCapture,
            g::overlayToggleKey)) {
        SetStatus("Overlay key updated.");
    }
}
