        json root = json::object();
        root["configVersion"] = kConfigVersion;

        json& esp = EnsureSection(root, "ESP");
        esp["Enabled"] = g::espEnabled;
        esp["Presentation_healthSide"] = g::espSettings.presentation.healthSide;
        esp["Presentation_armorSide"] = g::espSettings.presentation.armorSide;
        esp["Presentation_healthValueMode"] = g::espSettings.presentation.healthValueMode;
        esp["Presentation_armorValueMode"] = g::espSettings.presentation.armorValueMode;
        esp["Presentation_armorStyle"] = g::espSettings.presentation.armorStyle;
        esp["Presentation_nameSide"] = g::espSettings.presentation.nameSide;
        esp["Presentation_flagsSide"] = g::espSettings.presentation.flagsSide;
        esp["Presentation_flagsStyle"] = g::espSettings.presentation.flagsStyle;
        esp["Presentation_flagsLimit"] = g::espSettings.presentation.flagsLimit;
        esp["Presentation_snapOrigin"] = g::espSettings.presentation.snapOrigin;
        esp["Presentation_snapEndpoint"] = g::espSettings.presentation.snapEndpoint;
        esp["Presentation_snapLimit"] = g::espSettings.presentation.snapLimit;
        esp["Presentation_healthTrail"] = g::espSettings.presentation.healthTrail;
        esp["Presentation_visibilityBox"] = g::espSettings.presentation.visibilityBox;
        esp["Presentation_visibilitySkeleton"] = g::espSettings.presentation.visibilitySkeleton;
        esp["Presentation_visibilityArrows"] = g::espSettings.presentation.visibilityArrows;
        esp["Presentation_flagReload"] = g::espSettings.presentation.flagReload;
        esp["Presentation_flagBomb"] = g::espSettings.presentation.flagBomb;
        esp["Presentation_compactMoney"] = g::espSettings.presentation.compactMoney;
        esp["Presentation_distanceHeight"] = g::espSettings.presentation.distanceHeight;
        esp["Presentation_snapNearest"] = g::espSettings.presentation.snapNearest;
        esp["Presentation_healthWidth"] = g::espSettings.presentation.healthWidth;
        esp["Presentation_armorWidth"] = g::espSettings.presentation.armorWidth;
        esp["Presentation_nameMaxWidth"] = g::espSettings.presentation.nameMaxWidth;
        esp["Presentation_snapThickness"] = g::espSettings.presentation.snapThickness;
        esp["Presentation_snapOpacity"] = g::espSettings.presentation.snapOpacity;
        esp["Presentation_snapMaxDistance"] = g::espSettings.presentation.snapMaxDistance;
        SaveColor(esp, "UnknownVisibilityColor", g::espSettings.presentation.unknownColor);
        for (int i = 0; i < 8; ++i)
            esp["FlagOrder" + std::to_string(i)] = g::espSettings.presentation.flagsOrder[i];
        esp["Box"] = g::espBox;
        esp["Health"] = g::espHealth;
        esp["HealthText"] = g::espHealthText;
        esp["Armor"] = g::espArmor;
        esp["ArmorText"] = g::espArmorText;
        esp["Name"] = g::espName;
        esp["NameFontSize"] = g::espNameFontSize;
        esp["Weapon"] = g::espWeapon;
        esp["WeaponText"] = g::espWeaponText;
        esp["WeaponTextSize"] = g::espWeaponTextSize;
        SaveColor(esp, "WeaponTextColor", g::espWeaponTextColor);
        esp["WeaponIcon"] = g::espWeaponIcon;
        esp["WeaponIconNoKnife"] = g::espWeaponIconNoKnife;
        esp["WeaponIconSize"] = g::espWeaponIconSize;
        SaveColor(esp, "WeaponIconColor", g::espWeaponIconColor);
        esp["WeaponAmmo"] = g::espWeaponAmmo;
        esp["WeaponAmmoSize"] = g::espWeaponAmmoSize;
        SaveColor(esp, "WeaponAmmoColor", g::espWeaponAmmoColor);
        esp["Distance"] = g::espDistance;
        esp["DistanceSize"] = g::espDistanceSize;
        esp["Skeleton"] = g::espSkeleton;
        esp["SkeletonDots"] = g::espSkeletonDots;
        esp["SkeletonHeadCircle"] = g::espSkeletonHeadCircle;
        esp["SkeletonHeadScale"] = g::espSkeletonHeadScale;
        esp["Snaplines"] = g::espSnaplines;
        esp["SnapFromTop"] = g::espSnaplineFromTop;
        esp["VisibilityColoring"] = g::espVisibilityColoring;
        esp["ShowTeammates"] = g::espShowTeammates;
        esp["OffscreenArrows"] = g::espOffscreenArrows;
        esp["Flags"] = g::espFlags;
        esp["Item"] = g::espItem;
        esp["ItemText"] = g::espItemText;
        esp["ItemIcon"] = g::espItemIcon;
        esp["ItemHighlight"] = g::espItemHighlight;
        esp["FlagBlind"] = g::espFlagBlind;
        SaveColor(esp, "FlagBlindColor", g::espFlagBlindColor);
        esp["FlagBlindSize"] = g::espFlagBlindSize;
        esp["FlagScoped"] = g::espFlagScoped;
        SaveColor(esp, "FlagScopedColor", g::espFlagScopedColor);
        esp["FlagScopedSize"] = g::espFlagScopedSize;
        esp["FlagDefusing"] = g::espFlagDefusing;
        SaveColor(esp, "FlagDefusingColor", g::espFlagDefusingColor);
        esp["FlagDefusingSize"] = g::espFlagDefusingSize;
        esp["FlagKit"] = g::espFlagKit;
        SaveColor(esp, "FlagKitColor", g::espFlagKitColor);
        esp["FlagKitSize"] = g::espFlagKitSize;
        esp["FlagMoney"] = g::espFlagMoney;
        SaveColor(esp, "FlagMoneyColor", g::espFlagMoneyColor);
        esp["FlagMoneySize"] = g::espFlagMoneySize;
        esp["World"] = g::espWorld;
        esp["WorldProjectiles"] = g::espWorldProjectiles;
        esp["WorldSmokeTimer"] = g::espWorldSmokeTimer;
        esp["WorldInfernoTimer"] = g::espWorldInfernoTimer;
        esp["WorldDecoyTimer"] = g::espWorldDecoyTimer;
        esp["WorldExplosiveTimer"] = g::espWorldExplosiveTimer;
        json& world = EnsureSection(root, "World");
        world["GrenadeHelperEnabled"] = g::grenadeHelperEnabled;
        world["GrenadeHelperVisible"] = g::grenadeHelperVisible;
        world["FilterSmoke"] = g::grenadeHelperSmoke;
        world["FilterMolotov"] = g::grenadeHelperMolotov;
        world["FilterHE"] = g::grenadeHelperHe;
        world["FilterFlash"] = g::grenadeHelperFlash;
        world["ToggleKey"] = g::grenadeHelperToggleKey;
        world["AddKey"] = g::grenadeHelperAddKey;
        world["DeleteKey"] = g::grenadeHelperDeleteKey;
        world["CircleRadius"] = g::grenadeHelperRadius;
        world["CircleThickness"] = g::grenadeHelperThickness;
        world["TextSize"] = g::grenadeHelperTextSize;
        world["MaxDistance"] = g::grenadeHelperMaxDistance;
        SaveColor(world, "CircleColor", g::grenadeHelperCircleColor);
        SaveColor(world, "ActiveColor", g::grenadeHelperActiveColor);
        SaveColor(world, "AimColor", g::grenadeHelperAimColor);
        SaveColor(world, "TextColor", g::grenadeHelperTextColor);
        esp["BombInfo"] = g::espBombInfo;
        esp["BombText"] = g::espBombText;
        esp["BombTime"] = g::espBombTime;
        esp["BombTimerShowWithMenu"] = g::espBombTimerShowWithMenu;
        esp["BombTextSize"] = g::espBombTextSize;
        esp["BombTimerX"] = g::espBombTimerX;
        esp["BombTimerY"] = g::espBombTimerY;
        esp["OffscreenSize"] = g::espOffscreenSize;
        esp["BoxThickness"] = g::espBoxThickness;
        esp["BoxStyle"] = g::espBoxStyle;
        esp["BoxCornerPercent"] = g::espBoxCornerPercent;
        esp["SkeletonThickness"] = g::espSkeletonThickness;
        SaveColor(esp, "BoxColor", g::espBoxColor);
        SaveColor(esp, "HealthColor", g::espHealthColor);
        SaveColor(esp, "HealthLowColor", g::espHealthLowColor);
        esp["HealthColorMode"] = g::espHealthColorMode;
        SaveColor(esp, "VisibleColor", g::espVisibleColor);
        SaveColor(esp, "HiddenColor", g::espHiddenColor);
        SaveColor(esp, "ArmorColor", g::espArmorColor);
        SaveColor(esp, "ArmorLowColor", g::espArmorLowColor);
        esp["ArmorColorMode"] = g::espArmorColorMode;
        SaveColor(esp, "NameColor", g::espNameColor);
        SaveColor(esp, "DistanceColor", g::espDistanceColor);
        SaveColor(esp, "SkeletonColor", g::espSkeletonColor);
        SaveColor(esp, "SnaplineColor", g::espSnaplineColor);
        SaveColor(esp, "OffscreenColor", g::espOffscreenColor);
        SaveColor(esp, "FlagColor", g::espFlagColor);
        SaveColor(esp, "WorldColor", g::espWorldColor);
        SaveColor(esp, "WorldSmokeTimerColor", g::espWorldSmokeTimerColor);
        SaveColor(esp, "WorldInfernoTimerColor", g::espWorldInfernoTimerColor);
        SaveColor(esp, "ItemColor", g::espItemColor);
        SaveColor(esp, "BombColor", g::espBombColor);

        {
            json hiddenIds = json::array();
            for (size_t itemId = 1; itemId < 1200; ++itemId) {
                if (!g::espItemEnabledMask.test(itemId))
                    hiddenIds.push_back(static_cast<int>(itemId));
            }
            esp["ItemHiddenIds"] = std::move(hiddenIds);
        }

        json& target = EnsureSection(root, "Target");
        target["Enabled"] = g::targetEnabled;
        target["FovEnabled"] = g::targetFovEnabled;
        target["FovPerWeapon"] = g::targetFovPerWeapon;
        target["FovUnit"] = g::targetSettings.fovUnit;
        target["FovDegrees"] = g::targetSettings.fovDegrees;
        target["FovRadius"] = g::targetFovRadius;
        SaveColor(target, "FovColor", g::targetFovColor);
        target["AimbotEnabled"] = g::targetAimbotEnabled;
        target["AimKey"] = g::targetAimKey;
        target["AimActivationMode"] = g::targetAimActivationMode;
        target["AimBone"] = g::targetAimBone;
        target["AimVisibleOnly"] = g::targetAimVisibleOnly;
        target["AimPredictive"] = g::targetAimPredictive;
        target["AimRecoilControl"] = g::targetAimRecoilControl;
        target["AimHumanization"] = g::targetAimHumanization;
        target["AimTargetLock"] = g::targetAimTargetLock;
        target["TriggerbotEnabled"] = g::targetTriggerbotEnabled;
        target["TriggerKey"] = g::targetTriggerKey;
        target["TriggerActivationMode"] = g::targetTriggerActivationMode;
        target["TriggerAimAssist"] = g::targetTriggerAimAssist;
        target["TriggerAimBone"] = g::targetTriggerAimBone;
        target["TriggerAimPredictive"] = g::targetTriggerAimPredictive;
        target["TriggerAimRecoilControl"] = g::targetTriggerAimRecoilControl;
        target["TriggerAimHumanization"] = g::targetTriggerAimHumanization;
        target["TriggerTargetLock"] = g::targetTriggerTargetLock;
        target["TriggerDelayMs"] = g::targetTriggerDelayMs;
        target["TriggerVisibleOnly"] = g::targetTriggerVisibleOnly;
        target["TriggerAutoShot"] = g::targetTriggerAutoShot;
        target["WeaponProfiles"] = json::array();
        for (const auto& profile : g::targetWeaponProfiles) {
            target["WeaponProfiles"].push_back({
                {"FovRadius", profile.fovRadius},
                {"AimSmoothing", profile.aimSmoothing},
                {"AimMinimumDamage", profile.aimMinimumDamage},
                {"AimAutowall", profile.aimAutowall},
                {"AimDamageCheck", profile.aimDamageCheck},
                {"AimSoftAssist", profile.aimSoftAssist},
                {"AimMotionStyle", profile.aimMotionStyle},
                {"AimReactionMs", profile.aimReactionMs},
                {"TriggerForceCenter", profile.triggerForceCenter},
                {"AimTrajectoryControl", profile.aimTrajectoryControl},
                {"AimMaxAcceleration", profile.aimMaxAcceleration},
                {"AimMaxJerk", profile.aimMaxJerk},
                {"AimRespectInput", profile.aimRespectInput},
                {"FovDegrees", profile.fovDegrees},
                {"AimAssistStrength", profile.aimAssistStrength},
                {"AimAssistMaxSpeed", profile.aimAssistMaxSpeed},
                {"AimAssistDeadzone", profile.aimAssistDeadzone},
                {"AimRecoilStrength", profile.aimRecoilStrength},
                {"TriggerSmoothing", profile.triggerSmoothing},
                {"TriggerHitchance", profile.hitchance},
                {"TriggerHitchanceEnabled", profile.hitchanceEnabled},
                {"TriggerSeedWindowEnabled", profile.seedWindowEnabled},
                {"AimAdaptiveSmoothing", profile.aimAdaptiveSmoothing},
                {"AimWindMouse", profile.aimWindMouse},
                {"AimWindGravity", profile.aimWindGravity},
                {"AimWindFluctuation", profile.aimWindFluctuation},
                {"AimWindMaxStep", profile.aimWindMaxStep},
                {"AimWindDistance", profile.aimWindDistance},
                {"TriggerAdaptiveSmoothing", profile.triggerAdaptiveSmoothing},
                {"TriggerMinimumDamage", profile.minimumDamage},
                {"TriggerAutowall", profile.autowall},
            });
        }

        json& radar = EnsureSection(root, "Radar");
        radar["Enabled"] = g::radarEnabled;
        radar["Mode"] = g::radarMode;
        radar["ShowLocalDot"] = g::radarShowLocalDot;
        radar["ShowAngles"] = g::radarShowAngles;
        radar["ShowCrosshair"] = g::radarShowCrosshair;
        radar["ShowBomb"] = g::radarShowBomb;
        radar["Size"] = g::radarSize;
        radar["HudManual"] = g::radarSettings.hud.manual;
        radar["HudShape"] = g::radarSettings.hud.shape;
        radar["HudX"] = g::radarSettings.hud.x;
        radar["HudY"] = g::radarSettings.hud.y;
        radar["HudWidth"] = g::radarSettings.hud.width;
        radar["HudHeight"] = g::radarSettings.hud.height;
        radar["HudScale"] = g::radarSettings.hud.scale;
        radar["HudSafeX"] = g::radarSettings.hud.safeX;
        radar["HudSafeY"] = g::radarSettings.hud.safeY;
        radar["DotSize"] = g::radarDotSize;
        radar["WorldRotationDeg"] = g::radarWorldRotationDeg;
        radar["WorldScale"] = g::radarWorldScale;
        radar["WorldOffsetX"] = g::radarWorldOffsetX;
        radar["WorldOffsetY"] = g::radarWorldOffsetY;
        radar["StaticFlipX"] = g::radarStaticFlipX;
        SaveColor(radar, "BgColor", g::radarBgColor);
        SaveColor(radar, "BorderColor", g::radarBorderColor);
        SaveColor(radar, "DotColor", g::radarDotColor);
        SaveColor(radar, "BombColor", g::radarBombColor);
        SaveColor(radar, "AngleColor", g::radarAngleColor);
        radar["SpectatorList"] = g::radarSpectatorList;
        radar["SpectatorListShowWithMenu"] = g::radarSpectatorListShowWithMenu;
        radar["SpectatorListX"] = g::radarSpectatorListX;
        radar["SpectatorListY"] = g::radarSpectatorListY;

        json& webRadar = EnsureSection(root, "WEBRadar");
        webRadar["Enabled"] = g::webRadarEnabled;
        webRadar["Port"] = g::webRadarPort;
        webRadar["MapOverride"] = g::webRadarMapOverride;
        webRadar["BindLan"] = g::webRadarBindLan;
        webRadar["IntervalMs"] = g::webRadarIntervalMs;
        {
            json originList = json::array();
            for (const auto& origin : g::webRadarOriginAllowlist)
                originList.push_back(origin);
            webRadar["OriginAllowlist"] = std::move(originList);
        }

        json& screen = EnsureSection(root, "Screen");
        screen["VSync"] = g::vsyncEnabled;
        screen["FPSLimit"] = g::fpsLimit;
        screen["MappingGameWidth"] = g::displaySettings.mapping.gameWidth;
        screen["MappingGameHeight"] = g::displaySettings.mapping.gameHeight;
        screen["MappingAutoAspect"] = g::displaySettings.mapping.autoAspect;
        screen["MappingScaling"] = g::displaySettings.mapping.scaling;
        screen["MappingX"] = g::displaySettings.mapping.x;
        screen["MappingY"] = g::displaySettings.mapping.y;
        screen["MappingWidth"] = g::displaySettings.mapping.width;
        screen["MappingHeight"] = g::displaySettings.mapping.height;

        json& ui = EnsureSection(root, "UI");
        ui["MenuMotion"] = g::uiSettings.menuMotion;
        ui["EspPreviewOpen"] = g::espPreviewOpen;
        ui["RadarCalibrationOpen"] = g::radarCalibrationOpen;
        ui["WebRadarQrOpen"] = g::webRadarQrOpen;
        ui["WebRadarDebugOpen"] = g::webRadarDebugOpen;
        ui["MenuToggleKey"] = g::menuToggleKey;
        ui["OverlayToggleKey"] = g::overlayToggleKey;
        ui["OverlayMonitorIndex"] = g::overlayMonitorIndex;
        ui["InputDeviceKind"] = g::inputDeviceKind;
        ui["InputDeviceMakcuBaud"] = g::inputDeviceMakcuBaud;
        ui["InputDeviceNetHost"] = g::inputDeviceNetHost;
        ui["InputDeviceNetPort"] = g::inputDeviceNetPort;
        ui["InputDeviceNetKey"] = g::inputDeviceNetKey;
