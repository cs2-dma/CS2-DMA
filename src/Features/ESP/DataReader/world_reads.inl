    
    bool worldScanFoundC4 = false;
    uintptr_t worldScanC4Entity = 0;
    uintptr_t worldScanPlantedC4Entity = 0;
    Vector3 worldScanC4Pos = {};
    uint64_t worldScanC4PositionUs = 0;
    int worldScanC4OwnerIdx = -1;
    bool worldScanC4OwnerAlive = false;
    bool worldScanC4OwnerNearby = false;
    bool worldScanC4NoOwner = false;
    bool worldScanC4Dormant = false;
    bool worldScanC4ReadIncomplete = false;
    uint32_t worldScanC4DropTick = 0;
    int worldScanC4Score = (std::numeric_limits<int>::min)();
    const int worldSignOnState = s_engineSignOnState.load(std::memory_order_relaxed);
    const bool liveWorldContext =
        s_engineInGame.load(std::memory_order_relaxed) &&
        !s_engineMenu.load(std::memory_order_relaxed) &&
        worldSignOnState == 6;

    const bool kDebugWorldUtility =
        narrowDebug.Enabled(esp::diagnostics::kNarrowDebugWorld);
    const bool wantsDroppedItemMarkers = wantsEspItem;
    
    
    
    
    
    const bool wantsWorldProjectiles = wantsEspWorld && wantsEspWorldProjectiles;
    const bool wantsWorldUtilityMarkers = wantsEspWorld || webRadarDemandActive;
    const bool wantsWorldUtilityData = wantsWorldUtilityMarkers || wantsWorldProjectiles;
    const bool wantsBombConsumers = wantsEspBombInfo || wantsRadarShowBomb || webRadarDemandActive;
    const bool plantedBombRescueNeeded =
        wantsBombConsumers && bombPlantedByRules &&
        (!s_bombState.planted || !s_bombState.ticking || !isValidWorldPos(s_bombState.position));
    const bool wantsWorldIdentityData =
        wantsWorldUtilityData || wantsDroppedItemMarkers || plantedBombRescueNeeded;
    const bool wantsWorldOwnerHandles =
        wantsWorldProjectiles ||
        wantsDroppedItemMarkers ||
        wantsBombConsumers;
    bool worldScanAttempted = false;
    bool worldScanOk = false;
    uint64_t worldMarkerReadGapHolds = 0;
    uint64_t worldMarkerCapacityDrops = 0;
    uint64_t worldPositionReadMisses = 0;
    static int s_worldBombCandidateSlots[8] = {};
    static uint8_t s_worldBombCandidateSlotCount = 0;

    #include "world_parts/world_domain_scheduler.inl"
    if (shouldScanWorld && entityList && ofs.CGameSceneNode_m_vecAbsOrigin > 0 && highestEntityIndex >= esp::data::kFirstWorldEntitySlot) {
        if (reservedWorldLane && heavyWorldScanDue)
            s_worldReadScheduleStats[esp::data::WorldReservedScans].fetch_add(1, std::memory_order_relaxed);
        if (worldUrgentNow && optionalWorldLaneCollision)
            s_worldReadScheduleStats[esp::data::WorldUrgentCollisions].fetch_add(1, std::memory_order_relaxed);
        if (forceBombWorldDiscovery)
            s_lastWorldBombDiscoveryAttemptUs = nowUs;
        static bool s_warnedSmokeTickOffset = false;
        static bool s_warnedSmokeActiveOffset = false;
        static bool s_warnedInfernoTickOffset = false;
        static bool s_warnedDecoyTickOffset = false;
        static bool s_warnedExplodeTickOffset = false;
        if (ofs.C_SmokeGrenadeProjectile_m_nSmokeEffectTickBegin <= 0 && !s_warnedSmokeTickOffset) {
            s_warnedSmokeTickOffset = true;
            logUpdateDataIssue("scatter_20", "missing_offset_smoke_tick_begin");
        }
        if (ofs.C_SmokeGrenadeProjectile_m_bDidSmokeEffect <= 0 && !s_warnedSmokeActiveOffset) {
            s_warnedSmokeActiveOffset = true;
            logUpdateDataIssue("scatter_20", "missing_offset_smoke_active_flag");
        }
        if (ofs.C_Inferno_m_nFireEffectTickBegin <= 0 && !s_warnedInfernoTickOffset) {
            s_warnedInfernoTickOffset = true;
            logUpdateDataIssue("scatter_20", "missing_offset_inferno_tick_begin");
        }
        if (ofs.C_DecoyProjectile_m_nDecoyShotTick <= 0 && !s_warnedDecoyTickOffset) {
            s_warnedDecoyTickOffset = true;
            logUpdateDataIssue("scatter_20", "missing_offset_decoy_tick_begin");
        }
        if (ofs.C_BaseCSGrenadeProjectile_m_nExplodeEffectTickBegin <= 0 && !s_warnedExplodeTickOffset) {
            s_warnedExplodeTickOffset = true;
            logUpdateDataIssue("scatter_20", "missing_offset_explode_tick_begin");
        }

        QueryThreadCycleTime(GetCurrentThread(), &worldBeginCycles);
        worldPass.sinceUs = _stageBoneEnd;
        worldPass.Step(WorldPhase::Primary, TickNowUs());
        #include "world_parts/world_read_context.inl"

        
        const bool shouldReadWorldUtilityDetails =
            worldDomainActiveUtilityDue &&
            (!heavyWorldCadence || (nowUs - s_lastWorldUtilityDetailScanUs) >= effectiveWorldUtilityDetailIntervalUs);
        const bool shouldReadWorldIdentityProbeDetails =
            (worldDomainActiveUtilityDue || worldDomainDroppedItemsDue ||
                (plantedBombRescueNeeded && worldDomainBombRescueDue)) &&
            (!heavyWorldCadence ||
             (nowUs - s_lastWorldUtilityProbeScanUs) >=
                 effectiveWorldUtilityProbeIntervalUs);

        
        
        
        
        
        static uintptr_t s_cachedWorldSceneNodes[kMaxTrackedWorldEntities + 1] = {};
        static uintptr_t s_cachedWorldIdentities[kMaxTrackedWorldEntities + 1] = {};
        static uintptr_t s_cachedWorldDesignerNamePtrs[kMaxTrackedWorldEntities + 1] = {};
        static uintptr_t s_cachedWorldNullNodeRefs[kMaxTrackedWorldEntities + 1] = {};
        static uint64_t s_cachedWorldNullNodeAtUs[kMaxTrackedWorldEntities + 1] = {};
        static uint8_t s_cachedWorldConfirmedIrrelevant[kMaxTrackedWorldEntities + 1] = {};
        static uint32_t s_cachedWorldOwnerHandles[kMaxTrackedWorldEntities + 1] = {};
        static uint8_t s_cachedWorldOwnerEvidence[kMaxTrackedWorldEntities + 1] = {};
        static uint64_t s_cachedWorldOwnerSampleUs[kMaxTrackedWorldEntities + 1] = {};
        static Vector3 s_cachedWorldPositions[kMaxTrackedWorldEntities + 1] = {};
        static uint64_t s_cachedWorldPositionSampleUs[kMaxTrackedWorldEntities + 1] = {};
        static uint64_t s_worldIdentityRetryUs[kMaxTrackedWorldEntities + 1] = {};
        static uint64_t s_cachedWorldUnspecifiedFirstSeenUs[kMaxTrackedWorldEntities + 1] = {};
        static uint64_t s_cachedWorldUnspecifiedLastProbeUs[kMaxTrackedWorldEntities + 1] = {};
        static uint64_t s_lastUnspecifiedEntitySeenUs = 0;
        static uint32_t s_worldIdentityValidationCursor = 0;
        static uint64_t s_worldDetailCacheResetSerial = 0;
        {
            const uint64_t detailResetSerial = s_worldDataCacheEpoch;
            if (s_worldDetailCacheResetSerial != detailResetSerial) {
                s_worldDetailCacheResetSerial = detailResetSerial;
                memset(s_cachedWorldSceneNodes, 0, sizeof(s_cachedWorldSceneNodes));
                memset(s_cachedWorldIdentities, 0, sizeof(s_cachedWorldIdentities));
                memset(s_cachedWorldDesignerNamePtrs, 0, sizeof(s_cachedWorldDesignerNamePtrs));
                memset(s_cachedWorldNullNodeRefs, 0, sizeof(s_cachedWorldNullNodeRefs));
                memset(s_cachedWorldNullNodeAtUs, 0, sizeof(s_cachedWorldNullNodeAtUs));
                memset(s_cachedWorldConfirmedIrrelevant, 0, sizeof(s_cachedWorldConfirmedIrrelevant));
                memset(s_cachedWorldOwnerHandles, 0, sizeof(s_cachedWorldOwnerHandles));
                memset(s_cachedWorldOwnerEvidence, 0, sizeof(s_cachedWorldOwnerEvidence));
                memset(s_cachedWorldOwnerSampleUs, 0, sizeof(s_cachedWorldOwnerSampleUs));
                memset(s_cachedWorldPositions, 0, sizeof(s_cachedWorldPositions));
                memset(s_cachedWorldPositionSampleUs, 0, sizeof(s_cachedWorldPositionSampleUs));
                memset(s_worldIdentityRetryUs, 0, sizeof(s_worldIdentityRetryUs));
                memset(s_cachedWorldUnspecifiedFirstSeenUs, 0, sizeof(s_cachedWorldUnspecifiedFirstSeenUs));
                memset(s_cachedWorldUnspecifiedLastProbeUs, 0, sizeof(s_cachedWorldUnspecifiedLastProbeUs));
                s_lastUnspecifiedEntitySeenUs = 0;
                s_worldIdentityValidationCursor = 0;
            }
        }

        auto rememberEntityClass = [&](uint32_t subclassId, esp::data::WorldEntityClass entityClass) {
            if (subclassId == 0u || entityClass == esp::data::WorldEntityClass::Unknown)
                return;
            switch (entityClass) {
            case esp::data::WorldEntityClass::SmokeProjectile:
                rememberTrackedSubclass(s_worldSmokeSubclassIds, subclassId);
                break;
            case esp::data::WorldEntityClass::Inferno:
                rememberTrackedSubclass(s_worldInfernoSubclassIds, subclassId);
                break;
            case esp::data::WorldEntityClass::DecoyProjectile:
                rememberTrackedSubclass(s_worldDecoySubclassIds, subclassId);
                break;
            case esp::data::WorldEntityClass::HeProjectile:
                rememberTrackedSubclass(s_worldHeSubclassIds, subclassId);
                break;
            case esp::data::WorldEntityClass::MolotovProjectile:
                rememberTrackedSubclass(s_worldMolotovSubclassIds, subclassId);
                break;
            default:
                break;
            }
        };

        auto queueSmokeStateReads = [&](int idx, uintptr_t ent) {
            if (ofs.C_SmokeGrenadeProjectile_m_nSmokeEffectTickBegin > 0)
                mem.AddScatterReadRequest(handle, ent + ofs.C_SmokeGrenadeProjectile_m_nSmokeEffectTickBegin, &worldSmokeTick[idx], sizeof(int), &worldSmokeTickReadBytes[idx]);
            if (ofs.C_SmokeGrenadeProjectile_m_bDidSmokeEffect > 0)
                mem.AddScatterReadRequest(handle, ent + ofs.C_SmokeGrenadeProjectile_m_bDidSmokeEffect, &worldSmokeActive[idx], sizeof(uint8_t), &worldSmokeActiveReadBytes[idx]);
            if (ofs.C_SmokeGrenadeProjectile_m_bSmokeVolumeDataReceived > 0)
                mem.AddScatterReadRequest(handle, ent + ofs.C_SmokeGrenadeProjectile_m_bSmokeVolumeDataReceived, &worldSmokeVolumeDataReceived[idx], sizeof(uint8_t), &worldSmokeVolumeReadBytes[idx]);
            if (ofs.C_SmokeGrenadeProjectile_m_bSmokeEffectSpawned > 0)
                mem.AddScatterReadRequest(handle, ent + ofs.C_SmokeGrenadeProjectile_m_bSmokeEffectSpawned, &worldSmokeEffectSpawned[idx], sizeof(uint8_t), &worldSmokeSpawnedReadBytes[idx]);
        };
        auto queueInfernoStateReads = [&](int idx, uintptr_t ent) {
            if (ofs.C_Inferno_m_nFireEffectTickBegin > 0)
                mem.AddScatterReadRequest(handle, ent + ofs.C_Inferno_m_nFireEffectTickBegin, &worldInfernoTick[idx], sizeof(int), &worldInfernoTickReadBytes[idx]);
            if (ofs.C_Inferno_m_nFireLifetime > 0)
                mem.AddScatterReadRequest(handle, ent + ofs.C_Inferno_m_nFireLifetime, &worldInfernoLife[idx], sizeof(float), &worldInfernoLifeReadBytes[idx]);
            if (ofs.C_Inferno_m_fireCount > 0)
                mem.AddScatterReadRequest(handle, ent + ofs.C_Inferno_m_fireCount, &worldInfernoFireCount[idx], sizeof(int), &worldInfernoFireCountReadBytes[idx]);
            if (ofs.C_Inferno_m_bInPostEffectTime > 0)
                mem.AddScatterReadRequest(handle, ent + ofs.C_Inferno_m_bInPostEffectTime, &worldInfernoInPostEffect[idx], sizeof(uint8_t), &worldInfernoPostEffectReadBytes[idx]);
        };
        auto queueDecoyStateReads = [&](int idx, uintptr_t ent) {
            if (ofs.C_DecoyProjectile_m_nDecoyShotTick > 0)
                mem.AddScatterReadRequest(handle, ent + ofs.C_DecoyProjectile_m_nDecoyShotTick, &worldDecoyTick[idx], sizeof(int), &worldDecoyTickReadBytes[idx]);
            if (ofs.C_DecoyProjectile_m_nClientLastKnownDecoyShotTick > 0)
                mem.AddScatterReadRequest(handle, ent + ofs.C_DecoyProjectile_m_nClientLastKnownDecoyShotTick, &worldDecoyClientTick[idx], sizeof(int), &worldDecoyClientTickReadBytes[idx]);
        };
        auto queueExplosionStateRead = [&](int idx, uintptr_t ent) {
            if (ofs.C_BaseCSGrenadeProjectile_m_nExplodeEffectTickBegin > 0)
                mem.AddScatterReadRequest(handle, ent + ofs.C_BaseCSGrenadeProjectile_m_nExplodeEffectTickBegin, &worldExplodeTick[idx], sizeof(int), &worldExplodeTickReadBytes[idx]);
        };

        auto queueUtilityReads = [&](int idx, uintptr_t ent, uint16_t itemId, uint32_t subclassId, uint8_t classKind) {
            const auto exactClass = static_cast<esp::data::WorldEntityClass>(classKind);
            if (exactClass == esp::data::WorldEntityClass::DroppedWeapon)
                return;
            const bool isSmokeGrenade = (itemId == 45);
            const bool isMolotovGrenade = (itemId == 46);
            const bool isIncendiaryGrenade = (itemId == 48);
            const bool isInfernoGrenade = isMolotovGrenade || isIncendiaryGrenade;
            const bool isDecoyGrenade = (itemId == 47);
            const bool isHeGrenade = (itemId == 44);
            const bool knownSmokeSubclass =
                exactClass == esp::data::WorldEntityClass::SmokeProjectile ||
                hasTrackedSubclass(s_worldSmokeSubclassIds, subclassId);
            const bool knownDecoySubclass =
                exactClass == esp::data::WorldEntityClass::DecoyProjectile ||
                hasTrackedSubclass(s_worldDecoySubclassIds, subclassId);
            const bool knownHeSubclass =
                exactClass == esp::data::WorldEntityClass::HeProjectile ||
                hasTrackedSubclass(s_worldHeSubclassIds, subclassId);
            const bool knownMolotovProjectileSubclass =
                exactClass == esp::data::WorldEntityClass::MolotovProjectile ||
                hasTrackedSubclass(s_worldMolotovSubclassIds, subclassId);

            if (isSmokeGrenade || knownSmokeSubclass) {
                queueSmokeStateReads(idx, ent);
                if (ofs.C_BaseEntity_m_vecVelocity > 0 && wantsWorldProjectiles)
                    mem.AddScatterReadRequest(handle, ent + ofs.C_BaseEntity_m_vecVelocity, &worldVelocities[idx], sizeof(Vector3), &worldVelocityReadBytes[idx]);
            }
            if (ofs.C_BaseEntity_m_vecVelocity > 0 &&
                wantsWorldProjectiles &&
                (isInfernoGrenade || knownMolotovProjectileSubclass))
                mem.AddScatterReadRequest(handle, ent + ofs.C_BaseEntity_m_vecVelocity, &worldVelocities[idx], sizeof(Vector3), &worldVelocityReadBytes[idx]);
            if (isDecoyGrenade || knownDecoySubclass) {
                queueDecoyStateReads(idx, ent);
                if (ofs.C_BaseEntity_m_vecVelocity > 0 && wantsWorldProjectiles)
                    mem.AddScatterReadRequest(handle, ent + ofs.C_BaseEntity_m_vecVelocity, &worldVelocities[idx], sizeof(Vector3), &worldVelocityReadBytes[idx]);
            }
            if (isHeGrenade || knownHeSubclass)
                queueExplosionStateRead(idx, ent);
        };

        
        int cachedIdentityRefreshCount = 0;
        int cachedIdentityRetryCount = 0;
        int cachedUnknownIdentityRefreshCount = 0;
        constexpr int kMaxWorldIdentityRefreshesPerScan = 12;
        constexpr uint64_t kUnknownIdentityRetryIntervalUs = 1000000u;
        constexpr uint64_t kPendingDroppedIdentityRetryIntervalUs = 200000u;
        constexpr uint64_t kKnownIdentityValidationIntervalUs = 250000u;

        
        
        static thread_local uint8_t s_positionReadAttemptedMask[kMaxTrackedWorldEntities + 1];
        static thread_local uint8_t s_identityRefreshMask[kMaxTrackedWorldEntities + 1];
        std::memset(s_positionReadAttemptedMask, 0, sizeof(s_positionReadAttemptedMask));
        std::memset(s_identityRefreshMask, 0, sizeof(s_identityRefreshMask));

        
        
        
        
        
        {
            
            constexpr int kMaxPagesPerBlock = 17;
            constexpr int kSlotPageCount = kMaxTrackedWorldBlocks * kMaxPagesPerBlock;
            struct SlotPageRead {
                std::array<std::byte, esp::data::kWorldSlotPageBytes> data;
                DWORD completed;
            };
            static thread_local SlotPageRead slotPageReads[kSlotPageCount];
            std::array<esp::data::WorldSlotPageSpan, kSlotPageCount> slotSpans{};
            std::array<size_t, kSlotPageCount> spanSizes{};
            const bool canBatchSlots = worldCandidateCount >= 32 &&
                s_activeEntitySlotSize >= 0x70 && s_activeEntitySlotSize <= 0x78 &&
                (s_activeEntitySlotSize % sizeof(uintptr_t)) == 0;
            auto slotAddress = [&](int idx) -> uintptr_t {
                const int b = idx >> 9;
                return b < s_cachedWorldBlockCount && s_cachedWorldBlocks[b] != 0
                    ? app::memory_address::SanitizeGamePointer(
                        s_cachedWorldBlocks[b] + s_activeEntitySlotSize * (idx & kEntitySlotMask)) : 0;
            };
            auto slotPageKey = [&](int idx, uintptr_t address) {
                const int b = idx >> 9;
                const auto page = address / esp::data::kWorldSlotPageBytes -
                    s_cachedWorldBlocks[b] / esp::data::kWorldSlotPageBytes;
                return b * kMaxPagesPerBlock + static_cast<int>(page);
            };
            if (canBatchSlots) {
                for (int c = 0; c < worldCandidateCount; ++c) {
                    const int idx = s_worldCandidateIndices[c];
                    const auto address = slotAddress(idx);
                    if (app::memory_address::IsLikelyGamePointer(address))
                        slotSpans[slotPageKey(idx, address)].Include(address);
                }
                uint64_t pages = 0, collapsed = 0;
                for (int i = 0; i < kSlotPageCount; ++i) {
                    const auto size = slotSpans[i].Size();
                    if (!size) continue;
                    spanSizes[i] = size;
                    mem.AddScatterReadRequest(handle, slotSpans[i].first, slotPageReads[i].data.data(),
                        size, &slotPageReads[i].completed);
                    ++pages;
                    collapsed += slotSpans[i].count - 1u;
                }
                if (pages != 0) {
                    s_worldReadScheduleStats[esp::data::WorldPageSpans].fetch_add(pages, std::memory_order_relaxed);
                    s_worldReadScheduleStats[esp::data::WorldSlotsCollapsed].fetch_add(collapsed, std::memory_order_relaxed);
                }
            }

            for (int b = 0; b < blockCount; ++b) {
                mem.AddScatterReadRequest(
                    handle,
                    entityList + 0x10 + static_cast<uintptr_t>(b) * 8u,
                    &worldBlocks[b],
                    sizeof(uintptr_t),
                    &worldBlockReadBytes[b]);
            }

            
            for (int candidateIdx = 0; candidateIdx < worldCandidateCount; ++candidateIdx) {
                const int idx = s_worldCandidateIndices[candidateIdx];
                const auto address = slotAddress(idx);
                if (!address)
                    continue;
                if (canBatchSlots && spanSizes[slotPageKey(idx, address)] != 0)
                    continue;
                mem.AddScatterReadRequest(
                    handle,
                    address,
                    &worldEntities[idx],
                    sizeof(uintptr_t),
                    &worldEntityReadBytes[idx]);
            }

            
            
            
            const int cachedSlotCount = worldLimit - esp::data::kFirstWorldEntitySlot + 1;
            const int cachedReadStart = static_cast<int>(
                s_worldIdentityValidationCursor % static_cast<uint32_t>(cachedSlotCount));
            for (int candidateOrdinal = 0; candidateOrdinal < cachedSlotCount; ++candidateOrdinal) {
                const int idx = esp::data::kFirstWorldEntitySlot +
                    (cachedReadStart + candidateOrdinal) % cachedSlotCount;
                if (s_worldCandidateMask[idx] == 0u)
                    continue;
                const uintptr_t cachedEnt = s_worldEntityRefs[idx];
                if (!cachedEnt)
                    continue;
                const uintptr_t cachedSceneNode = s_cachedWorldSceneNodes[idx];
                const auto cachedNodeClass = static_cast<esp::data::WorldEntityClass>(s_worldEntityClassKinds[idx]);
                if (!cachedSceneNode && cachedNodeClass != esp::data::WorldEntityClass::Inferno &&
                    cachedNodeClass != esp::data::WorldEntityClass::SmokeProjectile)
                    continue;
                const uint16_t cachedItemId = s_worldEntityItemIds[idx];
                const uint32_t cachedSubclassId = s_worldEntitySubclassIds[idx];
                const uint8_t cachedClassKind = s_worldEntityClassKinds[idx];
                
                const auto cachedExactClass = static_cast<esp::data::WorldEntityClass>(cachedClassKind);
                const bool cachedKnownSmokeSubclass =
                    cachedExactClass == esp::data::WorldEntityClass::SmokeProjectile ||
                    hasTrackedSubclass(s_worldSmokeSubclassIds, cachedSubclassId);
                const bool cachedKnownDecoySubclass =
                    cachedExactClass == esp::data::WorldEntityClass::DecoyProjectile ||
                    hasTrackedSubclass(s_worldDecoySubclassIds, cachedSubclassId);
                const bool cachedKnownHeSubclass =
                    cachedExactClass == esp::data::WorldEntityClass::HeProjectile ||
                    hasTrackedSubclass(s_worldHeSubclassIds, cachedSubclassId);
                const bool cachedKnownInfernoSubclass =
                    cachedExactClass == esp::data::WorldEntityClass::Inferno ||
                    hasTrackedSubclass(s_worldInfernoSubclassIds, cachedSubclassId);
                const bool cachedKnownMolotovProjectileSubclass =
                    cachedExactClass == esp::data::WorldEntityClass::MolotovProjectile ||
                    hasTrackedSubclass(s_worldMolotovSubclassIds, cachedSubclassId);
                const bool cachedBombCandidate =
                    cachedItemId == kWeaponC4Id &&
                    worldDomainBombRescueDue;
                const bool cachedDroppedItemCandidate =
                    worldDomainDroppedItemsDue &&
                    esp::data::IsDroppedWorldItem(cachedItemId, cachedExactClass);
                const bool pendingDroppedIdentity = worldDomainDroppedItemsDue &&
                    cachedExactClass == esp::data::WorldEntityClass::Unknown &&
                    esp::weapons::IsDroppedWeaponItemId(cachedItemId);
                const bool cachedUtilityCandidate =
                    worldDomainActiveUtilityDue &&
                    (isUtilityWorldItemId(cachedItemId) ||
                     cachedKnownSmokeSubclass ||
                     cachedKnownDecoySubclass ||
                     cachedKnownHeSubclass ||
                     cachedKnownInfernoSubclass ||
                     cachedKnownMolotovProjectileSubclass ||
                     s_worldUtilityHasHistory[idx]);
                const bool cachedWeaponHeld =
                    cachedDroppedItemCandidate &&
                    !cachedBombCandidate &&
                    !cachedUtilityCandidate &&
                    ofs.C_BaseEntity_m_hOwnerEntity > 0 &&
                    static_cast<esp::data::WorldOwnerEvidence>(s_cachedWorldOwnerEvidence[idx]) ==
                        esp::data::WorldOwnerEvidence::Held &&
                    esp::data::IsWorldOwnerEvidenceFresh(
                        esp::data::WorldOwnerEvidence::Held,
                        s_cachedWorldOwnerSampleUs[idx], nowUs);
                const uint64_t knownValidationIntervalUs =
                    cachedWeaponHeld ? 1000000u : kKnownIdentityValidationIntervalUs;
                const bool cachedIdentityRetryDue =
                    esp::data::ShouldRetryWorldIdentity(
                        shouldReadWorldIdentityProbeDetails,
                        cachedItemId,
                        static_cast<esp::data::WorldEntityClass>(cachedClassKind),
                        wantsWorldIdentityData,
                        s_worldIdentityRetryUs[idx],
                        nowUs,
                        pendingDroppedIdentity ? kPendingDroppedIdentityRetryIntervalUs :
                            (s_cachedWorldConfirmedIrrelevant[idx] != 0u ? 5000000u :
                                kUnknownIdentityRetryIntervalUs)) ||
                    ((worldDomainDroppedItemsDue || worldDomainActiveUtilityDue || worldDomainSlowDiscoveryDue) &&
                     cachedExactClass != esp::data::WorldEntityClass::Unknown &&
                     (s_worldIdentityRetryUs[idx] == 0u || nowUs < s_worldIdentityRetryUs[idx] ||
                      nowUs - s_worldIdentityRetryUs[idx] >= knownValidationIntervalUs));
                const bool cachedIdentityRefreshCandidate =
                    cachedIdentityRetryDue &&
                    cachedIdentityRetryCount <
                        kMaxWorldIdentityRefreshesPerScan;
                if (!(cachedBombCandidate ||
                      cachedDroppedItemCandidate ||
                      cachedUtilityCandidate ||
                      cachedIdentityRefreshCandidate))
                    continue;

                
                if ((cachedBombCandidate || (cachedDroppedItemCandidate && !cachedWeaponHeld) || cachedUtilityCandidate) &&
                    ofs.CGameSceneNode_m_vecAbsOrigin > 0 && isLikelyGamePointer(cachedSceneNode)) {
                    mem.AddScatterReadRequest(
                        handle,
                        cachedSceneNode + ofs.CGameSceneNode_m_vecAbsOrigin,
                        &worldPositions[idx],
                        sizeof(Vector3),
                        &worldPositionReadBytes[idx]);
                    s_positionReadAttemptedMask[idx] = 1u;
                }
                // Revalidate cached coordinate owners in the existing batch. A
                // stable entity address does not guarantee a stable scene node.
                if ((cachedBombCandidate || (cachedDroppedItemCandidate && !cachedWeaponHeld) ||
                     (cachedUtilityCandidate && shouldReadWorldUtilityDetails)) &&
                    ofs.C_BaseEntity_m_pGameSceneNode > 0) {
                    worldSceneNodeRefreshRequested[idx] = 1u;
                    mem.AddScatterReadRequest(
                        handle,
                        cachedEnt + ofs.C_BaseEntity_m_pGameSceneNode,
                        &worldSceneNodes[idx],
                        sizeof(uintptr_t),
                        &worldSceneNodeReadBytes[idx]);
                }
                if (cachedBombCandidate && ofs.CGameSceneNode_m_bDormant > 0) {
                    mem.AddScatterReadRequest(
                        handle,
                        cachedSceneNode + ofs.CGameSceneNode_m_bDormant,
                        &worldDormantFlags[idx],
                        sizeof(uint8_t),
                        &worldDormantReadBytes[idx]);
                }
                if ((cachedDroppedItemCandidate || needsWorldOwnerRefreshForItemId(cachedItemId) ||
                     (wantsWorldProjectiles && cachedUtilityCandidate)) &&
                    ofs.C_BaseEntity_m_hOwnerEntity > 0) {
                    mem.AddScatterReadRequest(
                        handle,
                        cachedEnt + ofs.C_BaseEntity_m_hOwnerEntity,
                        &worldOwnerHandles[idx],
                        sizeof(uint32_t),
                        &worldOwnerReadBytes[idx]);
                }
                if (cachedBombCandidate && ofs.C_CSWeaponBase_m_nDropTick > 0) {
                    mem.AddScatterReadRequest(
                        handle,
                        cachedEnt + ofs.C_CSWeaponBase_m_nDropTick,
                        &worldDropTicks[idx],
                        sizeof(uint32_t),
                        &worldDropTickReadBytes[idx]);
                }
                if (cachedBombCandidate || (cachedDroppedItemCandidate && !cachedWeaponHeld)) {
                    mem.AddScatterReadRequest(
                        handle,
                        cachedSceneNode + 0x10u,
                        &worldTransformPositions[idx],
                        sizeof(Vector3),
                        &worldTransformPositionReadBytes[idx]);
                }

                
                if (shouldReadWorldUtilityDetails) {
                    const bool isUtility =
                        isUtilityWorldItemId(cachedItemId) ||
                        cachedKnownSmokeSubclass ||
                        cachedKnownDecoySubclass ||
                        cachedKnownHeSubclass ||
                        cachedKnownInfernoSubclass ||
                        cachedKnownMolotovProjectileSubclass;
                    if (isUtility)
                        queueUtilityReads(idx, cachedEnt, cachedItemId, cachedSubclassId, cachedClassKind);
                }

                
                if (cachedIdentityRefreshCandidate) {
                    s_identityRefreshMask[idx] = 1u;
                    s_worldIdentityRetryUs[idx] = nowUs;
                    ++cachedIdentityRetryCount;
                    if (cachedExactClass == esp::data::WorldEntityClass::Unknown)
                        ++cachedUnknownIdentityRefreshCount;
                    if (worldDomainDroppedItemsDue || worldDomainSlowDiscoveryDue)
                        s_worldIdentityValidationCursor = static_cast<uint32_t>(
                            (idx + 1 - esp::data::kFirstWorldEntitySlot) % cachedSlotCount);
                    if (ofs.C_BaseEntity_m_nSubclassID > 0) {
                        mem.AddScatterReadRequest(
                            handle,
                            cachedEnt + ofs.C_BaseEntity_m_nSubclassID,
                            &worldSubclassIds[idx],
                            sizeof(uint32_t),
                            &worldSubclassReadBytes[idx]);
                    }
                    if ((cachedExactClass == esp::data::WorldEntityClass::Unknown ||
                         cachedExactClass == esp::data::WorldEntityClass::DroppedWeapon) &&
                        ofs.C_EconEntity_m_AttributeManager > 0 &&
                        ofs.C_AttributeContainer_m_Item > 0 &&
                        ofs.C_EconItemView_m_iItemDefinitionIndex > 0) {
                        const uintptr_t itemDefAddress =
                            cachedEnt + ofs.C_EconEntity_m_AttributeManager +
                            ofs.C_AttributeContainer_m_Item +
                            ofs.C_EconItemView_m_iItemDefinitionIndex;
                        mem.AddScatterReadRequest(
                            handle,
                            itemDefAddress,
                            &worldItemDefs[idx],
                            sizeof(uint16_t),
                            &worldItemDefReadBytes[idx]);
                    }
                    if (ofs.CEntityInstance_m_pEntity > 0) {
                        mem.AddScatterReadRequest(
                            handle,
                            cachedEnt + ofs.CEntityInstance_m_pEntity,
                            &worldIdentities[idx],
                            sizeof(uintptr_t),
                            &worldIdentityReadBytes[idx]);
                        if (wantsWorldIdentityData && ofs.CEntityIdentity_m_designerName > 0 &&
                            isLikelyGamePointer(s_cachedWorldIdentities[idx])) {
                            mem.AddScatterReadRequest(
                                handle,
                                s_cachedWorldIdentities[idx] + ofs.CEntityIdentity_m_designerName,
                                &worldDesignerNamePtrs[idx],
                                sizeof(uintptr_t),
                                &worldDesignerNamePtrReadBytes[idx]);
                            if (esp::data::IsWorldDesignerNamePointerSample(
                                    s_cachedWorldDesignerNamePtrs[idx], sizeof(uintptr_t))) {
                                mem.AddScatterReadRequest(
                                    handle,
                                    s_cachedWorldDesignerNamePtrs[idx],
                                    worldDesignerNames[idx],
                                    sizeof(worldDesignerNames[idx]) - 1u,
                                    &worldDesignerNameReadBytes[idx]);
                            }
                        }
                        ++cachedIdentityRefreshCount;
                    }
                }
            }

            
            worldScanAttempted = true;
            const bool worldBatchOk = executeOptionalScatterRead();
            uint32_t completedWorldBlockReads = 0;
            for (int b = 0; b < blockCount; ++b) {
                if (esp::data::IsWorldFieldReadComplete(
                        worldBlockReadBytes[b],
                        sizeof(uintptr_t))) {
                    ++completedWorldBlockReads;
                }
            }
            worldScanOk = esp::data::HasUsableWorldStructuralReads(
                worldBatchOk,
                completedWorldBlockReads);

            if (worldScanOk) {
                
                bool blocksChanged = false;
                for (int b = 0; b < blockCount; ++b) {
                    const bool blockReadComplete =
                        app::memory_address::IsCompleteGamePointerSample(
                            worldBlocks[b], worldBlockReadBytes[b]);
                    if (!blockReadComplete) {
                        worldBlockReadBytes[b] = 0;
                        worldBlocks[b] = s_cachedWorldBlocks[b];
                    } else if (!isLikelyGamePointer(worldBlocks[b])) {
                        worldBlocks[b] = 0;
                        if (s_cachedWorldBlocks[b] != 0)
                            blocksChanged = true;
                    } else if (worldBlocks[b] != s_cachedWorldBlocks[b]) {
                        blocksChanged = true;
                    }
                }

                if (blocksChanged) {
                    
                    
                    for (int b = 0; b < blockCount; ++b)
                        s_cachedWorldBlocks[b] = worldBlocks[b];
                    s_cachedWorldBlockCount = blockCount;

                    
                    std::memset(s_positionReadAttemptedMask, 0, sizeof(s_positionReadAttemptedMask));
                    std::memset(worldDormantFlags, 0, sizeof(worldDormantFlags));
                    for (int candidateIdx = 0; candidateIdx < worldCandidateCount; ++candidateIdx) {
                        const int idx = s_worldCandidateIndices[candidateIdx];
                        resetWorldScratchSlot(idx);
                    }

                    
                    for (int candidateIdx = 0; candidateIdx < worldCandidateCount; ++candidateIdx) {
                        const int idx = s_worldCandidateIndices[candidateIdx];
                        const int blockIdx = idx >> 9;
                        if (blockIdx < 0 || blockIdx >= blockCount)
                            continue;
                        if (!worldBlocks[blockIdx])
                            continue;
                        mem.AddScatterReadRequest(
                            handle,
                            worldBlocks[blockIdx] + s_activeEntitySlotSize * (static_cast<uint32_t>(idx) & kEntitySlotMask),
                            &worldEntities[idx],
                            sizeof(uintptr_t),
                            &worldEntityReadBytes[idx]);
                    }
                    const bool entityRefreshBatchOk = executeOptionalScatterRead();
                    uint32_t completedEntityReads = 0;
                    for (int candidateIdx = 0; candidateIdx < worldCandidateCount; ++candidateIdx) {
                        const int idx = s_worldCandidateIndices[candidateIdx];
                        if (esp::data::IsWorldFieldReadComplete(
                                worldEntityReadBytes[idx],
                                sizeof(uintptr_t))) {
                            ++completedEntityReads;
                        }
                    }
                    worldScanOk = esp::data::HasUsableWorldStructuralReads(
                        entityRefreshBatchOk,
                        completedEntityReads);
                } else {
                    uint64_t retriedSlots = 0;
                    if (canBatchSlots) {
                        for (int c = 0; c < worldCandidateCount; ++c) {
                            const int idx = s_worldCandidateIndices[c];
                            const auto address = slotAddress(idx);
                            if (!address)
                                continue;
                            const int page = slotPageKey(idx, address);
                            if (spanSizes[page] == 0)
                                continue;
                            if (slotPageReads[page].completed == spanSizes[page]) {
                                std::memcpy(&worldEntities[idx],
                                    slotPageReads[page].data.data() + (address - slotSpans[page].first),
                                    sizeof(uintptr_t));
                                worldEntityReadBytes[idx] = sizeof(uintptr_t);
                            } else if (worldBlockReadBytes[idx >> 9] == sizeof(uintptr_t)) {
                                mem.AddScatterReadRequest(handle, address, &worldEntities[idx],
                                    sizeof(uintptr_t), &worldEntityReadBytes[idx]);
                                ++retriedSlots;
                            }
                        }
                        if (retriedSlots != 0) {
                            executeOptionalScatterRead();
                            s_worldReadScheduleStats[esp::data::WorldSlotsRetried].fetch_add(
                                retriedSlots, std::memory_order_relaxed);
                        }
                    }
                    
                    for (int b = 0; b < blockCount; ++b)
                        s_cachedWorldBlocks[b] = worldBlocks[b];
                    s_cachedWorldBlockCount = blockCount;
                }

                
                if (shouldReadWorldUtilityDetails)
                    s_lastWorldUtilityDetailScanUs = nowUs;

            }
        }






        static thread_local int s_skippedNullNodeSlots[kMaxTrackedWorldEntities + 1];
        int skippedNullNodeCount = 0;
        int nullNodeRechecksRemaining = 2;
        if (worldScanOk) {
            for (int candidateIdx = 0; candidateIdx < worldCandidateCount; ++candidateIdx) {
                const int idx = s_worldCandidateIndices[candidateIdx];
                if (!app::memory_address::IsCompleteGamePointerSample(
                        worldEntities[idx], worldEntityReadBytes[idx]))
                    continue;
                if (worldEntities[idx] == 0 || worldEntities[idx] != s_cachedWorldNullNodeRefs[idx]) {
                    s_cachedWorldNullNodeRefs[idx] = 0;
                    s_cachedWorldNullNodeAtUs[idx] = 0;
                    continue;
                }
                const bool recheckDue =
                    s_cachedWorldNullNodeAtUs[idx] == 0u ||
                    nowUs < s_cachedWorldNullNodeAtUs[idx] ||
                    (nowUs - s_cachedWorldNullNodeAtUs[idx]) >= 2500000u;
                if (recheckDue && nullNodeRechecksRemaining > 0) {
                    --nullNodeRechecksRemaining;
                    s_cachedWorldNullNodeRefs[idx] = 0;
                    s_cachedWorldNullNodeAtUs[idx] = 0;
                    continue;
                }
                s_skippedNullNodeSlots[skippedNullNodeCount++] = idx;
                worldEntities[idx] = 0;
            }
        }

        if (cachedIdentityRefreshCount > 0) {
            for (int candidateIdx = 0; candidateIdx < worldCandidateCount; ++candidateIdx) {
                const int idx = s_worldCandidateIndices[candidateIdx];
                if (s_identityRefreshMask[idx] == 0u)
                    continue;
                if (!worldScanOk || worldEntities[idx] != s_worldEntityRefs[idx] ||
                    !esp::data::IsWorldDesignerNamePointerSample(
                        worldIdentities[idx], worldIdentityReadBytes[idx]) ||
                    worldIdentities[idx] != s_cachedWorldIdentities[idx]) {
                    worldDesignerNamePtrs[idx] = 0;
                    worldDesignerNamePtrReadBytes[idx] = 0;
                    worldDesignerNameReadBytes[idx] = 0;
                    std::memset(worldDesignerNames[idx], 0, sizeof(worldDesignerNames[idx]));
                } else if (!esp::data::IsWorldDesignerNamePointerSample(
                        worldDesignerNamePtrs[idx], worldDesignerNamePtrReadBytes[idx]) ||
                    worldDesignerNamePtrs[idx] != s_cachedWorldDesignerNamePtrs[idx]) {
                    worldDesignerNameReadBytes[idx] = 0;
                    std::memset(worldDesignerNames[idx], 0, sizeof(worldDesignerNames[idx]));
                }
            }
        }

        worldPass.Step(WorldPhase::Classification, TickNowUs());
        #include "world_parts/world_read_identity.inl"

        for (int skippedIdx = 0; skippedIdx < skippedNullNodeCount; ++skippedIdx) {
            const int idx = s_skippedNullNodeSlots[skippedIdx];
            worldEntities[idx] = s_cachedWorldNullNodeRefs[idx];
            worldEntityReadComplete[idx] = 1u;
            worldBasicDetailsComplete[idx] = 0u;
        }

        if (worldScanOk && (newEntityCount > 0 || cachedIdentityRefreshCount > 0)) {
            for (int candidateIdx = 0; candidateIdx < worldCandidateCount; ++candidateIdx) {
                const int idx = s_worldCandidateIndices[candidateIdx];
                if (!worldEntityReadComplete[idx] || !worldEntities[idx])
                    continue;
                if (worldDetailsReadQueued[idx] != 0u && worldEntities[idx] != s_worldEntityRefs[idx]) {
                    s_cachedWorldIdentities[idx] = 0;
                    s_cachedWorldDesignerNamePtrs[idx] = 0;
                    s_cachedWorldNullNodeRefs[idx] = 0;
                    s_cachedWorldNullNodeAtUs[idx] = 0;
                    s_cachedWorldConfirmedIrrelevant[idx] = 0;
                    s_cachedWorldUnspecifiedFirstSeenUs[idx] = 0;
                    s_cachedWorldUnspecifiedLastProbeUs[idx] = 0;
                    s_worldIdentityRetryUs[idx] = 0;
                }
                if (esp::data::IsWorldDesignerNamePointerSample(
                        worldIdentities[idx], worldIdentityReadBytes[idx])) {
                    s_cachedWorldIdentities[idx] = worldIdentities[idx];
                }
                if (esp::data::IsWorldDesignerNamePointerSample(
                        worldDesignerNamePtrs[idx], worldDesignerNamePtrReadBytes[idx])) {
                    s_cachedWorldDesignerNamePtrs[idx] = worldDesignerNamePtrs[idx];
                }
                if (worldDetailsReadQueued[idx] != 0u || s_identityRefreshMask[idx] != 0u) {
                    const auto dn = esp::data::ReadWorldDesignerName(
                        worldDesignerNames[idx], sizeof(worldDesignerNames[idx]),
                        worldDesignerNameReadBytes[idx]);
                    const uint16_t normalizedItemId = normalizeWorldItemId(worldItemDefs[idx]);
                    const bool unspecifiedFireName = esp::data::IsUnspecifiedFireDesignerName(dn);
                    const bool confirmedIrrelevant =
                        !dn.empty() &&
                        worldClassKinds[idx] == static_cast<uint8_t>(esp::data::WorldEntityClass::Unknown) &&
                        normalizedItemId == 0u &&
                        !unspecifiedFireName;
                    s_cachedWorldConfirmedIrrelevant[idx] = confirmedIrrelevant ? 1u : 0u;
                    if (worldDetailsReadQueued[idx] != 0u &&
                        (confirmedIrrelevant ||
                         worldClassKinds[idx] != static_cast<uint8_t>(esp::data::WorldEntityClass::Unknown))) {
                        s_worldIdentityRetryUs[idx] = nowUs;
                    }
                    if (worldClassKinds[idx] == static_cast<uint8_t>(esp::data::WorldEntityClass::Unknown) &&
                        normalizedItemId == 0u &&
                        unspecifiedFireName) {
                        if (worldDetailsReadQueued[idx] != 0u &&
                            (worldEntities[idx] != s_worldEntityRefs[idx] ||
                             s_cachedWorldUnspecifiedFirstSeenUs[idx] == 0u)) {
                            s_cachedWorldUnspecifiedFirstSeenUs[idx] = nowUs;
                            s_cachedWorldUnspecifiedLastProbeUs[idx] = 0;
                            s_lastUnspecifiedEntitySeenUs = nowUs;
                        }
                    } else {
                        s_cachedWorldUnspecifiedFirstSeenUs[idx] = 0;
                        s_cachedWorldUnspecifiedLastProbeUs[idx] = 0;
                    }
                    if (confirmedIrrelevant &&
                        worldDetailsReadQueued[idx] != 0u &&
                        worldSceneNodeReadBytes[idx] == sizeof(uintptr_t) &&
                        worldSceneNodes[idx] == 0) {
                        s_cachedWorldNullNodeRefs[idx] = worldEntities[idx];
                        s_cachedWorldNullNodeAtUs[idx] = nowUs;
                        s_worldEntityRefs[idx] = worldEntities[idx];
                    } else {
                        s_cachedWorldNullNodeRefs[idx] = 0;
                        s_cachedWorldNullNodeAtUs[idx] = 0;
                    }
                }
            }
        }


        for (int candidateIdx = 0; candidateIdx < worldCandidateCount; ++candidateIdx) {
            const int idx = s_worldCandidateIndices[candidateIdx];
            worldItemDefs[idx] = esp::data::CanonicalWorldItemId(worldItemDefs[idx],
                static_cast<esp::data::WorldEntityClass>(worldClassKinds[idx]));
            worldInfernoBurningReadBytes[idx] = 0;
            worldInfernoBurningActive[idx] = 0;
        }

        worldPass.Step(WorldPhase::Details, TickNowUs());
        #include "world_parts/world_utility_probe.inl"

        struct InfernoPoseRead {
            Vector3 points[64] = {};
            uint8_t burning[64] = {};
            std::array<esp::data::WorldVectorReadChunk, 3> burningChunks{};
            DWORD burningBytes[3]{};
            std::array<esp::data::WorldVectorReadChunk, 3> chunks{};
            DWORD bytes[3]{};
            int slot = 0;
            bool probe = false;
        };
        static thread_local InfernoPoseRead infernoPoses[esp::data::kMaxUtilityEffectMarkers];
        int infernoPoseCount = 0;
        const bool hasNewlyDiscoveredInferno = [&]() {
            if (!wantsWorldUtilityData || newEntityCount == 0)
                return false;
            for (int candidateIdx = 0; candidateIdx < worldCandidateCount; ++candidateIdx) {
                const int idx = s_worldCandidateIndices[candidateIdx];
                if (worldEntityReadComplete[idx] && worldEntities[idx] &&
                    worldDetailsReadQueued[idx] != 0u &&
                    worldClassKinds[idx] == static_cast<uint8_t>(esp::data::WorldEntityClass::Inferno))
                    return true;
            }
            return false;
        }();
        if (worldScanOk && (shouldReadWorldUtilityDetails || infernoProbeCount > 0 || hasNewlyDiscoveredInferno)) {
            int smokePoseCount = 0;
            if (shouldReadWorldUtilityDetails) {
                for (int candidateIdx = 0; candidateIdx < worldCandidateCount; ++candidateIdx) {
                    const int idx = s_worldCandidateIndices[candidateIdx];
                    if (!worldEntityReadComplete[idx] || !worldEntities[idx] ||
                        worldClassKinds[idx] != static_cast<uint8_t>(esp::data::WorldEntityClass::SmokeProjectile))
                        continue;
                    if (worldSmokeActiveReadBytes[idx] == 0u || worldSmokeTickReadBytes[idx] == 0u)
                        queueSmokeStateReads(idx, worldEntities[idx]);
                    if (ofs.C_SmokeGrenadeProjectile_m_vSmokeDetonationPos > 0) {
                        mem.AddScatterReadRequest(handle, worldEntities[idx] + ofs.C_SmokeGrenadeProjectile_m_vSmokeDetonationPos,
                            &worldSmokeOrigin[idx], sizeof(Vector3), &worldSmokeOriginReadBytes[idx]);
                        s_positionReadAttemptedMask[idx] = 1u;
                    }
                    ++smokePoseCount;
                }
            }
            auto queueInfernoPose = [&](int idx, bool probe) {
                if (infernoPoseCount >= static_cast<int>(std::size(infernoPoses)))
                    return;
                auto& pose = infernoPoses[infernoPoseCount++];
                pose = {};
                pose.slot = idx;
                pose.probe = probe;
                if (!probe)
                    queueInfernoStateReads(idx, worldEntities[idx]);
                if (ofs.C_Inferno_m_bFireIsBurning > 0) {
                    const auto address = worldEntities[idx] + ofs.C_Inferno_m_bFireIsBurning;
                    pose.burningChunks = esp::data::PlanWorldVectorReads<uint8_t, 64>(address);
                    for (size_t c = 0; c < pose.burningChunks.size(); ++c) {
                        const auto chunk = pose.burningChunks[c];
                        if (chunk.count != 0)
                            mem.AddScatterReadRequest(handle, address + chunk.first,
                                pose.burning + chunk.first, chunk.count, &pose.burningBytes[c]);
                    }
                }
                if (isLikelyGamePointer(worldSceneNodes[idx]) && ofs.CGameSceneNode_m_vecAbsOrigin > 0) {
                    mem.AddScatterReadRequest(handle, worldSceneNodes[idx] + ofs.CGameSceneNode_m_vecAbsOrigin,
                        &worldPositions[idx], sizeof(Vector3), &worldPositionReadBytes[idx]);
                    mem.AddScatterReadRequest(handle, worldSceneNodes[idx] + 0x10u,
                        &worldTransformPositions[idx], sizeof(Vector3), &worldTransformPositionReadBytes[idx]);
                    s_positionReadAttemptedMask[idx] = 1u;
                }
                if (ofs.C_Inferno_m_firePositions > 0) {
                    const auto address = worldEntities[idx] + ofs.C_Inferno_m_firePositions;
                    pose.chunks = esp::data::PlanWorldVectorReads<Vector3, 64>(address);
                    if (pose.chunks[0].count != 0) s_positionReadAttemptedMask[idx] = 1u;
                    for (size_t c = 0; c < pose.chunks.size(); ++c) {
                        const auto chunk = pose.chunks[c];
                        if (chunk.count != 0)
                            mem.AddScatterReadRequest(handle, address + chunk.first * sizeof(Vector3),
                                pose.points + chunk.first, chunk.count * sizeof(Vector3), &pose.bytes[c]);
                    }
                }
            };
            if (shouldReadWorldUtilityDetails || hasNewlyDiscoveredInferno) {
                for (int candidateIdx = 0; candidateIdx < worldCandidateCount; ++candidateIdx) {
                    const int idx = s_worldCandidateIndices[candidateIdx];
                    if (worldEntityReadComplete[idx] && worldEntities[idx] &&
                        worldClassKinds[idx] == static_cast<uint8_t>(esp::data::WorldEntityClass::Inferno) &&
                        (shouldReadWorldUtilityDetails || worldDetailsReadQueued[idx] != 0u))
                        queueInfernoPose(idx, false);
                }
            }
            for (int p = 0; p < infernoProbeCount; ++p) {
                const int idx = infernoProbeSlots[p];
                if (isInfernoProbeReady(idx))
                    queueInfernoPose(idx, true);
            }
            if (infernoPoseCount > 0 || smokePoseCount > 0) {
                executeOptionalScatterRead();
                for (int candidateIdx = 0; candidateIdx < worldCandidateCount; ++candidateIdx) {
                    const int idx = s_worldCandidateIndices[candidateIdx];
                    Vector3 origin = {};
                    if (worldEntityReadComplete[idx] && worldEntities[idx] &&
                        worldClassKinds[idx] == static_cast<uint8_t>(esp::data::WorldEntityClass::SmokeProjectile) &&
                        esp::data::ResolveSmokeOrigin(worldSmokeOrigin[idx], worldSmokeOriginReadBytes[idx],
                            worldSmokeActive[idx], worldSmokeActiveReadBytes[idx],
                            worldSmokeEffectSpawned[idx], worldSmokeSpawnedReadBytes[idx], origin, isValidWorldPos))
                        worldBasicDetailsComplete[idx] = 1u;
                }
                for (int p = 0; p < infernoPoseCount; ++p) {
                    const auto& pose = infernoPoses[p];
                    const int idx = pose.slot;
                    uint64_t burningMask = 0;
                    const bool burningComplete = esp::data::ReadSampledInfernoBurningMask(pose.burning,
                        esp::data::CompleteWorldSampleMask(pose.burningChunks, pose.burningBytes, sizeof(uint8_t)),
                        burningMask);
                    const uint64_t validSamples = esp::data::CompleteWorldSampleMask(pose.chunks,
                        pose.bytes, sizeof(Vector3));
                    const bool burningOrigin = burningComplete && burningMask != 0 &&
                        esp::data::ResolveInfernoSampledOrigin(pose.points, validSamples & burningMask,
                            64, true, worldInfernoOrigin[idx], isValidWorldPos);
                    if (pose.probe) {
                        if (!burningOrigin)
                            continue;
                        worldClassKinds[idx] = static_cast<uint8_t>(esp::data::WorldEntityClass::Inferno);
                        worldItemDefs[idx] = esp::data::UtilityItemIdFromWorldClass(esp::data::WorldEntityClass::Inferno);
                        s_cachedWorldNullNodeRefs[idx] = 0;
                        s_cachedWorldNullNodeAtUs[idx] = 0;
                        s_cachedWorldUnspecifiedFirstSeenUs[idx] = 0;
                        s_cachedWorldUnspecifiedLastProbeUs[idx] = 0;
                        ++infernoProbeAccepted;
                    }
                    worldInfernoBurningReadBytes[idx] = burningComplete ? sizeof(uint8_t) : 0;
                    worldInfernoBurningActive[idx] = burningMask != 0 ? 1u : 0u;
                    const bool countComplete = worldInfernoFireCountReadBytes[idx] == sizeof(int);
                    const bool startComplete = worldInfernoTickReadBytes[idx] == sizeof(int) &&
                        worldInfernoTick[idx] >= 4 && esp::data::IsUtilityTickSample(worldInfernoTick[idx]);
                    if ((countComplete && esp::data::IsInfernoCountSample(worldInfernoFireCount[idx])) ||
                        (burningComplete && burningMask != 0) || startComplete)
                        worldBasicDetailsComplete[idx] = 1u;
                    if (burningOrigin || esp::data::ResolveInfernoSampledOrigin(pose.points,
                            burningComplete && burningMask != 0 ? validSamples & burningMask :
                                (!burningComplete || startComplete ? validSamples : 0u),
                            worldInfernoFireCount[idx], countComplete, worldInfernoOrigin[idx], isValidWorldPos)) {
                        worldInfernoOriginReadBytes[idx] = sizeof(Vector3);
                    }
                }
                int anchorRetryCount = 0;
                for (int p = 0; p < infernoPoseCount; ++p) {
                    const auto& pose = infernoPoses[p];
                    const int idx = pose.slot;
                    if (pose.probe || worldInfernoOriginReadBytes[idx] != 0 || ofs.C_Inferno_m_firePositions <= 0 ||
                        worldInfernoFireCountReadBytes[idx] != sizeof(int) || worldInfernoFireCount[idx] <= 0 ||
                        worldInfernoFireCount[idx] > 64) continue;
                    if ((worldPositionReadBytes[idx] == sizeof(Vector3) && isValidWorldPos(worldPositions[idx])) ||
                        (worldTransformPositionReadBytes[idx] == sizeof(Vector3) && isValidWorldPos(worldTransformPositions[idx]))) continue;
                    bool incomplete = false;
                    for (size_t c = 0; c < pose.chunks.size(); ++c)
                        incomplete = incomplete || pose.bytes[c] != pose.chunks[c].count * sizeof(Vector3);
                    if (!incomplete) continue;
                    mem.AddScatterReadRequest(handle, worldEntities[idx] + ofs.C_Inferno_m_firePositions,
                        &worldInfernoOrigin[idx], sizeof(Vector3), &worldInfernoOriginReadBytes[idx]);
                    ++anchorRetryCount;
                }
                if (anchorRetryCount != 0) executeOptionalScatterRead();
            }
        }

        if (worldScanOk && infernoProbeCount > 0) {
            for (int p = 0; p < infernoProbeCount; ++p) {
                const int idx = infernoProbeSlots[p];
                if (worldClassKinds[idx] == static_cast<uint8_t>(esp::data::WorldEntityClass::Unknown) &&
                    normalizeWorldItemId(worldItemDefs[idx]) == 0u &&
                    worldDetailsReadQueued[idx] != 0u &&
                    worldEntityReadComplete[idx] && worldEntities[idx] != 0 &&
                    worldSceneNodeReadBytes[idx] == sizeof(uintptr_t) && worldSceneNodes[idx] == 0 &&
                    worldInfernoTickReadBytes[idx] == sizeof(int) &&
                    worldInfernoLifeReadBytes[idx] == sizeof(float) &&
                    worldInfernoFireCountReadBytes[idx] == sizeof(int) &&
                    worldInfernoPostEffectReadBytes[idx] == sizeof(uint8_t)) {
                    s_cachedWorldNullNodeRefs[idx] = worldEntities[idx];
                    s_cachedWorldNullNodeAtUs[idx] = nowUs >= 2000000u ? (nowUs - 2000000u) : nowUs;
                    s_worldEntityRefs[idx] = worldEntities[idx];
                }
            }
        }

        if (worldScanOk && worldDomainDroppedItemsDue && ofs.C_BaseEntity_m_hOwnerEntity > 0) {
            for (int candidateIdx = 0; candidateIdx < worldCandidateCount; ++candidateIdx) {
                const int idx = s_worldCandidateIndices[candidateIdx];
                if (!worldEntityReadComplete[idx] || !worldEntities[idx] ||
                    worldEntities[idx] != s_worldEntityRefs[idx] ||
                    s_positionReadAttemptedMask[idx] != 0u)
                    continue;
                const auto kind = static_cast<esp::data::WorldEntityClass>(worldClassKinds[idx]);
                if (!esp::data::IsDroppedWorldItem(worldItemDefs[idx], kind))
                    continue;
                if (esp::data::ResolveWorldOwnerEvidence(
                        true,
                        worldOwnerReadBytes[idx] == sizeof(uint32_t),
                        worldOwnerHandles[idx]) == esp::data::WorldOwnerEvidence::Dropped) {
                    worldSceneNodeChanged[idx] = 1u;
                    ++dynamicRefreshCount;
                }
            }
        }

        if (worldScanOk && (dynamicRefreshCount > 0 || cachedIdentityRefreshCount > 0)) {
            bool queuedDynamicRefresh = false;
            for (int candidateIdx = 0; candidateIdx < worldCandidateCount; ++candidateIdx) {
                const int idx = s_worldCandidateIndices[candidateIdx];
                const uintptr_t ent = worldEntities[idx];
                if (!ent) continue;
                if (worldClassKinds[idx] == static_cast<uint8_t>(esp::data::WorldEntityClass::Inferno))
                    continue;
                const bool entityUnchanged = (ent == s_worldEntityRefs[idx]) && s_cachedWorldSceneNodes[idx];
                const bool newlyClassifiedDroppedItem = worldDomainDroppedItemsDue &&
                    s_worldEntityClassKinds[idx] != worldClassKinds[idx] &&
                    esp::data::IsDroppedWorldItem(worldItemDefs[idx],
                        static_cast<esp::data::WorldEntityClass>(worldClassKinds[idx]));
                if (entityUnchanged && worldSceneNodeChanged[idx] == 0u &&
                    worldDetailsReadQueued[idx] == 0u && !newlyClassifiedDroppedItem) continue;
                if (!worldBasicDetailsComplete[idx]) continue;
                if (!worldSceneNodes[idx]) continue;
                if (worldClassKinds[idx] == static_cast<uint8_t>(esp::data::WorldEntityClass::Unknown) &&
                    worldItemDefs[idx] == 0u && s_worldEntityItemIds[idx] == 0u &&
                    !hasTrackedWorldUtilityState(idx)) {
                    continue;
                }
                queuedDynamicRefresh = true;
                worldPositions[idx] = {};
                worldPositionReadBytes[idx] = 0;
                s_positionReadAttemptedMask[idx] = 0u;
                if (ofs.CGameSceneNode_m_vecAbsOrigin > 0 &&
                    (!bombOnlyWorldMode || worldItemDefs[idx] == kWeaponC4Id || s_worldEntityItemIds[idx] == kWeaponC4Id)) {
                    mem.AddScatterReadRequest(
                        handle,
                        worldSceneNodes[idx] + ofs.CGameSceneNode_m_vecAbsOrigin,
                        &worldPositions[idx],
                        sizeof(Vector3),
                        &worldPositionReadBytes[idx]);
                    s_positionReadAttemptedMask[idx] = 1u;
                }
                if ((worldItemDefs[idx] == kWeaponC4Id || s_worldEntityItemIds[idx] == kWeaponC4Id) &&
                    ofs.CGameSceneNode_m_bDormant > 0) {
                    worldDormantReadBytes[idx] = 0;
                    mem.AddScatterReadRequest(
                        handle,
                        worldSceneNodes[idx] + ofs.CGameSceneNode_m_bDormant,
                        &worldDormantFlags[idx],
                        sizeof(uint8_t),
                        &worldDormantReadBytes[idx]);
                }
                if (worldItemDefs[idx] == kWeaponC4Id ||
                    s_worldEntityItemIds[idx] == kWeaponC4Id ||
                    esp::data::IsDroppedWorldItem(worldItemDefs[idx],
                        static_cast<esp::data::WorldEntityClass>(worldClassKinds[idx]))) {
                    if ((worldItemDefs[idx] == kWeaponC4Id || s_worldEntityItemIds[idx] == kWeaponC4Id) &&
                        ofs.C_CSWeaponBase_m_nDropTick > 0) {
                        worldDropTickReadBytes[idx] = 0;
                        mem.AddScatterReadRequest(
                            handle,
                            ent + ofs.C_CSWeaponBase_m_nDropTick,
                            &worldDropTicks[idx],
                            sizeof(uint32_t),
                            &worldDropTickReadBytes[idx]);
                    }
                    worldTransformPositionReadBytes[idx] = 0;
                    mem.AddScatterReadRequest(
                        handle,
                        worldSceneNodes[idx] + 0x10u,
                        &worldTransformPositions[idx],
                        sizeof(Vector3),
                        &worldTransformPositionReadBytes[idx]);
                }
                if (shouldReadWorldUtilityDetails)
                    queueUtilityReads(idx, ent, worldItemDefs[idx], worldSubclassIds[idx], worldClassKinds[idx]);
            }
            if (queuedDynamicRefresh)
                executeOptionalScatterRead();
        }

        uint8_t infernoStages[8] = {};
        const auto countInfernoStage = [&](size_t stage) {
            if (infernoStages[stage] != UINT8_MAX) ++infernoStages[stage];
        };
        const bool updateInfernoDiagnostics =
            worldDomainActiveUtilityDue || infernoProbeAccepted > 0 || hasNewlyDiscoveredInferno;
        if (updateInfernoDiagnostics) {
            for (int candidateIdx = 0; candidateIdx < worldCandidateCount; ++candidateIdx) {
                const int idx = s_worldCandidateIndices[candidateIdx];
                if (!worldEntities[idx] || worldClassKinds[idx] !=
                    static_cast<uint8_t>(esp::data::WorldEntityClass::Inferno)) continue;
                countInfernoStage(0);
                if ((worldPositionReadBytes[idx] == sizeof(Vector3) && isValidWorldPos(worldPositions[idx])) ||
                    (worldInfernoOriginReadBytes[idx] == sizeof(Vector3) && isValidWorldPos(worldInfernoOrigin[idx])))
                    countInfernoStage(1);
                if (worldInfernoTickReadBytes[idx] == sizeof(int) &&
                    esp::data::IsUtilityTickSample(worldInfernoTick[idx])) countInfernoStage(2);
                if (worldInfernoFireCountReadBytes[idx] == sizeof(int) &&
                    esp::data::IsInfernoCountSample(worldInfernoFireCount[idx])) countInfernoStage(3);
                if (worldInfernoBurningReadBytes[idx] == sizeof(uint8_t)) {
                    countInfernoStage(4);
                    if (worldInfernoBurningActive[idx]) countInfernoStage(5);
                }
            }
        }
        const bool worldDomainRefreshActive =
            worldDomainDroppedItemsDue || worldDomainActiveUtilityDue || worldDomainBombRescueDue;
        if (worldScanOk && (newEntityCount > 0 || dynamicRefreshCount > 0 || infernoProbeAccepted > 0 ||
            (cachedIdentityRefreshCount > 0 && worldDomainRefreshActive))) {
            struct WorldProof {
                int slot = 0;
                uintptr_t entity = 0, node = 0, identity = 0;
                uint32_t owner = 0;
                DWORD entityBytes = 0, nodeBytes = 0, identityBytes = 0, ownerBytes = 0;
            };
            static thread_local WorldProof proofs[kMaxTrackedWorldEntities + 1];
            std::array<uintptr_t, kMaxTrackedWorldBlocks> proofBlocks{};
            std::array<DWORD, kMaxTrackedWorldBlocks> proofBlockBytes{};
            std::array<bool, kMaxTrackedWorldBlocks> proofBlockQueued{};
            int proofCount = 0;
            const auto hasIndependentFirePosition = [&](int idx) {
                return worldClassKinds[idx] == static_cast<uint8_t>(esp::data::WorldEntityClass::Inferno) &&
                    worldInfernoOriginReadBytes[idx] == sizeof(Vector3) &&
                    isValidWorldPos(worldInfernoOrigin[idx]);
            };
            for (int c = 0; c < worldCandidateCount; ++c) {
                const int idx = s_worldCandidateIndices[c];
                const auto kind = static_cast<esp::data::WorldEntityClass>(worldClassKinds[idx]);
                const bool isC4 = worldItemDefs[idx] == kWeaponC4Id;
                const bool isDropped = esp::data::IsDroppedWorldItem(worldItemDefs[idx], kind);
                const bool isUtility = esp::data::IsWorldUtilityClass(kind);
                if (!worldEntityReadComplete[idx] || !worldEntities[idx] || !worldBasicDetailsComplete[idx] ||
                    !(isC4 || isDropped || isUtility)) continue;
                const bool confirmedHeldWeapon =
                    isDropped && !isC4 && !isUtility &&
                    ofs.C_BaseEntity_m_hOwnerEntity > 0 &&
                    esp::data::ResolveWorldOwnerEvidence(
                        true,
                        worldOwnerReadBytes[idx] == sizeof(uint32_t),
                        worldOwnerHandles[idx]) == esp::data::WorldOwnerEvidence::Held;
                if (confirmedHeldWeapon) continue;
                const bool slotMutated = worldDetailsReadQueued[idx] != 0u ||
                    worldSceneNodeChanged[idx] != 0u || s_identityRefreshMask[idx] != 0u ||
                    worldClassKinds[idx] != s_worldEntityClassKinds[idx];
                const bool slotDomainDue = (isC4 && worldDomainBombRescueDue) ||
                    (isDropped && worldDomainDroppedItemsDue) ||
                    (isUtility && worldDomainActiveUtilityDue);
                if (!slotMutated && !slotDomainDue) continue;
                const int b = idx >> 9;
                if (b >= blockCount || !isLikelyGamePointer(worldBlocks[b])) continue;
                auto& proof = proofs[proofCount++];
                proof = {};
                proof.slot = idx;
                if (!proofBlockQueued[b]) {
                    proofBlockQueued[b] = true;
                    mem.AddScatterReadRequest(handle, entityList + 0x10u + static_cast<uintptr_t>(b) * 8u,
                        &proofBlocks[b], sizeof(uintptr_t), &proofBlockBytes[b]);
                }
                mem.AddScatterReadRequest(handle, worldBlocks[b] + s_activeEntitySlotSize * (idx & kEntitySlotMask),
                    &proof.entity, sizeof(uintptr_t), &proof.entityBytes);
                if (!hasIndependentFirePosition(idx))
                    mem.AddScatterReadRequest(handle, worldEntities[idx] + ofs.C_BaseEntity_m_pGameSceneNode,
                        &proof.node, sizeof(uintptr_t), &proof.nodeBytes);
                if (worldIdentityReadBytes[idx] == sizeof(uintptr_t) && isLikelyGamePointer(worldIdentities[idx]))
                    mem.AddScatterReadRequest(handle, worldEntities[idx] + ofs.CEntityInstance_m_pEntity,
                        &proof.identity, sizeof(uintptr_t), &proof.identityBytes);
                if ((kind == esp::data::WorldEntityClass::DroppedWeapon || worldItemDefs[idx] == kWeaponC4Id) &&
                    ofs.C_BaseEntity_m_hOwnerEntity > 0)
                    mem.AddScatterReadRequest(handle, worldEntities[idx] + ofs.C_BaseEntity_m_hOwnerEntity,
                        &proof.owner, sizeof(uint32_t), &proof.ownerBytes);
            }
            if (proofCount != 0) executeOptionalScatterRead();
            for (int p = 0; p < proofCount; ++p) {
                const auto& proof = proofs[p];
                const int idx = proof.slot, b = idx >> 9;
                const bool blockComplete = app::memory_address::IsCompleteGamePointerSample(proofBlocks[b], proofBlockBytes[b]);
                const bool entityComplete = app::memory_address::IsCompleteGamePointerSample(proof.entity, proof.entityBytes);
                if (blockComplete && proofBlocks[b] == 0) {
                    worldEntities[idx] = 0;
                    worldBasicDetailsComplete[idx] = 0;
                    continue;
                }
                if (!blockComplete || proofBlocks[b] != worldBlocks[b] || !entityComplete) {
                    worldEntityReadComplete[idx] = 0;
                    worldBasicDetailsComplete[idx] = 0;
                    continue;
                }
                if (proof.entity != worldEntities[idx]) {
                    worldEntities[idx] = proof.entity;
                    worldBasicDetailsComplete[idx] = 0;
                    continue;
                }
                if (worldIdentityReadBytes[idx] == sizeof(uintptr_t) && isLikelyGamePointer(worldIdentities[idx]) &&
                    (proof.identityBytes != sizeof(uintptr_t) || proof.identity != worldIdentities[idx])) {
                    worldBasicDetailsComplete[idx] = 0;
                    if (app::memory_address::IsCompleteGamePointerSample(proof.identity, proof.identityBytes))
                        worldEntities[idx] = 0;
                    continue;
                }
                if (!hasIndependentFirePosition(idx) &&
                    (!app::memory_address::IsCompleteGamePointerSample(proof.node, proof.nodeBytes) ||
                     proof.node != worldSceneNodes[idx])) {
                    worldBasicDetailsComplete[idx] = 0;
                    if (app::memory_address::IsCompleteGamePointerSample(proof.node, proof.nodeBytes)) {
                        s_cachedWorldSceneNodes[idx] = proof.node;
                        worldSceneNodeChanged[idx] = 1u;
                    }
                    continue;
                }
                if (proof.ownerBytes == sizeof(uint32_t)) {
                    worldOwnerHandles[idx] = proof.owner;
                    worldOwnerReadBytes[idx] = proof.ownerBytes;
                } else if ((static_cast<esp::data::WorldEntityClass>(worldClassKinds[idx]) ==
                        esp::data::WorldEntityClass::DroppedWeapon || worldItemDefs[idx] == kWeaponC4Id) &&
                    ofs.C_BaseEntity_m_hOwnerEntity > 0) {
                    worldBasicDetailsComplete[idx] = 0;
                }
            }
        }

        for (int candidateIdx = 0; candidateIdx < worldCandidateCount; ++candidateIdx) {
            const int idx = s_worldCandidateIndices[candidateIdx];
            if (!worldEntityReadComplete[idx])
                continue;
            if (worldSceneNodeChanged[idx] != 0u &&
                esp::data::IsDroppedWorldItem(worldItemDefs[idx],
                    static_cast<esp::data::WorldEntityClass>(worldClassKinds[idx]))) {
                s_cachedWorldPositions[idx] = {};
                s_cachedWorldPositionSampleUs[idx] = 0;
            }
            s_worldEntityChangedFlags[idx] = static_cast<uint8_t>(worldEntities[idx] != s_worldEntityRefs[idx]);
            if (s_worldEntityChangedFlags[idx] != 0u) {
                s_cachedWorldSceneNodes[idx] = 0;
                if (worldDetailsReadQueued[idx] == 0u) {
                    s_cachedWorldIdentities[idx] = 0;
                    s_cachedWorldDesignerNamePtrs[idx] = 0;
                    s_cachedWorldNullNodeRefs[idx] = 0;
                    s_cachedWorldNullNodeAtUs[idx] = 0;
                    s_cachedWorldConfirmedIrrelevant[idx] = 0;
                    s_cachedWorldUnspecifiedFirstSeenUs[idx] = 0;
                    s_cachedWorldUnspecifiedLastProbeUs[idx] = 0;
                    s_worldIdentityRetryUs[idx] = 0;
                }
                s_cachedWorldPositions[idx] = {};
                s_cachedWorldPositionSampleUs[idx] = 0;
                s_cachedWorldOwnerHandles[idx] = 0;
                s_cachedWorldOwnerEvidence[idx] =
                    static_cast<uint8_t>(esp::data::WorldOwnerEvidence::Unknown);
                s_cachedWorldOwnerSampleUs[idx] = 0;
            }
            if (worldEntities[idx] &&
                worldBasicDetailsComplete[idx] &&
                (worldSceneNodes[idx] ||
                    worldClassKinds[idx] == static_cast<uint8_t>(esp::data::WorldEntityClass::Inferno) ||
                    worldClassKinds[idx] == static_cast<uint8_t>(esp::data::WorldEntityClass::SmokeProjectile))) {
                s_cachedWorldSceneNodes[idx] = worldSceneNodes[idx];
                if (worldClassKinds[idx] != s_worldEntityClassKinds[idx]) {
                    s_cachedWorldPositions[idx] = {};
                    s_cachedWorldPositionSampleUs[idx] = 0;
                    ResetWorldUtilityTrackingSlot(idx);
                }
                const auto refreshedClass = static_cast<esp::data::WorldEntityClass>(worldClassKinds[idx]);
                const bool effectStartChanged =
                    (refreshedClass == esp::data::WorldEntityClass::SmokeProjectile &&
                     worldSmokeTickReadBytes[idx] == sizeof(int) && s_worldPrevSmokeTick[idx] >= 4 &&
                     worldSmokeTick[idx] >= 4 && worldSmokeTick[idx] < 20000000 &&
                     worldSmokeTick[idx] != s_worldPrevSmokeTick[idx]) ||
                    (refreshedClass == esp::data::WorldEntityClass::Inferno &&
                     worldInfernoTickReadBytes[idx] == sizeof(int) && s_worldPrevInfernoTick[idx] >= 4 &&
                     worldInfernoTick[idx] >= 4 && worldInfernoTick[idx] < 20000000 &&
                     worldInfernoTick[idx] != s_worldPrevInfernoTick[idx]);
                if (effectStartChanged) {
                    s_cachedWorldPositions[idx] = {};
                    s_cachedWorldPositionSampleUs[idx] = 0;
                    ResetWorldUtilityTrackingSlot(idx);
                }
                s_worldEntityClassKinds[idx] = worldClassKinds[idx];
                const bool ownerWasRead =
                    esp::data::IsWorldFieldReadComplete(
                        worldOwnerReadBytes[idx],
                        sizeof(uint32_t));
                if (ownerWasRead) {
                    s_cachedWorldOwnerHandles[idx] = worldOwnerHandles[idx];
                    s_cachedWorldOwnerEvidence[idx] = static_cast<uint8_t>(
                        esp::data::ResolveWorldOwnerEvidence(
                            ofs.C_BaseEntity_m_hOwnerEntity > 0,
                            true,
                            worldOwnerHandles[idx]));
                    s_cachedWorldOwnerSampleUs[idx] = nowUs;
                }
                if (worldClassKinds[idx] == static_cast<uint8_t>(esp::data::WorldEntityClass::Inferno) &&
                    worldInfernoOriginReadBytes[idx] == sizeof(Vector3) &&
                    isValidWorldPos(worldInfernoOrigin[idx])) {
                    worldPositions[idx] = worldInfernoOrigin[idx];
                    worldPositionReadBytes[idx] = sizeof(Vector3);
                }
                if (worldClassKinds[idx] == static_cast<uint8_t>(esp::data::WorldEntityClass::SmokeProjectile) &&
                    esp::data::ResolveSmokeOrigin(worldSmokeOrigin[idx], worldSmokeOriginReadBytes[idx],
                        worldSmokeActive[idx], worldSmokeActiveReadBytes[idx],
                        worldSmokeEffectSpawned[idx], worldSmokeSpawnedReadBytes[idx], worldPositions[idx], isValidWorldPos))
                    worldPositionReadBytes[idx] = sizeof(Vector3);
                if ((worldItemDefs[idx] == kWeaponC4Id ||
                     esp::data::IsDroppedWorldItem(worldItemDefs[idx],
                        static_cast<esp::data::WorldEntityClass>(worldClassKinds[idx])) ||
                     worldClassKinds[idx] == static_cast<uint8_t>(esp::data::WorldEntityClass::Inferno)) &&
                    (worldPositionReadBytes[idx] != sizeof(Vector3) || !isValidWorldPos(worldPositions[idx])) &&
                    worldTransformPositionReadBytes[idx] == sizeof(Vector3) &&
                    isValidWorldPos(worldTransformPositions[idx])) {
                    worldPositions[idx] = worldTransformPositions[idx];
                    worldPositionReadBytes[idx] = sizeof(Vector3);
                }
                if (esp::data::IsWorldFieldReadComplete(
                        worldPositionReadBytes[idx],
                        sizeof(Vector3)) &&
                    isValidWorldPos(worldPositions[idx])) {
                    s_cachedWorldPositions[idx] = worldPositions[idx];
                    s_cachedWorldPositionSampleUs[idx] = nowUs;
                } else {
                    // Invalid full reads are not fresh position evidence either.
                    if (esp::data::ShouldCountWorldPositionReadMiss(
                            s_positionReadAttemptedMask[idx] != 0u,
                            esp::data::IsWorldFieldReadComplete(
                                worldPositionReadBytes[idx], sizeof(Vector3)),
                            isValidWorldPos(worldPositions[idx])))
                        ++worldPositionReadMisses;
                    worldPositionReadBytes[idx] = 0;
                    const auto effectClass = static_cast<esp::data::WorldEntityClass>(worldClassKinds[idx]);
                    const bool confirmedEffectAnchor =
                        (effectClass == esp::data::WorldEntityClass::SmokeProjectile &&
                         s_worldSmokeLatched[idx] && s_worldUtilityDeadlinesUs[idx][0] > nowUs) ||
                        (effectClass == esp::data::WorldEntityClass::Inferno &&
                         s_worldInfernoLatched[idx] && s_worldUtilityDeadlinesUs[idx][1] > nowUs);
                    worldPositions[idx] = (confirmedEffectAnchor || esp::data::IsWorldMarkerSourceFresh(
                        s_cachedWorldPositionSampleUs[idx], nowUs))
                            ? s_cachedWorldPositions[idx] : Vector3{};
                }
            } else if (!worldEntities[idx]) {
                s_cachedWorldSceneNodes[idx] = 0;
                s_cachedWorldIdentities[idx] = 0;
                s_cachedWorldDesignerNamePtrs[idx] = 0;
                s_cachedWorldNullNodeRefs[idx] = 0;
                s_cachedWorldNullNodeAtUs[idx] = 0;
                s_cachedWorldConfirmedIrrelevant[idx] = 0;
                s_cachedWorldUnspecifiedFirstSeenUs[idx] = 0;
                s_cachedWorldUnspecifiedLastProbeUs[idx] = 0;
                s_cachedWorldOwnerHandles[idx] = 0;
                s_cachedWorldOwnerEvidence[idx] =
                    static_cast<uint8_t>(esp::data::WorldOwnerEvidence::Unknown);
                s_cachedWorldOwnerSampleUs[idx] = 0;
                s_cachedWorldPositions[idx] = {};
                s_cachedWorldPositionSampleUs[idx] = 0;
                s_worldEntityClassKinds[idx] = 0;
                worldDormantFlags[idx] = 0;
            }
            const bool c4Candidate =
                worldItemDefs[idx] == kWeaponC4Id ||
                s_worldEntityItemIds[idx] == kWeaponC4Id;
            if (c4Candidate && worldDomainBombRescueDue) {
                const bool positionComplete =
                    esp::data::IsWorldFieldReadComplete(
                        worldPositionReadBytes[idx],
                        sizeof(Vector3)) &&
                    isValidWorldPos(worldPositions[idx]);
                const bool ownerComplete =
                    ofs.C_BaseEntity_m_hOwnerEntity <= 0 ||
                    esp::data::IsWorldFieldReadComplete(
                        worldOwnerReadBytes[idx],
                        sizeof(uint32_t));
                const bool dropTickComplete =
                    ofs.C_CSWeaponBase_m_nDropTick <= 0 ||
                    esp::data::IsWorldFieldReadComplete(
                        worldDropTickReadBytes[idx],
                        sizeof(uint32_t));
                const bool dormantComplete =
                    ofs.CGameSceneNode_m_bDormant <= 0 ||
                    esp::data::IsWorldFieldReadComplete(
                        worldDormantReadBytes[idx],
                        sizeof(uint8_t));
                worldC4DynamicComplete[idx] =
                    worldBasicDetailsComplete[idx] &&
                    positionComplete &&
                    ownerComplete &&
                    dropTickComplete &&
                    dormantComplete
                        ? 1u
                        : 0u;
                if (!worldC4DynamicComplete[idx])
                    worldScanC4ReadIncomplete = true;
            }
        }
        int worldProcessCount = 0;
        for (int candidateIdx = 0; candidateIdx < worldCandidateCount; ++candidateIdx) {
            const int idx = s_worldCandidateIndices[candidateIdx];
            const bool hadTrackedState = shouldTrackWorldSlotForDueDomains(idx);
            if (!worldEntityReadComplete[idx])
                continue;
            if (!worldEntities[idx]) {
                if (hadTrackedState)
                    s_worldProcessIndices[worldProcessCount++] = idx;
                continue;
            }
            if (!worldBasicDetailsComplete[idx])
                continue;
            const uint16_t itemId = worldItemDefs[idx];
            const uint32_t subclassId = worldSubclassIds[idx];
            const bool freshlyReadInferno =
                wantsWorldUtilityData &&
                worldClassKinds[idx] == static_cast<uint8_t>(esp::data::WorldEntityClass::Inferno) &&
                (worldInfernoBurningReadBytes[idx] != 0u || worldInfernoTickReadBytes[idx] != 0u);
            const bool featureRelevantEntity =
                (worldDomainBombRescueDue && (itemId == kWeaponC4Id ||
                    worldClassKinds[idx] == static_cast<uint8_t>(esp::data::WorldEntityClass::PlantedC4))) ||
                (worldDomainDroppedItemsDue &&
                 esp::data::IsDroppedWorldItem(itemId,
                     static_cast<esp::data::WorldEntityClass>(worldClassKinds[idx]))) ||
                ((worldDomainActiveUtilityDue || freshlyReadInferno) &&
                 (isUtilityWorldItemId(itemId) ||
                  esp::data::IsWorldUtilityClass(
                      static_cast<esp::data::WorldEntityClass>(worldClassKinds[idx])) ||
                  hasTrackedSubclass(s_worldSmokeSubclassIds, subclassId) ||
                  hasTrackedSubclass(s_worldDecoySubclassIds, subclassId) ||
                  hasTrackedSubclass(s_worldHeSubclassIds, subclassId) ||
                  hasTrackedSubclass(s_worldInfernoSubclassIds, subclassId) ||
                  hasTrackedSubclass(s_worldMolotovSubclassIds, subclassId) ||
                  s_worldUtilityHasHistory[idx]));
            if (s_worldEntityChangedFlags[idx] != 0 ||
                hadTrackedState ||
                featureRelevantEntity) {
                s_worldProcessIndices[worldProcessCount++] = idx;
            }
        }
        static thread_local int s_worldUtilityProcessIndices[kMaxTrackedWorldEntities + 1];
        int worldUtilityProcessCount = 0;
        for (int processIdx = 0; processIdx < worldProcessCount; ++processIdx) {
            const int idx = s_worldProcessIndices[processIdx];
            if (!worldEntities[idx])
                continue;

            const uint16_t itemId = worldItemDefs[idx];
            const uint32_t subclassId = worldSubclassIds[idx];
            const bool utilityCandidate =
                worldDomainActiveUtilityDue &&
                (isUtilityWorldItemId(itemId) ||
                 esp::data::IsWorldUtilityClass(
                     static_cast<esp::data::WorldEntityClass>(worldClassKinds[idx])) ||
                 hasTrackedSubclass(s_worldSmokeSubclassIds, subclassId) ||
                 hasTrackedSubclass(s_worldDecoySubclassIds, subclassId) ||
                  hasTrackedSubclass(s_worldHeSubclassIds, subclassId) ||
                  hasTrackedSubclass(s_worldInfernoSubclassIds, subclassId) ||
                  hasTrackedSubclass(s_worldMolotovSubclassIds, subclassId) ||
                  hasTrackedWorldUtilityState(idx));
            if (utilityCandidate)
                s_worldUtilityProcessIndices[worldUtilityProcessCount++] = idx;
        }

        int worldClassifiedCandidateCount = 0;
        int worldIdentityPendingCount = 0;
        uint64_t worldReadCounts = 0;
        for (int candidateIdx = 0; candidateIdx < worldCandidateCount; ++candidateIdx) {
            const int idx = s_worldCandidateIndices[candidateIdx];
            if (!worldEntities[idx])
                continue;
            if (worldEntityReadComplete[idx])
                worldReadCounts += 1ull;
            if (worldBasicDetailsComplete[idx])
                worldReadCounts += 1ull << 16;
            if (worldIdentityReadBytes[idx] == sizeof(uintptr_t) && isLikelyGamePointer(worldIdentities[idx]))
                worldReadCounts += 1ull << 32;
            if (!esp::data::ReadWorldDesignerName(worldDesignerNames[idx], sizeof(worldDesignerNames[idx]), worldDesignerNameReadBytes[idx]).empty())
                worldReadCounts += 1ull << 48;
            if (worldClassKinds[idx] != static_cast<uint8_t>(esp::data::WorldEntityClass::Unknown)) {
                ++worldClassifiedCandidateCount;
            } else if (worldSubclassIds[idx] != 0u || worldItemDefs[idx] != 0u) {
                ++worldIdentityPendingCount;
            }
        }
        s_worldTrackedEntityCountStat.store(s_worldTrackedIndexCount, std::memory_order_relaxed);
        s_worldCandidateCountStat.store(worldCandidateCount, std::memory_order_relaxed);
        s_worldUtilityCandidateCountStat.store(worldUtilityProcessCount, std::memory_order_relaxed);
        s_worldClassifiedCandidateCountStat.store(worldClassifiedCandidateCount, std::memory_order_relaxed);
        s_worldIdentityPendingCountStat.store(worldIdentityPendingCount, std::memory_order_relaxed);
        s_worldReadCountsStat.store(worldReadCounts, std::memory_order_relaxed);
        s_worldReadDemandStat.store(
            (wantsEspWorld ? 1u : 0u) | (webRadarDemandActive ? 2u : 0u) |
            (wantsWorldUtilityData ? 4u : 0u) | (worldDomainActiveUtilityDue ? 8u : 0u) |
            (ofs.CEntityInstance_m_pEntity > 0 && ofs.CEntityIdentity_m_designerName > 0 ? 16u : 0u) |
            (ofs.C_SmokeGrenadeProjectile_m_vSmokeDetonationPos > 0 ? 32u : 0u) |
            (ofs.C_Inferno_m_firePositions > 0 ? 64u : 0u), std::memory_order_relaxed);

        worldPass.Step(WorldPhase::Markers, TickNowUs());
        #include "world_parts/world_marker_synthesis.inl"
        #include "world_parts/world_process_entities.inl"
        if (worldScanCommitted)
            retainWorldMarkers();
        if (updateInfernoDiagnostics) {
            for (int markerIdx = 0; markerIdx < scannedMarkerCount; ++markerIdx) {
                if (scannedMarkers[markerIdx].valid && scannedMarkers[markerIdx].type == WorldMarkerType::Inferno)
                    countInfernoStage(6);
            }
            infernoStages[7] =
                (ofs.C_Inferno_m_nFireEffectTickBegin > 0 ? 1u : 0u) |
                (ofs.C_Inferno_m_nFireLifetime > 0 ? 2u : 0u) |
                (ofs.C_Inferno_m_fireCount > 0 ? 4u : 0u) |
                (ofs.C_Inferno_m_firePositions > 0 ? 8u : 0u) |
                (ofs.C_Inferno_m_bFireIsBurning > 0 ? 16u : 0u) |
                (ofs.C_Inferno_m_bInPostEffectTime > 0 ? 32u : 0u);
            uint64_t packedInfernoStages = 0;
            for (size_t stage = 0; stage < std::size(infernoStages); ++stage)
                packedInfernoStages |= static_cast<uint64_t>(infernoStages[stage]) << (stage * 8);
            s_worldInfernoReadsStat.store(packedInfernoStages, std::memory_order_relaxed);
            s_worldInfernoProbeStat.store(static_cast<uint32_t>(infernoProbeCount) |
                (static_cast<uint32_t>(infernoProbeAccepted) << 16), std::memory_order_relaxed);
        }
    } else if (kDebugWorldUtility) {
        static uint32_t s_dbgSkipScan = 0;
        ++s_dbgSkipScan;
        if ((s_dbgSkipScan % 24u) == 0u) {
            const bool modeEnabled = (wantsEspWorld || wantsEspBombInfo || wantsRadarShowBomb || webRadarDemandActive);
            const uint64_t sinceLast = nowUs - s_lastWorldScanUs;
            DmaLogPrintf(
                "[DEBUG] WorldESP skipped: mode=%d gate=%d since=%llu entityList=%d posOfs=%d highest=%d shouldScan=%d",
                modeEnabled ? 1 : 0,
                (sinceLast >= 120000) ? 1 : 0,
                static_cast<unsigned long long>(sinceLast),
                entityList ? 1 : 0,
                (ofs.CGameSceneNode_m_vecAbsOrigin > 0) ? 1 : 0,
                highestEntityIndex,
                shouldScanWorld ? 1 : 0);
        }
    }
    if (!liveWorldContext) {
        for (int i = 0; i < s_worldMarkerCount && i < 256; ++i)
            s_worldMarkers[i].valid = false;
        s_worldMarkerCount = 0;
        s_lastWorldScanUs = 0;
        s_worldTrackedEntityCountStat.store(0, std::memory_order_relaxed);
        s_worldCandidateCountStat.store(0, std::memory_order_relaxed);
        s_worldUtilityCandidateCountStat.store(0, std::memory_order_relaxed);
        s_worldClassifiedCandidateCountStat.store(0, std::memory_order_relaxed);
        s_worldIdentityPendingCountStat.store(0, std::memory_order_relaxed);
        s_worldInfernoReadsStat.store(0, std::memory_order_relaxed);
        s_worldInfernoProbeStat.store(0, std::memory_order_relaxed);
    }
    if (worldScanAttempted)
        s_lastWorldFailedAttemptUs = worldScanCommitted ? 0u : nowUs;

    const bool worldSubsystemActive =
        liveWorldContext &&
        (wantsWorldUtilityMarkers ||
         wantsDroppedItemMarkers ||
         wantsBombConsumers);
    if (!worldSubsystemActive) {
        SetSubsystemUnknown(RuntimeSubsystem::World);
    } else if (shouldScanWorld) {
        if (worldScanAttempted && worldScanCommitted) {
            MarkSubsystemHealthy(RuntimeSubsystem::World, nowUs);
        } else if (worldScanAttempted || (entityList && ofs.CGameSceneNode_m_vecAbsOrigin > 0)) {
            MarkSubsystemDegraded(RuntimeSubsystem::World, nowUs);
        } else {
            SetSubsystemUnknown(RuntimeSubsystem::World);
        }
    }
    uint16_t localWeaponIdResolved = s_localWeaponId;
