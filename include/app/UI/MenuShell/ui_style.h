#pragma once

#include <string_view>

namespace ui {
    namespace theme {
        inline thread_local bool inMenu = false;
        inline thread_local bool motion = true;
        inline bool InMenu() noexcept { return inMenu; }
        inline bool Motion() noexcept { return motion; }

        class Scope final {
            const bool oldScope_ = inMenu;
            const bool oldMotion_ = motion;
            int colors_ = 0;
            int vars_ = 0;
        public:
            explicit Scope(bool useMotion);
            ~Scope();
            Scope(const Scope&) = delete;
            Scope& operator=(const Scope&) = delete;
        };
    }
    
    void ApplyStyle();

    
    std::string_view RenderMenu();
}
