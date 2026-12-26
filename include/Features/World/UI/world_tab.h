#pragma once

#include "app/UI/MenuShell/tab_page.h"

namespace ui::tabs {
class WorldTab final {
public:
    static void Render(MenuState& state, IStatusSink& statusSink);
};
}
