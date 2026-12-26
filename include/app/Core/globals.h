#pragma once
#include <atomic>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>
#include <mutex>

#include "app/Core/app_state.h"

namespace g {
    inline app::display::Viewport gameViewport;
    inline std::recursive_mutex settingsMutex;
    using DisplaySettings = app::state::DisplaySettings;
    using RuntimeState = app::state::RuntimeState;
    using EspSettings = app::state::EspSettings;
    using TargetSettings = app::state::TargetSettings;
    using RadarSettings = app::state::RadarSettings;
    using WebRadarSettings = app::state::WebRadarSettings;
    using WebRadarRemoteSettings = app::state::WebRadarRemoteSettings;
    using UiSettings = app::state::UiSettings;
    using FontState = app::state::FontState;
    using AppState = app::state::AppState;

    inline AppState& state = app::state::globalState;
    inline DisplaySettings& displaySettings = state.display;
    inline RuntimeState& runtimeState = state.runtime;
    inline EspSettings& espSettings = state.esp;
    inline TargetSettings& targetSettings = state.target;
    inline RadarSettings& radarSettings = state.radar;
    inline WebRadarSettings& webRadarSettings = state.webRadar;
    inline WebRadarRemoteSettings& webRadarRemoteSettings = state.webRadarRemote;
    inline UiSettings& uiSettings = state.ui;
    inline FontState& fontState = state.fonts;

    inline int& screenWidth = displaySettings.width;
    inline int& screenHeight = displaySettings.height;

    inline std::atomic<uintptr_t>& clientBase = runtimeState.clientBase;
    inline std::atomic<uintptr_t>& engine2Base = runtimeState.engine2Base;
    inline std::atomic<bool>& running = runtimeState.running;
    inline std::atomic<bool>& menuOpen = runtimeState.menuOpen;
    inline std::atomic<uint64_t>& targetKeyCaptureUntilMs = runtimeState.targetKeyCaptureUntilMs;

