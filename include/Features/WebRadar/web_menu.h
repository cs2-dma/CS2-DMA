#pragma once

#include <string>
#include <string_view>

namespace webradar::menu {
    struct Reply {
        int status;
        std::string body;
    };

    enum class AccessMode { Off, Approval, Code };
    struct AccessStatus {
        AccessMode mode;
        std::string code;
        std::string challenge;
        size_t trusted;
    };
    AccessStatus Access();
    bool SetAccess(AccessMode mode);
    bool Decide(std::string_view challenge, bool approve);
    void Sync();
    void Reset();
    Reply Request(bool loopback, std::string_view code, std::string_view action, std::string_view browser = {});
}
