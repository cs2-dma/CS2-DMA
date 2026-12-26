#pragma once

#include "app/UI/MenuShell/tab_page.h"

namespace ui::tabs
{
    class TargetTab final
    {
    public:
        static void CancelKeyCapture() noexcept;
        static void Render(MenuState& state, IStatusSink& statusSink);
    };
}