    inline bool& espEnabled = espSettings.enabled;
    inline bool& espBox = espSettings.box;
    inline bool& espHealth = espSettings.health;
    inline bool& espHealthText = espSettings.healthText;
    inline bool& espArmor = espSettings.armor;
    inline bool& espArmorText = espSettings.armorText;
    inline bool& espName = espSettings.name;
    inline bool& espWeapon = espSettings.weapon;
    inline bool& espWeaponText = espSettings.weaponText;
    inline float& espWeaponTextSize = espSettings.weaponTextSize;
    inline auto& espWeaponTextColor = espSettings.weaponTextColor;
    inline bool& espWeaponIcon = espSettings.weaponIcon;
    inline bool& espWeaponIconNoKnife = espSettings.weaponIconNoKnife;
    inline float& espWeaponIconSize = espSettings.weaponIconSize;
    inline auto& espWeaponIconColor = espSettings.weaponIconColor;
    inline bool& espWeaponAmmo = espSettings.weaponAmmo;
    inline float& espWeaponAmmoSize = espSettings.weaponAmmoSize;
    inline auto& espWeaponAmmoColor = espSettings.weaponAmmoColor;
    inline bool& espDistance = espSettings.distance;
    inline bool& espFlagBlind = espSettings.flagBlind;
    inline auto& espFlagBlindColor = espSettings.flagBlindColor;
    inline float& espFlagBlindSize = espSettings.flagBlindSize;
    inline bool& espFlagScoped = espSettings.flagScoped;
    inline auto& espFlagScopedColor = espSettings.flagScopedColor;
    inline float& espFlagScopedSize = espSettings.flagScopedSize;
    inline bool& espFlagDefusing = espSettings.flagDefusing;
    inline auto& espFlagDefusingColor = espSettings.flagDefusingColor;
    inline float& espFlagDefusingSize = espSettings.flagDefusingSize;
    inline bool& espFlagKit = espSettings.flagKit;
    inline auto& espFlagKitColor = espSettings.flagKitColor;
    inline float& espFlagKitSize = espSettings.flagKitSize;
    inline bool& espFlagMoney = espSettings.flagMoney;
    inline auto& espFlagMoneyColor = espSettings.flagMoneyColor;
    inline float& espFlagMoneySize = espSettings.flagMoneySize;
    inline float& espDistanceSize = espSettings.distanceSize;
    inline bool& espSkeleton = espSettings.skeleton;
    inline bool& espSkeletonDots = espSettings.skeletonDots;
    inline bool& espSkeletonHeadCircle = espSettings.skeletonHeadCircle;
    inline float& espSkeletonHeadScale = espSettings.skeletonHeadScale;
    inline bool& espSnaplines = espSettings.snaplines;
    inline bool& espSnaplineFromTop = espSettings.snaplineFromTop;
    inline bool& espVisibilityColoring = espSettings.visibilityColoring;
    inline bool& espShowTeammates = espSettings.showTeammates;
    inline bool& espOffscreenArrows = espSettings.offscreenArrows;
    inline bool& espFlags = espSettings.flags;
    inline bool& espItem = espSettings.item;
    inline bool& espItemText = espSettings.itemText;
    inline bool& espItemIcon = espSettings.itemIcon;
    inline bool& espItemHighlight = espSettings.itemHighlight;
    inline bool& espWorld = espSettings.world;
    inline bool& espWorldProjectiles = espSettings.worldProjectiles;
    inline bool& espWorldSmokeTimer = espSettings.worldSmokeTimer;
    inline bool& espWorldInfernoTimer = espSettings.worldInfernoTimer;
    inline bool& espWorldDecoyTimer = espSettings.worldDecoyTimer;
    inline bool& espWorldExplosiveTimer = espSettings.worldExplosiveTimer;
    inline bool& grenadeHelperEnabled = espSettings.grenadeHelperEnabled;
    inline bool& grenadeHelperVisible = espSettings.grenadeHelperVisible;
    inline bool& grenadeHelperSmoke = espSettings.grenadeHelperSmoke;
    inline bool& grenadeHelperMolotov = espSettings.grenadeHelperMolotov;
    inline bool& grenadeHelperHe = espSettings.grenadeHelperHe;
    inline bool& grenadeHelperFlash = espSettings.grenadeHelperFlash;
    inline int& grenadeHelperToggleKey = espSettings.grenadeHelperToggleKey;
    inline int& grenadeHelperAddKey = espSettings.grenadeHelperAddKey;
    inline int& grenadeHelperDeleteKey = espSettings.grenadeHelperDeleteKey;
    inline float& grenadeHelperRadius = espSettings.grenadeHelperRadius;
    inline float& grenadeHelperThickness = espSettings.grenadeHelperThickness;
    inline float& grenadeHelperTextSize = espSettings.grenadeHelperTextSize;
    inline float& grenadeHelperMaxDistance = espSettings.grenadeHelperMaxDistance;
    inline auto& grenadeHelperCircleColor = espSettings.grenadeHelperCircleColor;
    inline auto& grenadeHelperActiveColor = espSettings.grenadeHelperActiveColor;
    inline auto& grenadeHelperAimColor = espSettings.grenadeHelperAimColor;
    inline auto& grenadeHelperTextColor = espSettings.grenadeHelperTextColor;
    inline bool& espBombInfo = espSettings.bombInfo;
    inline auto& espItemEnabledMask = espSettings.itemEnabledMask;
    inline auto& espItemColor = espSettings.itemColor;
    inline auto& espBoxColor = espSettings.boxColor;
    inline auto& espHealthColor = espSettings.healthColor;
    inline auto& espHealthLowColor = espSettings.healthLowColor;
    inline int& espHealthColorMode = espSettings.healthColorMode;
    inline auto& espVisibleColor = espSettings.visibleColor;
    inline auto& espHiddenColor = espSettings.hiddenColor;
    inline auto& espArmorColor = espSettings.armorColor;
    inline auto& espArmorLowColor = espSettings.armorLowColor;
    inline int& espArmorColorMode = espSettings.armorColorMode;
    inline auto& espNameColor = espSettings.nameColor;
    inline auto& espDistanceColor = espSettings.distanceColor;
    inline auto& espSkeletonColor = espSettings.skeletonColor;
    inline auto& espSnaplineColor = espSettings.snaplineColor;
    inline auto& espOffscreenColor = espSettings.offscreenColor;
    inline auto& espFlagColor = espSettings.flagColor;
    inline auto& espWorldColor = espSettings.worldColor;
    inline auto& espWorldSmokeTimerColor = espSettings.worldSmokeTimerColor;
    inline auto& espWorldInfernoTimerColor = espSettings.worldInfernoTimerColor;
    inline auto& espBombColor = espSettings.bombColor;
    inline float& espBombTextSize = espSettings.bombTextSize;
    inline bool& espBombText = espSettings.bombText;
    inline bool& espBombTime = espSettings.bombTime;
    inline bool& espBombTimerShowWithMenu = espSettings.bombTimerShowWithMenu;
    inline float& espBombTimerX = espSettings.bombTimerX;
    inline float& espBombTimerY = espSettings.bombTimerY;
    inline float& espOffscreenSize = espSettings.offscreenSize;
    inline bool& espPreviewOpen = espSettings.previewOpen;
    inline float& espNameFontSize = espSettings.nameFontSize;
    inline float& espBoxThickness = espSettings.boxThickness;
    inline int& espBoxStyle = espSettings.boxStyle;
    inline int& espBoxCornerPercent = espSettings.boxCornerPercent;
    inline float& espSkeletonThickness = espSettings.skeletonThickness;

