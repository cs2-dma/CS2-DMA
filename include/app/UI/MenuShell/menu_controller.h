#pragma once

#include "app/UI/MenuShell/menu_state.h"
#include "app/UI/MenuShell/tab_page.h"
#include <array>

#include <string_view>

namespace ui {
class MenuController final : public IStatusSink {
public:
    std::string_view Render();
    void SetStatus(const std::string& text) override;

private:
    void HandleMenuKeyCapture();
    void HandleOverlayKeyCapture();
    float AnimateBranch(int group, int row);

    MenuState state_;
    int current_ = 5;
    bool collapsed_ = false;
    bool visuals_ = true;
    bool features_ = true;
    struct {
        int group = 0;
        int target = 0;
        float from = 0;
        float position = 0;
        double since = 0;
    } branch_;
    std::array<char, 96> search_{};
    double switched_ = -1.0;
    float displayWidth_ = 0.0f;
    float displayHeight_ = 0.0f;
};
}
