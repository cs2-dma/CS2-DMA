    std::string stickyMapName;
    uint64_t stickyMapStampMs = 0;
    uint64_t frameSeq = 0;
    static std::atomic<uint64_t> streamGeneration{0};
    const std::string streamSession = std::to_string(GetCurrentProcessId()) + "-" +
        std::to_string(UnixNowMs()) + "-" + std::to_string(++streamGeneration);
    int nextWaitMs = cfg::kMinRealtimeIntervalMs;
    uint64_t lastBroadcastPayloadVersion = 0;
    uint64_t lastPublishedSnapshotVersion = 0;
    uint64_t lastCapturedPublishCount = 0;
    uint64_t lastSeenSettingsVersion = 0;
    bool lastPublishedSnapshotExpired = false;
    std::string lastPublishedLanguageCode;
    uint64_t lastPublishMs = 0;
    uint64_t earliestPublishMs = 0;
    bool idle = false;
    struct DynamicOverviewState {
        bool valid = false;
        float x = 0.0f;
        float y = 0.0f;
        float scale = 0.0f;
    };
    std::string dynamicOverviewMap;
    uint64_t lastSceneSerial = 0;
    DynamicOverviewState cachedDynamicOverview;
    constexpr uint32_t kPlayerFlagDead = 1u << 0;
    constexpr uint32_t kPlayerFlagScoped = 1u << 1;
    constexpr uint32_t kPlayerFlagFlashed = 1u << 2;
    constexpr uint32_t kPlayerFlagDefusing = 1u << 3;
    constexpr uint32_t kPlayerFlagHasDefuser = 1u << 4;
    constexpr uint32_t kPlayerFlagHasBomb = 1u << 5;
    constexpr uint32_t kPlayerFlagLocal = 1u << 6;
    constexpr uint32_t kBombFlagPlanted = 1u << 0;
    constexpr uint32_t kBombFlagDropped = 1u << 1;
    constexpr uint32_t kBombFlagTicking = 1u << 2;
    constexpr uint32_t kBombFlagDefusing = 1u << 3;
    constexpr uint32_t kBombFlagDefused = 1u << 4;
    auto appendCompactPlayer = [](
        std::string& out,
        bool& first,
        int idx,
        const std::string& name,
        int team,
        uint32_t flags,
        float yaw,
        const Vector3& position,
        int health,
        int armor,
        int money,
        int ping,
        uint16_t weaponId,
        int ammoClip,
        const uint16_t* grenadeIds,
        int grenadeCount,
        float velocityX,
        float velocityY,
        uint64_t sampleTimeMs) {
        if (!first)
            out.push_back(',');
        first = false;

        out.push_back('[');
        AppendJsonInt(out, idx);
        out.push_back(',');
        AppendJsonString(out, name);
        out.push_back(',');
        AppendJsonInt(out, team);
        out.push_back(',');
        AppendJsonInt(out, flags);
        out.push_back(',');
        AppendJsonFloat(out, yaw);
        out.push_back(',');
        AppendJsonVec3(out, position);
        out.push_back(',');
        AppendJsonInt(out, health);
        out.push_back(',');
        AppendJsonInt(out, armor);
        out.push_back(',');
        AppendJsonInt(out, money);
        out.push_back(',');
        AppendJsonInt(out, ping);
        out.push_back(',');
        AppendJsonInt(out, weaponId);
        out.push_back(',');
        AppendJsonInt(out, ammoClip);
        out.push_back(',');
        out.push_back('[');
        const int safeGrenadeCount = std::clamp(grenadeCount, 0, esp::PlayerData::kMaxGrenades);
        for (int i = 0; i < safeGrenadeCount; ++i) {
            if (i > 0)
                out.push_back(',');
            AppendJsonInt(out, grenadeIds[i]);
        }
        out.push_back(']');
        out.push_back(',');
        AppendJsonVec2(out, velocityX, velocityY);
        out.push_back(',');
        AppendJsonInt(out, sampleTimeMs);
        out.push_back(']');
    };
    auto broadcastPayloadIfChanged = [&](uint64_t payloadVersion,
                                         const std::string& legacyPayload,
                                         const std::string& compactPayload) {
        if (payloadVersion == lastBroadcastPayloadVersion)
            return;

        const auto broadcastStart = std::chrono::steady_clock::now();
        BroadcastLivePayload(legacyPayload, compactPayload);
        const auto broadcastEnd = std::chrono::steady_clock::now();
        const uint64_t broadcastUs = static_cast<uint64_t>(
            std::chrono::duration_cast<std::chrono::microseconds>(broadcastEnd - broadcastStart).count());
        {
            std::lock_guard<std::mutex> lock(mutex_);
            stats_.broadcastUsAvg = Ema(stats_.broadcastUsAvg, static_cast<double>(broadcastUs), 0.10);
        }
        lastBroadcastPayloadVersion = payloadVersion;
    };

    // Worker-owned scratch space. Only completed, immutable frames are shared.
    std::string compactPlayers;
    std::string compactBomb;
    std::string compactWorld;
    compactWorld.reserve(128);
    const std::string noLegacyPayload;
    while (running_.load(std::memory_order_relaxed)) {
        const bool remoteDemand = remote::HasActiveConsumerDemand();
        if (!remoteDemand && !HasActiveConsumers()) {
            std::unique_lock lock(mutex_);
            if (publisherWake_) {
                publisherWake_ = false;
                continue;
            }
            if (!idle) {
                idle = true;
                lastPublishMs = earliestPublishMs = lastPublishedSnapshotVersion = 0;
                lastPublishedLanguageCode.clear();
                const auto now = UnixNowMs();
                latestPayloadJson_ = std::make_shared<std::string>(BuildFallbackLiveJson("unknown", now));
                latestPayloadJsonV2_ = std::make_shared<std::string>(BuildFallbackLiveJsonV2("unknown", now));
                hasSnapshot_ = false;
                stats_.sendHz = stats_.targetHz = stats_.bytesOutPerSec = 0.0;
                bytesOutWindowMs_ = bytesOutWindowBytes_ = 0;
                stats_.activeMap.clear();
                stats_.lastPayloadRows = stats_.lastPayloadBytes = 0;
                stats_.lastLegacyPayloadBytes = stats_.lastCompactPayloadBytes = 0;
                if (stats_.serverListening) stats_.statusText = "Server listening, waiting for clients";
            }
            const auto version = settingsVersion_;
            cv_.wait_for(lock, std::chrono::milliseconds(250), [&] {
                return !running_.load(std::memory_order_relaxed) || publisherWake_ || settingsVersion_ != version;
            });
            continue;
        }
        const bool resumed = idle;
        idle = false;
        SettingsSnapshot settings = {};
        static thread_local esp::WebRadarSnapshot snapshot;
        static const esp::WebRadarSnapshot emptySnapshot;
        bool hasSnapshot = false;
        bool snapshotExpired = false;
        uint64_t snapshotVersion = 0;
        uint64_t settingsVersion = 0;
        uint64_t legacyDemandUntilMs = 0;

        {
            std::unique_lock<std::mutex> lock(mutex_);
            const uint64_t waitNowMs = MonotonicNowMs();
            const bool publishThrottleActive = earliestPublishMs > waitNowMs;
            const int waitCapMs = (settings_.enabled || remoteDemand) && !hasSnapshot_
                ? cfg::kMinRealtimeIntervalMs : 250;
            const int waitMs = publishThrottleActive
                ? std::clamp(static_cast<int>(earliestPublishMs - waitNowMs), 1, cfg::kMaxRealtimeIntervalMs)
                : std::clamp(nextWaitMs, 1, cfg::kMaxRealtimeIntervalMs);
            cv_.wait_for(lock, std::chrono::milliseconds(std::min(waitMs, waitCapMs)), [this, lastSeenSettingsVersion, lastPublishedSnapshotVersion, publishThrottleActive, resumed] {
                return resumed || publisherWake_ || !running_.load(std::memory_order_relaxed) ||
                    settingsVersion_ != lastSeenSettingsVersion ||
                    (!publishThrottleActive && hasSnapshot_ && snapshotVersion_ != lastPublishedSnapshotVersion);
            });

            if (!running_.load(std::memory_order_relaxed))
                break;
            publisherWake_ = false;

            if (settings_.enabled || remoteDemand) {
                lock.unlock();
                const uint64_t publishCount = esp::GetPublishCount();
                if (publishCount != 0 && publishCount != lastCapturedPublishCount &&
                    esp::GetWebRadarSnapshot(&snapshot)) {
                    lastCapturedPublishCount = publishCount;
                    UpdateSnapshot(snapshot);
                }
                lock.lock();
            } else {
                lastCapturedPublishCount = 0;
            }

            settings = settings_;
            settingsVersion = settingsVersion_;
            stats_.enabled = settings.enabled;
            stats_.listenPort = settings.listenPort;
            stats_.lastAttemptUnixMs = UnixNowMs();
            legacyDemandUntilMs = legacyPayloadDemandUntilMs_;
            if (hasSnapshot_) {
                snapshot = latestSnapshot_;
                snapshotVersion = snapshotVersion_;
                hasSnapshot = true;
                const uint64_t receivedNowMs = MonotonicNowMs();
                snapshotExpired = !runtime::IsSnapshotReceiptFresh(snapshotReceivedMs_, receivedNowMs);
                if (snapshotExpired) {
                    const uint64_t elapsedMs = receivedNowMs >= snapshotReceivedMs_
                        ? receivedNowMs - snapshotReceivedMs_ : 0;
                    const uint64_t captureMs = snapshot.captureTickMs + elapsedMs;
                    const uint64_t sceneSerial = snapshot.sceneSerial;
                    snapshot = emptySnapshot;
                    snapshot.localPos = {NAN, NAN, NAN};
                    snapshot.captureTickMs = captureMs;
                    snapshot.sceneSerial = sceneSerial;
                    snapshot.sceneState = esp::WebRadarSceneState::Stale;
                }
            }
        }
        const bool settingsChanged = settingsVersion != lastSeenSettingsVersion;
        lastSeenSettingsVersion = settingsVersion;
        const std::string languageCode =
            app::localization::LanguageCode(app::localization::GetLanguage());
        const bool languageChanged = languageCode != lastPublishedLanguageCode;
        const bool publicationStateChanged = settingsChanged || languageChanged ||
            snapshotExpired != lastPublishedSnapshotExpired;

        const uint64_t nowMs = MonotonicNowMs();
        const uint64_t unixNowMs = UnixNowMs();
        nextWaitMs = std::clamp(settings.intervalMs, cfg::kMinRealtimeIntervalMs, cfg::kMaxRealtimeIntervalMs);
        const bool publishEnabled = settings.enabled || remote::HasActiveConsumerDemand();
        if (snapshot.sceneSerial != lastSceneSerial) {
            lastSceneSerial = snapshot.sceneSerial;
            stickyMapName.clear();
            stickyMapStampMs = 0;
            dynamicOverviewMap.clear();
            cachedDynamicOverview = {};
        }
        const char* sceneState = snapshot.sceneState == esp::WebRadarSceneState::Active
            ? "active" : snapshot.sceneState == esp::WebRadarSceneState::Stale ? "stale" : "idle";

        bool snapshotHasLiveEntities = false;
        if (hasSnapshot) {
            snapshotHasLiveEntities =
                IsValidWorldVec(snapshot.localPos) ||
                ((snapshot.bomb.planted || snapshot.bomb.dropped) && IsValidWorldVec(snapshot.bomb.position)) ||
                snapshot.worldMarkerCount > 0;
            if (!snapshotHasLiveEntities) {
                for (const auto& player : snapshot.players) {
                    if (HasPlayerRosterData(player)) {
                        snapshotHasLiveEntities = true;
                        break;
                    }
                }
            }
        }

        std::string mapName = settings.mapOverride;
        if (mapName.empty() && hasSnapshot)
            mapName = ResolveMapName(snapshot, stickyMapName);
        else if (!mapName.empty() && hasSnapshot) {
            if (const auto* layer = radar::FindMapForPosition(mapName, snapshot.localPos.x,
                    snapshot.localPos.y, snapshot.localPos.z, stickyMapName))
                mapName = layer->name;
        }
        if (!mapName.empty() && mapName != "unknown") {
            stickyMapName = mapName;
            stickyMapStampMs = nowMs;
        }
        const bool stickyMapEligible =
            hasSnapshot &&
            (snapshot.hasMinimapBounds || snapshotHasLiveEntities ||
             snapshot.sceneState == esp::WebRadarSceneState::Stale);
        if ((mapName.empty() || mapName == "unknown") &&
            stickyMapEligible &&
            !stickyMapName.empty() &&
            (nowMs - stickyMapStampMs) <= 5000) {
            mapName = stickyMapName;
        }
        if (mapName.empty())
            mapName = "unknown";

        bool hasLegacyConsumers = legacyDemandUntilMs > nowMs;
        if (!hasLegacyConsumers) {
            {
                std::lock_guard<std::mutex> streamLock(streamMutex_);
                for (const auto& client : streamClients_) {
                    if (client.protocolVersion < 2) {
                        hasLegacyConsumers = true;
                        break;
                    }
                }
            }
            if (!hasLegacyConsumers) {
                std::lock_guard<std::mutex> wsLock(wsMutex_);
                for (const auto& client : wsClients_) {
                    if (client &&
                        client->active.load(std::memory_order_relaxed) &&
                        client->protocolVersion < 2) {
                        hasLegacyConsumers = true;
                        break;
                    }
                }
            }
        }

        if (!publishEnabled) {
            std::lock_guard<std::mutex> lock(mutex_);
            stats_.activeMap = mapName;
            stats_.lastPayloadRows = 0;
            stats_.targetHz = 0.0;
            stats_.statusText = "WEBRadar disabled";
            nextWaitMs = cfg::kFallbackPublishIntervalMs;
            continue;
        }

        if (!hasSnapshot) {
            const uint64_t elapsedSincePublish = lastPublishMs > 0 && nowMs >= lastPublishMs ? (nowMs - lastPublishMs) : 0;
            if (!publicationStateChanged && lastPublishMs > 0 && elapsedSincePublish < cfg::kFallbackPublishIntervalMs) {
                nextWaitMs = cfg::kMinRealtimeIntervalMs;
                continue;
            }
            const auto fallbackLegacy = hasLegacyConsumers
                ? std::make_shared<const std::string>(BuildFallbackLiveJson(mapName, unixNowMs)) : nullptr;
            const auto fallbackCompact = std::make_shared<const std::string>(BuildFallbackLiveJsonV2(mapName, unixNowMs));
            const size_t legacyPayloadBytes = fallbackLegacy ? fallbackLegacy->size() : 0;
            const size_t compactPayloadBytes = fallbackCompact->size();
            const size_t payloadBytes = compactPayloadBytes;
            uint64_t currentPayloadVersion = 0;
            {
                std::lock_guard<std::mutex> lock(mutex_);
                stats_.activeMap = mapName;
                stats_.lastPayloadRows = 0;
                stats_.lastPayloadBytes = payloadBytes;
                stats_.lastLegacyPayloadBytes = legacyPayloadBytes;
                stats_.lastCompactPayloadBytes = compactPayloadBytes;
                stats_.avgPayloadBytes = Ema(stats_.avgPayloadBytes, static_cast<double>(payloadBytes), 0.08);
                stats_.maxPayloadBytes = std::max(stats_.maxPayloadBytes, payloadBytes);
                stats_.targetHz = 1000.0 / static_cast<double>(cfg::kFallbackPublishIntervalMs);
                if (fallbackLegacy)
                    latestPayloadJson_ = fallbackLegacy;
                latestPayloadJsonV2_ = fallbackCompact;
                currentPayloadVersion = ++latestPayloadVersion_;
                stats_.statusText = stats_.serverListening
                    ? (settings.enabled ? "Server listening, waiting for ESP snapshot" : "Server listening, WEBRadar disabled")
                    : (settings.enabled ? "Waiting for HTTP listener" : "WEBRadar disabled");
            }
            lastPublishMs = nowMs;
            lastPublishedLanguageCode = languageCode;
            payloadCv_.notify_all();
            broadcastPayloadIfChanged(currentPayloadVersion, fallbackLegacy ? *fallbackLegacy : noLegacyPayload, *fallbackCompact);
            continue;
        }

        if (snapshotVersion == lastPublishedSnapshotVersion && !publicationStateChanged)
            continue;

        if (!publicationStateChanged && lastPublishMs > 0) {
            if (nowMs < earliestPublishMs) {
                nextWaitMs = std::max(1, static_cast<int>(earliestPublishMs - nowMs));
                continue;
            }
        }

        ++frameSeq;
        size_t entityCount = 0;

        const auto serializeStart = std::chrono::steady_clock::now();
        const bool buildLegacyPayload = hasLegacyConsumers;
        nlohmann::json live;
        const uint64_t captureTimeMs = snapshot.captureTickMs > 0 ? snapshot.captureTickMs : unixNowMs;
        DynamicOverviewState dynamicOverview;
        if (dynamicOverviewMap != mapName || !snapshotHasLiveEntities) {
            dynamicOverviewMap = mapName;
            cachedDynamicOverview = {};
        }
        if (const auto* definition = radar::FindMapByName(mapName);
                (definition && definition->dynamic) || mapName.starts_with("dynamic_")) {
            float minX = snapshot.minimapMins.x, maxX = snapshot.minimapMaxs.x;
            float minY = snapshot.minimapMins.y, maxY = snapshot.minimapMaxs.y;
            if (!snapshot.hasMinimapBounds) {
                minX = minY = std::numeric_limits<float>::infinity();
                maxX = maxY = -std::numeric_limits<float>::infinity();
                const auto include = [&](const Vector3& pos) {
                    if (!IsFiniteVec(pos)) return;
                    minX = std::min(minX, pos.x); maxX = std::max(maxX, pos.x);
                    minY = std::min(minY, pos.y); maxY = std::max(maxY, pos.y);
                };
                include(snapshot.localPos);
                for (const auto& player : snapshot.players) if (player.valid) include(player.position);
                minX = std::floor((minX - 256.0f) / 512.0f) * 512.0f;
                minY = std::floor((minY - 256.0f) / 512.0f) * 512.0f;
                maxX = std::ceil((maxX + 256.0f) / 512.0f) * 512.0f;
                maxY = std::ceil((maxY + 256.0f) / 512.0f) * 512.0f;
                if (cachedDynamicOverview.valid) {
                    const float previousX = cachedDynamicOverview.x;
                    const float previousY = cachedDynamicOverview.y;
                    const float previousSpan = cachedDynamicOverview.scale * 1024.0f;
                    minX = std::min(minX, previousX); maxX = std::max(maxX, previousX + previousSpan);
                    minY = std::min(minY, previousY - previousSpan); maxY = std::max(maxY, previousY);
                }
            }
            const float span = std::max({maxX-minX, maxY-minY, 2048.0f});
            if (std::isfinite(minX) && std::isfinite(maxX) && std::isfinite(minY) && std::isfinite(maxY) &&
                span > 128.0f && span < 65536.0f) {
                cachedDynamicOverview = {
                    true,
                    (minX + maxX - span) * 0.5f,
                    (minY + maxY + span) * 0.5f,
                    span / 1024.0f
                };
            }
            dynamicOverview = cachedDynamicOverview;
        }

        if (buildLegacyPayload) {
            const double serverTimeMs = static_cast<double>(captureTimeMs);
            live["m_seq"] = frameSeq;
            live["m_session"] = streamSession;
            live["m_scene"] = snapshot.sceneSerial;
            live["m_scene_state"] = sceneState;
            live["m_ts"] = captureTimeMs;
            live["m_server_time"] = serverTimeMs;
            live["m_capture_time"] = captureTimeMs;
            live["m_language"] = languageCode;
            live["m_map"] = mapName;
            if (dynamicOverview.valid) {
                live["m_overview"] = {
                    {"x", dynamicOverview.x},
                    {"y", dynamicOverview.y},
                    {"scale", dynamicOverview.scale}
                };
            }
            live["m_local_team"] = snapshot.localTeam;
            live["m_updated_at"] = unixNowMs;
            live["m_players"] = nlohmann::json::array();
            live["m_bomb"] = BuildLegacyBombJson(LegacyBombJsonState {
                .sequence = frameSeq,
                .timestampMs = captureTimeMs
            });
        }
        compactPlayers.clear();
        compactPlayers.reserve(512 + snapshot.players.size() * 128);
        bool firstCompactPlayer = true;
        compactBomb.assign("[0,[0,0,0],0,40,0,10]");
        compactWorld.clear();
        compactWorld.push_back('[');
        bool firstCompactWorld = true;

        if (snapshot.bomb.planted) {
            const float blowLeft = std::max(0.0f, snapshot.bomb.blowTime - snapshot.bomb.currentGameTime);
            const float defuseLeft = std::max(0.0f, snapshot.bomb.defuseEndTime - snapshot.bomb.currentGameTime);
            const bool isDefused = !snapshot.bomb.ticking && snapshot.bomb.planted &&
                snapshot.bomb.blowTime > 0.0f && blowLeft <= 0.01f;
            uint32_t bombFlags = kBombFlagPlanted;
            if (snapshot.bomb.ticking)
                bombFlags |= kBombFlagTicking;
            if (snapshot.bomb.beingDefused)
                bombFlags |= kBombFlagDefusing;
            if (isDefused)
                bombFlags |= kBombFlagDefused;

            if (buildLegacyPayload) {
                live["m_bomb"] = BuildLegacyBombJson(LegacyBombJsonState {
                    .sequence = frameSeq,
                    .timestampMs = captureTimeMs,
                    .position = snapshot.bomb.position,
                    .planted = snapshot.bomb.planted,
                    .ticking = snapshot.bomb.ticking,
                    .defusing = snapshot.bomb.beingDefused,
                    .defused = isDefused,
                    .blowTime = blowLeft,
                    .timerLength = snapshot.bomb.timerLength > 1.0f ? snapshot.bomb.timerLength : 40.0f,
                    .defuseTime = defuseLeft,
                    .defuseLength = snapshot.bomb.defuseLength > 1.0f ? snapshot.bomb.defuseLength : 10.0f
                });
            }
            compactBomb.clear();
            compactBomb.push_back('[');
            AppendJsonInt(compactBomb, bombFlags);
            compactBomb.push_back(',');
            if (IsValidWorldVec(snapshot.bomb.position))
                AppendJsonVec3(compactBomb, snapshot.bomb.position);
            else
                compactBomb += "null";
            compactBomb.push_back(',');
            AppendJsonFloat(compactBomb, blowLeft);
            compactBomb.push_back(',');
            AppendJsonFloat(compactBomb, snapshot.bomb.timerLength > 1.0f ? snapshot.bomb.timerLength : 40.0f);
            compactBomb.push_back(',');
            AppendJsonFloat(compactBomb, defuseLeft);
            compactBomb.push_back(',');
            AppendJsonFloat(compactBomb, snapshot.bomb.defuseLength > 1.0f ? snapshot.bomb.defuseLength : 10.0f);
            compactBomb.push_back(']');
            ++entityCount;
        } else if (snapshot.bomb.dropped) {
            if (buildLegacyPayload) {
                live["m_bomb"] = BuildLegacyBombJson(LegacyBombJsonState {
                    .sequence = frameSeq,
                    .timestampMs = captureTimeMs,
                    .position = snapshot.bomb.position,
                    .dropped = true
                });
            }
            compactBomb.clear();
            compactBomb.push_back('[');
            AppendJsonInt(compactBomb, kBombFlagDropped);
            compactBomb.push_back(',');
            if (IsValidWorldVec(snapshot.bomb.position))
                AppendJsonVec3(compactBomb, snapshot.bomb.position);
            else
                compactBomb += "null";
            compactBomb += ",0,40,0,10]";
            ++entityCount;
        }

        {
            auto worldGrenades = nlohmann::json::array();
            for (int i = 0; i < snapshot.worldMarkerCount; ++i) {
                const auto& wm = snapshot.worldMarkers[i];
                if (!IsValidWorldVec(wm.position))
                    continue;
                const char* typeStr = "unknown";
                switch (wm.type) {
                case 1: typeStr = "smoke"; break;
                case 2: typeStr = "inferno"; break;
                case 3: typeStr = "decoy"; break;
                case 4: typeStr = "explosive"; break;
                default: continue;
                }
                if (buildLegacyPayload) {
                    worldGrenades.push_back({
                        {"type", typeStr},
                        {"position", {{"x", wm.position.x}, {"y", wm.position.y}, {"z", wm.position.z}}},
                        {"life", wm.lifeRemainingSec}
                    });
                }
                if (!firstCompactWorld)
                    compactWorld.push_back(',');
                firstCompactWorld = false;
                compactWorld.push_back('[');
                AppendJsonInt(compactWorld, wm.type);
                compactWorld.push_back(',');
                AppendJsonVec3(compactWorld, wm.position);
                compactWorld.push_back(',');
                AppendJsonFloat(compactWorld, wm.lifeRemainingSec);
                compactWorld.push_back(']');
            }
            if (buildLegacyPayload)
                live["m_world_grenades"] = worldGrenades;
        }
        compactWorld.push_back(']');

        if (IsFiniteVec(snapshot.localPos)) {
            const std::string localName = SafePlayerName(snapshot.localName, sizeof(snapshot.localName));
            const std::string localDisplayName = localName.empty() ? "Local Player" : localName;
            if (buildLegacyPayload) {
                nlohmann::json me;
                me["m_idx"] = 0;
                me["m_name"] = localDisplayName;
                me["m_team"] = snapshot.localTeam;
                me["m_color"] = 0;
                me["m_is_dead"] = snapshot.localIsDead;
                me["m_eye_angle"] = snapshot.localYaw;
                me["m_position"] = {
                    {"x", snapshot.localPos.x},
                    {"y", snapshot.localPos.y},
                    {"z", snapshot.localPos.z}
                };
                me["m_health"] = snapshot.localHealth;
                me["m_armor"] = snapshot.localArmor;
                me["m_money"] = snapshot.localMoney;
                me["m_ping"] = 0;
                me["m_scoped"] = false;
                me["m_flashed"] = false;
                me["m_defusing"] = false;
                me["m_has_defuser"] = snapshot.localHasDefuser;
                me["m_has_bomb"] = snapshot.localHasBomb;
                me["m_weapon_id"] = snapshot.localWeaponId;
                me["m_weapon"] = WeaponVisualKeyOrEmpty(snapshot.localWeaponId);
                me["m_ammo_clip"] = snapshot.localAmmoClip;
                {
                    auto grenades = nlohmann::json::array();
                    for (int g = 0; g < snapshot.localGrenadeCount; ++g)
                        grenades.push_back(WeaponVisualKeyOrEmpty(snapshot.localGrenadeIds[g]));
                    me["m_grenades"] = grenades;
                }
                me["m_model_name"] = TeamDefaultModelName(snapshot.localTeam);
                me["m_seq"] = frameSeq;
                me["m_ts"] = snapshot.localPosUpdatedAtUs / 1000;
                me["m_steam_id"] = "local";
                me["steamid"] = "local";
                me["m_is_local"] = true;
                live["m_players"].push_back(me);
            }
            uint32_t playerFlags = kPlayerFlagLocal;
            if (snapshot.localIsDead)
                playerFlags |= kPlayerFlagDead;
            if (snapshot.localHasDefuser)
                playerFlags |= kPlayerFlagHasDefuser;
            if (snapshot.localHasBomb)
                playerFlags |= kPlayerFlagHasBomb;
            appendCompactPlayer(
                compactPlayers,
                firstCompactPlayer,
                0,
                localDisplayName,
                snapshot.localTeam,
                playerFlags,
                snapshot.localYaw,
                snapshot.localPos,
                snapshot.localHealth,
                snapshot.localArmor,
                snapshot.localMoney,
                0,
                snapshot.localWeaponId,
                snapshot.localAmmoClip,
                snapshot.localGrenadeIds,
                snapshot.localGrenadeCount,
                0.0f,
                0.0f,
                snapshot.localPosUpdatedAtUs / 1000);
            ++entityCount;
        }

        for (size_t slot = 0; slot < snapshot.players.size(); ++slot) {
            const auto& player = snapshot.players[slot];
            if (!HasPlayerRosterData(player))
                continue;

            const std::string playerName = SafePlayerName(player.name, sizeof(player.name));
            if (buildLegacyPayload) {
                nlohmann::json row;
                row["m_idx"] = static_cast<int>(slot) + 1;
                row["m_name"] = playerName;
                row["m_team"] = player.team;
                row["m_color"] = static_cast<int>(slot % 6);
                row["m_is_dead"] = (player.health <= 0);
                row["m_eye_angle"] = player.eyeYaw;
                row["m_position"] = IsFiniteVec(player.position) ? nlohmann::json{
                    {"x", player.position.x},
                    {"y", player.position.y},
                    {"z", player.position.z}
                } : nlohmann::json(nullptr);
                row["m_health"] = player.health;
                row["m_armor"] = player.armor;
                row["m_money"] = player.money;
                row["m_ping"] = player.ping;
                row["m_scoped"] = player.scoped;
                row["m_flashed"] = player.flashed;
                row["m_defusing"] = player.defusing;
                row["m_has_defuser"] = player.hasDefuser;
                row["m_has_bomb"] = player.hasBomb;
                row["m_weapon_id"] = player.weaponId;
                row["m_weapon"] = WeaponVisualKeyOrEmpty(player.weaponId);
                row["m_ammo_clip"] = player.ammoClip;
                {
                    auto grenades = nlohmann::json::array();
                    for (int g = 0; g < player.grenadeCount; ++g)
                        grenades.push_back(WeaponVisualKeyOrEmpty(player.grenadeIds[g]));
                    row["m_grenades"] = grenades;
                }
                row["m_velocity"] = {
                    {"x", player.velocity.x},
                    {"y", player.velocity.y}
                };
                row["m_model_name"] = TeamDefaultModelName(player.team);
                row["m_seq"] = frameSeq;
                row["m_ts"] = player.coreUpdatedAtUs / 1000;
                row["m_identity"] = player.pawnHandle;
                row["m_steam_id"] = BuildPlayerSteamId(static_cast<int>(slot));
                row["steamid"] = row["m_steam_id"];
                row["m_is_local"] = false;
                live["m_players"].push_back(row);
            }
            uint32_t playerFlags = 0;
            if (player.health <= 0)
                playerFlags |= kPlayerFlagDead;
            if (player.scoped)
                playerFlags |= kPlayerFlagScoped;
            if (player.flashed)
                playerFlags |= kPlayerFlagFlashed;
            if (player.defusing)
                playerFlags |= kPlayerFlagDefusing;
            if (player.hasDefuser)
                playerFlags |= kPlayerFlagHasDefuser;
            if (player.hasBomb)
                playerFlags |= kPlayerFlagHasBomb;
            appendCompactPlayer(
                compactPlayers,
                firstCompactPlayer,
                static_cast<int>(slot) + 1,
                playerName,
                player.team,
                playerFlags,
                player.eyeYaw,
                player.position,
                player.health,
                player.armor,
                player.money,
                player.ping,
                player.weaponId,
                player.ammoClip,
                player.grenadeIds,
                player.grenadeCount,
                player.velocity.x,
                player.velocity.y,
                player.coreUpdatedAtUs / 1000);
            ++entityCount;
        }

        const auto legacyFrame = buildLegacyPayload ? std::make_shared<const std::string>(live.dump()) : nullptr;
        std::string payloadJsonV2;
        // Include the header and a comma plus up to 10 digits per ID.
        payloadJsonV2.reserve(256 + 11 * snapshot.players.size() + compactPlayers.size() + compactBomb.size() + compactWorld.size());
        payloadJsonV2 += "{\"v\":2,\"seq\":";
        AppendJsonInt(payloadJsonV2, frameSeq);
        payloadJsonV2 += ",\"sid\":";
        AppendJsonString(payloadJsonV2, streamSession);
        payloadJsonV2 += ",\"scene\":";
        AppendJsonInt(payloadJsonV2, snapshot.sceneSerial);
        payloadJsonV2 += ",\"scene_state\":";
        AppendJsonString(payloadJsonV2, sceneState);
        payloadJsonV2 += ",\"ids\":[0";
        for (const auto& player : snapshot.players) {
            payloadJsonV2.push_back(',');
            AppendJsonInt(payloadJsonV2, player.valid ? player.pawnHandle : 0u);
        }
        payloadJsonV2.push_back(']');
        payloadJsonV2 += ",\"ts\":";
        AppendJsonInt(payloadJsonV2, captureTimeMs);
        payloadJsonV2 += ",\"lang\":";
        AppendJsonString(payloadJsonV2, languageCode);
        payloadJsonV2 += ",\"map\":";
        AppendJsonString(payloadJsonV2, mapName);
        if (dynamicOverview.valid) {
            payloadJsonV2 += ",\"ov\":{\"x\":";
            AppendJsonFloat(payloadJsonV2, dynamicOverview.x);
            payloadJsonV2 += ",\"y\":";
            AppendJsonFloat(payloadJsonV2, dynamicOverview.y);
            payloadJsonV2 += ",\"scale\":";
            AppendJsonFloat(payloadJsonV2, dynamicOverview.scale);
            payloadJsonV2.push_back('}');
        }
        payloadJsonV2 += ",\"lt\":";
        AppendJsonInt(payloadJsonV2, snapshot.localTeam);
        payloadJsonV2 += ",\"p\":[";
        payloadJsonV2 += compactPlayers;
        payloadJsonV2 += "],\"b\":";
        payloadJsonV2 += compactBomb;
        payloadJsonV2 += ",\"w\":";
        payloadJsonV2 += compactWorld;
        payloadJsonV2.push_back('}');
        const auto compactFrame = std::make_shared<const std::string>(std::move(payloadJsonV2));
        const auto serializeEnd = std::chrono::steady_clock::now();
        const uint64_t serializeUs = static_cast<uint64_t>(
            std::chrono::duration_cast<std::chrono::microseconds>(serializeEnd - serializeStart).count());
        const size_t legacyPayloadBytes = legacyFrame ? legacyFrame->size() : 0;
        const size_t compactPayloadBytes = compactFrame->size();
        const size_t payloadBytes = compactPayloadBytes;
        const uint64_t previousPublishedSnapshotVersion = lastPublishedSnapshotVersion;
        const uint64_t previousPublishMs = lastPublishMs;
        // Player continuity is resolved per slot before publication. Never
        // freeze an entire available frame (including bomb/round transitions)
        // because a team disappeared or the current roster is empty.
        const uint64_t coalescedFrames =
            previousPublishedSnapshotVersion > 0 && snapshotVersion > previousPublishedSnapshotVersion + 1
                ? (snapshotVersion - previousPublishedSnapshotVersion - 1)
                : 0;
        const double sendHzSample =
            previousPublishMs > 0 && nowMs > previousPublishMs
                ? (1000.0 / static_cast<double>(nowMs - previousPublishMs))
                : (1000.0 / static_cast<double>(std::max(1, nextWaitMs)));
        uint64_t publishedPayloadVersion = 0;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (legacyFrame)
                latestPayloadJson_ = legacyFrame;
            latestPayloadJsonV2_ = compactFrame;
            publishedPayloadVersion = ++latestPayloadVersion_;
            stats_.lastUpdateUnixMs = unixNowMs;
            stats_.lastPayloadRows = entityCount;
            stats_.lastPayloadBytes = payloadBytes;
            stats_.lastLegacyPayloadBytes = legacyPayloadBytes;
            stats_.lastCompactPayloadBytes = compactPayloadBytes;
            stats_.avgPayloadBytes = Ema(stats_.avgPayloadBytes, static_cast<double>(payloadBytes), 0.08);
            stats_.maxPayloadBytes = std::max(stats_.maxPayloadBytes, payloadBytes);
            stats_.targetHz = 1000.0 / static_cast<double>(std::max(1, nextWaitMs));
            stats_.sendHz = Ema(stats_.sendHz, sendHzSample, 0.12);
            stats_.serializeUsAvg = Ema(stats_.serializeUsAvg, static_cast<double>(serializeUs), 0.12);
            stats_.serializeUsPeak = std::max(stats_.serializeUsPeak, serializeUs);
            stats_.coalescedFrames += coalescedFrames;
            stats_.activeMap = mapName;
            stats_.statusText = stats_.serverListening
                ? (entityCount > 0 ? ("Serving " + mapName) : "Server ready, waiting for entities")
                : "Waiting for HTTP listener";
            ++stats_.sentPackets;
        }
        lastPublishedSnapshotVersion = snapshotVersion;
        lastPublishedSnapshotExpired = snapshotExpired;
        lastPublishedLanguageCode = languageCode;
        lastPublishMs = nowMs;
        const uint64_t publishIntervalMs = static_cast<uint64_t>(std::max(1, nextWaitMs));
        earliestPublishMs = !publicationStateChanged && earliestPublishMs > 0 &&
            nowMs >= earliestPublishMs && nowMs - earliestPublishMs < publishIntervalMs
                ? earliestPublishMs + publishIntervalMs : nowMs + publishIntervalMs;
        payloadCv_.notify_all();
        broadcastPayloadIfChanged(publishedPayloadVersion, legacyFrame ? *legacyFrame : noLegacyPayload, *compactFrame);
    }