    inline bool& targetEnabled = targetSettings.enabled;
    inline bool& targetFovEnabled = targetSettings.fovEnabled;
    inline bool& targetFovPerWeapon = targetSettings.fovPerWeapon;
    inline float& targetFovRadius = targetSettings.fovRadius;
    inline auto& targetFovColor = targetSettings.fovColor;
    inline bool& targetAimbotEnabled = targetSettings.aimbotEnabled;
    inline int& targetAimKey = targetSettings.aimKey;
    inline int& targetAimActivationMode = targetSettings.aimActivationMode;
    inline int& targetAimBone = targetSettings.aimBone;
    inline bool& targetAimVisibleOnly = targetSettings.aimVisibleOnly;
    inline bool& targetAimPredictive = targetSettings.aimPredictive;
    inline bool& targetAimRecoilControl = targetSettings.aimRecoilControl;
    inline bool& targetAimHumanization = targetSettings.aimHumanization;
    inline bool& targetAimTargetLock = targetSettings.aimTargetLock;
    inline bool& targetTriggerbotEnabled = targetSettings.triggerbotEnabled;
    inline int& targetTriggerKey = targetSettings.triggerKey;
    inline int& targetTriggerActivationMode = targetSettings.triggerActivationMode;
    inline bool& targetTriggerAimAssist = targetSettings.triggerAimAssist;
    inline int& targetTriggerAimBone = targetSettings.triggerAimBone;
    inline bool& targetTriggerAimPredictive = targetSettings.triggerAimPredictive;
    inline bool& targetTriggerAimRecoilControl = targetSettings.triggerAimRecoilControl;
    inline bool& targetTriggerAimHumanization = targetSettings.triggerAimHumanization;
    inline bool& targetTriggerTargetLock = targetSettings.triggerTargetLock;
    inline int& targetTriggerDelayMs = targetSettings.triggerDelayMs;
    inline bool& targetTriggerVisibleOnly = targetSettings.triggerVisibleOnly;
    inline bool& targetTriggerAutoShot = targetSettings.triggerAutoShot;
    inline auto& targetWeaponProfiles = targetSettings.weaponProfiles;

    inline bool& radarEnabled = radarSettings.enabled;
    inline int& radarMode = radarSettings.mode;
    inline bool& radarShowLocalDot = radarSettings.showLocalDot;
    inline bool& radarShowAngles = radarSettings.showAngles;
    inline bool& radarShowCrosshair = radarSettings.showCrosshair;
    inline bool& radarShowBomb = radarSettings.showBomb;
    inline float& radarSize = radarSettings.size;
    inline float& radarDotSize = radarSettings.dotSize;
    inline float& radarWorldRotationDeg = radarSettings.worldRotationDeg;
    inline float& radarWorldScale = radarSettings.worldScale;
    inline float& radarWorldOffsetX = radarSettings.worldOffsetX;
    inline float& radarWorldOffsetY = radarSettings.worldOffsetY;
    inline bool& radarStaticFlipX = radarSettings.staticFlipX;
    inline auto& radarBgColor = radarSettings.bgColor;
    inline auto& radarBorderColor = radarSettings.borderColor;
    inline auto& radarDotColor = radarSettings.dotColor;
    inline auto& radarBombColor = radarSettings.bombColor;
    inline auto& radarAngleColor = radarSettings.angleColor;
    inline bool& radarCalibrationOpen = radarSettings.calibrationOpen;
    inline bool& radarSpectatorList = radarSettings.spectatorList;
    inline bool& radarSpectatorListShowWithMenu = radarSettings.spectatorListShowWithMenu;
    inline float& radarSpectatorListX = radarSettings.spectatorListX;
    inline float& radarSpectatorListY = radarSettings.spectatorListY;

