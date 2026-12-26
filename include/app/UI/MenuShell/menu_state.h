#pragma once

#include "app/Config/profile_name_utils.h"
#include "app/Input/input_device_policy.h"

#include <string>
#include <vector>

namespace ui {
struct MenuState {
    enum class SettingsPage { General, Profiles, Device };
    SettingsPage settingsPage = SettingsPage::General;
    bool debugOpen = false;
    char profileName[app::profile_name::kMaxProfileNameLength + 1] = "default";

    std::string profileSource;
    bool editingProfileName = false;
    std::vector<std::string> profileChoices;
    bool waitingForMenuKey = false;
    bool waitingForOverlayKey = false;
    bool menuKeyCaptureArmed = false;
    bool overlayKeyCaptureArmed = false;

    app::input::KeyCaptureState menuKeyCapture;
    app::input::KeyCaptureState overlayKeyCapture;

    void CancelControlCapture() noexcept
    {
        waitingForMenuKey = waitingForOverlayKey = false;
        menuKeyCaptureArmed = overlayKeyCaptureArmed = false;
    }

    std::string statusText;
    float statusShownAt = 0.0f;
    float statusUntil = 0.0f;
};
}
