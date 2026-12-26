#pragma once

#include <string>

namespace ui {
struct MenuState;

class IStatusSink {
public:
    virtual ~IStatusSink() = default;
    virtual void SetStatus(const std::string& text) = 0;
};
}