    inline bool& webRadarEnabled = webRadarSettings.enabled;
    inline int& webRadarIntervalMs = webRadarSettings.intervalMs;
    inline int& webRadarPort = webRadarSettings.port;
    inline std::string& webRadarMapOverride = webRadarSettings.mapOverride;
    inline bool& webRadarQrOpen = webRadarSettings.qrOpen;
    inline bool& webRadarDebugOpen = webRadarSettings.debugOpen;
    inline bool& webRadarBindLan = webRadarSettings.bindLan;
    inline std::vector<std::string>& webRadarOriginAllowlist = webRadarSettings.originAllowlist;
    inline bool& webRadarRemoteEnabled = webRadarRemoteSettings.enabled;
    inline bool& webRadarRemoteSettingsOpen = webRadarRemoteSettings.settingsOpen;
    inline std::string& webRadarRemoteHost = webRadarRemoteSettings.host;
    inline int& webRadarRemoteWebPort = webRadarRemoteSettings.webPort;
    inline int& webRadarRemoteSshPort = webRadarRemoteSettings.sshPort;
    inline std::string& webRadarRemoteLogin = webRadarRemoteSettings.login;
    inline std::string& webRadarRemotePassword = webRadarRemoteSettings.password;
    inline uint64_t webRadarRemotePasswordRevision = 0;
    inline void SetWebRadarRemotePassword(std::string_view password)
    {
        if (webRadarRemotePassword != password) {
            webRadarRemotePassword.assign(password);
            ++webRadarRemotePasswordRevision;
        }
    }
    inline std::string& webRadarRemotePath = webRadarRemoteSettings.remotePath;

    inline int& menuToggleKey = uiSettings.menuToggleKey;
    inline int& overlayToggleKey = uiSettings.overlayToggleKey;
    inline int& overlayMonitorIndex = uiSettings.overlayMonitorIndex;
    inline int& inputDeviceKind = uiSettings.inputDeviceKind;
    inline int& inputDeviceMakcuBaud = uiSettings.inputDeviceMakcuBaud;
    inline std::string& inputDeviceNetHost = uiSettings.inputDeviceNetHost;
    inline int& inputDeviceNetPort = uiSettings.inputDeviceNetPort;
    inline std::string& inputDeviceNetKey = uiSettings.inputDeviceNetKey;
    inline bool& vsyncEnabled = displaySettings.vsyncEnabled;
    inline int& fpsLimit = displaySettings.fpsLimit;

    inline ImFont*& fontDefault = fontState.fontDefault;
    inline ImFont*& fontUiSemibold = fontState.fontUiSemibold;
    inline ImFont*& fontUiTitle = fontState.fontUiTitle;
    inline ImFont*& fontEspName = fontState.fontEspName;
    inline ImFont*& fontOverlayText = fontState.fontOverlayText;
    inline ImFont*& fontBarValues = fontState.fontBarValues;
    inline ImFont*& fontSegoeBold = fontState.fontEspName;
    inline ImFont*& fontComicSans = fontState.fontOverlayText;
    inline ImFont*& fontUiIcons = fontState.fontUiIcons;
    inline ImFont*& fontWeaponIcons = fontState.fontWeaponIcons;
    inline ImFont*& fontWeaponIconsSmall = fontState.fontWeaponIconsSmall;
    inline ImFont*& fontWeaponIconsLarge = fontState.fontWeaponIconsLarge;
    inline bool configJustLoaded = false;
}
