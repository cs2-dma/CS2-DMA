#pragma once

#include "app/UI/MenuShell/tab_page.h"

namespace ui::tabs {
class SettingsTab final {
public:
    static void Render(MenuState& state, IStatusSink& statusSink);
};
}
