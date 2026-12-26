    const uint64_t worldSceneResetUs = s_lastSceneResetUs.load(std::memory_order_relaxed);
    const uint64_t worldSceneResetAge = nowUs >= worldSceneResetUs ? nowUs - worldSceneResetUs : 0;
    const bool worldScanAllowed =
        esp::data::IsWorldScanAllowed(liveWorldContext, worldSceneResetAge);
    const bool bombRescueScanAllowed =
        esp::data::IsWorldBombRescueScanAllowed(liveWorldContext, worldSceneResetAge);
    bool worldScanCommitted = false;

    static uint64_t s_worldCacheResetSerial = 0;
    static uint64_t s_worldDataCacheEpoch = 0;
    static float s_prevWorldGameTime = 0.0f;
    static uint32_t s_worldWarmupScans = 0;
    static uint64_t s_lastWorldUtilityDetailScanUs = 0;
    static uint64_t s_lastWorldUtilityProbeScanUs = 0;
    static uint32_t s_worldDiscoveryShard = 0;
    static uint32_t s_worldIdleScanStreak = 0;
    static uint64_t s_lastWorldBombRescueScanUs = 0;
    static uint64_t s_lastWorldBombDiscoveryAttemptUs = 0;
    static uint64_t s_lastWorldFailedAttemptUs = 0;
    static uint64_t s_lastWorldDroppedItemsScanUs = 0;
    static uint64_t s_lastWorldActiveUtilityScanUs = 0;
    static uint64_t s_lastWorldSlowDiscoveryScanUs = 0;
    static bool s_prevWorldLiveContext = false;

    const bool bombOnlyWorldMode =
        wantsBombConsumers &&
        !wantsDroppedItemMarkers &&
        !wantsWorldUtilityData;
    // Drop / undrop edges: stale C4 entity indices from the previous round must
    // not pin bomb rescue to a recycled ghost at the old origin.
    static bool s_prevWorldBombDroppedByRules = false;
    static bool s_prevWorldBombPlantedByRules = false;
    if ((bombDroppedByRules != s_prevWorldBombDroppedByRules) ||
        (bombPlantedByRules != s_prevWorldBombPlantedByRules) ||
        (!liveWorldContext && s_prevWorldLiveContext)) {
        std::memset(s_worldBombCandidateSlots, 0, sizeof(s_worldBombCandidateSlots));
        s_worldBombCandidateSlotCount = 0;
        s_lastWorldBombRescueScanUs = 0;
        s_lastWorldBombDiscoveryAttemptUs = 0;
    }
    s_prevWorldBombDroppedByRules = bombDroppedByRules;
    s_prevWorldBombPlantedByRules = bombPlantedByRules;

    const uint64_t worldCacheSceneResetSerial = s_sceneResetSerial.load(std::memory_order_relaxed);
    const bool worldContextReset =
        (s_worldCacheResetSerial != worldCacheSceneResetSerial) ||
        (!liveWorldContext && s_prevWorldLiveContext);
    const bool worldClockReset = currentGameTimeFresh && currentGameTime > 0.0f &&
        ((s_prevWorldGameTime > 5.0f && currentGameTime + 1.0f < s_prevWorldGameTime) ||
         (currentGameTime < 1.0f && s_prevWorldGameTime > 60.0f));
    if (worldContextReset || bombRoundChangedThisTick || worldClockReset) {
        s_worldCacheResetSerial = worldCacheSceneResetSerial;
        ++s_worldDataCacheEpoch;
        s_prevWorldGameTime = 0.0f;
        s_worldWarmupScans = 0;
        s_lastWorldUtilityDetailScanUs = 0;
        s_lastWorldUtilityProbeScanUs = 0;
        s_worldDiscoveryShard = 0;
        s_worldIdleScanStreak = 0;
        s_lastWorldBombRescueScanUs = 0;
        s_lastWorldBombDiscoveryAttemptUs = 0;
        s_lastWorldDroppedItemsScanUs = 0;
        s_lastWorldActiveUtilityScanUs = 0;
        s_lastWorldSlowDiscoveryScanUs = 0;
        s_lastWorldFailedAttemptUs = 0;
        std::memset(s_worldBombCandidateSlots, 0, sizeof(s_worldBombCandidateSlots));
        s_worldBombCandidateSlotCount = 0;
        ResetWorldUtilityTrackingState();
        std::memset(s_worldMarkers, 0, sizeof(s_worldMarkers));
        s_worldMarkerCount = 0;
    }
    if (currentGameTimeFresh && std::isfinite(currentGameTime) && currentGameTime > 0.0f)
        s_prevWorldGameTime = currentGameTime;
    s_prevWorldLiveContext = liveWorldContext;

    const bool hasKnownBombCandidateSlots = (s_worldBombCandidateSlotCount != 0u);
    
    
    
    
    
    const bool bombStateKnownCarried =
        !bombPlantedByRules && !bombDroppedByRules &&
        !s_bombState.dropped && !s_bombState.planted &&
        (s_bombState.sourceFlags &
            (esp::BombResolveSourceCarrySignal |
             esp::BombResolveSourceCarrySticky |
             esp::BombResolveSourceAttachGrace)) != 0u &&
        s_bombState.confidence >= 180;
    const bool bombStateHasPosition =
        s_bombState.planted || bombStateKnownCarried ||
        (s_bombState.dropped && isValidWorldPos(s_bombState.position));
    const bool bombEntityCandidatePosValid =
        bombStateKnownCarried ||
        (weaponC4Entity != 0 &&
         weaponC4PosValid &&
         isValidWorldPos(weaponC4WorldPos));
    const bool bombRulesDroppedWorldValidation =
        wantsBombConsumers &&
        bombDroppedByRules &&
        !bombPlantedByRules;
    const bool bombFallbackRescueNeeded =
        plantedBombRescueNeeded ||
        (wantsBombConsumers &&
        !bombPlantedByRules &&
        (!bombStateHasPosition ||
         !bombEntityCandidatePosValid ||
         bombRulesDroppedWorldValidation));
    const bool confirmedDroppedBombPosition =
        s_bombState.dropped &&
        s_bombState.confidence >= esp::data::kDroppedC4ConfirmedScore &&
        isValidWorldPos(s_bombState.position);
    const bool periodicBombDiscoveryDue =
        esp::data::ShouldForceBombWorldDiscovery(
            bombRulesDroppedWorldValidation,
            hasKnownBombCandidateSlots,
            confirmedDroppedBombPosition,
            s_lastWorldBombDiscoveryAttemptUs,
            nowUs);
    const bool bombRescueDiscoveryNeeded =
        bombFallbackRescueNeeded &&
        (!hasKnownBombCandidateSlots ||
         !confirmedDroppedBombPosition ||
         periodicBombDiscoveryDue);
    const bool droppedPositionFresh = confirmedDroppedBombPosition &&
        esp::data::IsBombPositionSampleFresh(s_bombState.positionSampleTimeUs, nowUs,
            esp::data::kWeaponC4PositionFreshUs);
    const bool urgentBombRescue = plantedBombRescueNeeded ||
        ((bombRulesDroppedWorldValidation || s_bombState.dropped) && !droppedPositionFresh);
    const bool forceBombWorldDiscovery = worldScanAllowed && esp::data::ShouldRunBombDiscovery(
        wantsBombConsumers && bombRescueDiscoveryNeeded, urgentBombRescue,
        s_lastWorldBombDiscoveryAttemptUs, nowUs);

    const bool wantsGeneralWorldScan = wantsDroppedItemMarkers || wantsWorldUtilityData;
    const bool worldIdleDiscovery = esp::data::ShouldUseWorldIdleDiscovery(
        forceBombWorldDiscovery,
        wantsGeneralWorldScan,
        s_worldIdleScanStreak,
        s_worldTrackedIndexCount,
        s_worldMarkerCount);
    const esp::data::WorldDomainCadence worldCadence =
        esp::data::CalculateWorldDomainCadence(
            highestEntityIndex,
            wantsWorldProjectiles,
            forceBombWorldDiscovery,
            worldIdleDiscovery,
            s_worldWarmupScans);
    const bool heavyWorldCadence = highestEntityIndex > 1200;
    const uint64_t effectiveWorldUtilityDetailIntervalUs =
        worldCadence.utilityDetailIntervalUs;
    const uint64_t effectiveWorldUtilityProbeIntervalUs =
        worldCadence.utilityProbeIntervalUs;
    uint32_t worldDiscoveryShardCount =
        worldCadence.discoveryShardCount;
    if (!forceBombWorldDiscovery && s_worldWarmupScans >= 2u && highestEntityIndex > 800)
        worldDiscoveryShardCount = (std::min)(worldDiscoveryShardCount + 1u, 6u);
    const uint32_t activeWorldDiscoveryShard =
        (worldDiscoveryShardCount > 1u) ? (s_worldDiscoveryShard % worldDiscoveryShardCount) : 0u;

    const uint64_t worldDroppedItemsIntervalUs =
        worldCadence.droppedItemsIntervalUs;
    const uint64_t worldActiveUtilityIntervalUs =
        worldCadence.activeUtilityIntervalUs;
    const uint64_t worldSlowDiscoveryIntervalUs = esp::data::WorldDiscoverySliceIntervalUs(
        worldCadence.slowDiscoveryIntervalUs, worldDiscoveryShardCount);
    const uint64_t worldBombRescueIntervalUs =
        worldCadence.bombRescueIntervalUs;

    const bool worldDomainBombRescueDue =
        bombRescueScanAllowed &&
        bombFallbackRescueNeeded &&
        (forceBombWorldDiscovery || ((urgentBombRescue || hasKnownBombCandidateSlots) &&
            esp::data::IsWorldScanDue(s_lastWorldBombRescueScanUs, nowUs, worldBombRescueIntervalUs)));
    const bool worldDomainDroppedItemsDue =
        worldScanAllowed &&
        wantsDroppedItemMarkers &&
        (nowUs - s_lastWorldDroppedItemsScanUs) >= worldDroppedItemsIntervalUs;
    const bool worldDomainActiveUtilityDue =
        worldScanAllowed &&
        wantsWorldUtilityData &&
        (nowUs - s_lastWorldActiveUtilityScanUs) >= worldActiveUtilityIntervalUs;
    const bool worldDomainSlowDiscoveryDue =
        forceBombWorldDiscovery || (worldScanAllowed && wantsGeneralWorldScan &&
            esp::data::IsWorldScanDue(s_lastWorldSlowDiscoveryScanUs, nowUs, worldSlowDiscoveryIntervalUs));

    const bool worldScanDue =
        worldDomainBombRescueDue ||
        worldDomainDroppedItemsDue ||
        worldDomainActiveUtilityDue ||
        worldDomainSlowDiscoveryDue;
    constexpr uint64_t kWorldHeavyLaneMaximumDeferralUs = 8000u;
    const bool worldMaximumDeferralElapsed =
        (worldDomainDroppedItemsDue &&
         (nowUs - s_lastWorldDroppedItemsScanUs) >=
             worldDroppedItemsIntervalUs + kWorldHeavyLaneMaximumDeferralUs) ||
        (worldDomainBombRescueDue &&
         esp::data::IsWorldScanDue(s_lastWorldBombRescueScanUs, nowUs,
             worldBombRescueIntervalUs + kWorldHeavyLaneMaximumDeferralUs)) ||
        (worldDomainActiveUtilityDue &&
         (nowUs - s_lastWorldActiveUtilityScanUs) >=
             worldActiveUtilityIntervalUs + kWorldHeavyLaneMaximumDeferralUs) ||
        (worldDomainSlowDiscoveryDue &&
         (nowUs - s_lastWorldSlowDiscoveryScanUs) >=
             worldSlowDiscoveryIntervalUs + kWorldHeavyLaneMaximumDeferralUs);
    const bool optionalWorldLaneCollision =
        _playerHierarchyActiveTick ||
        _playerAuxActiveTick ||
        _inventoryActiveTick ||
        _inventoryFullTick ||
        _boneReadsActiveTick;
    const bool worldScanAdmissible = worldScanDue && (urgentBombRescue ||
        esp::data::IsWorldScanDue(s_lastWorldFailedAttemptUs, nowUs, 4000u));
    const bool worldUrgentNow = worldDomainBombRescueDue && urgentBombRescue;
    const bool heavyWorldScanDue = worldDomainSlowDiscoveryDue ||
        ((worldDomainDroppedItemsDue || worldDomainActiveUtilityDue) && s_worldTrackedIndexCount == 0);
    const bool deferToReservedWorldLane = worldScanAdmissible && heavyWorldScanDue &&
        !worldUrgentNow && optionalWorldLaneCollision && !reservedWorldLane;
    if (deferToReservedWorldLane && entityList && highestEntityIndex >= esp::data::kFirstWorldEntitySlot &&
        ofs.CGameSceneNode_m_vecAbsOrigin > 0) {
        worldReadReservation.Request(worldCacheSceneResetSerial, nowUs);
        s_worldReadScheduleStats[esp::data::WorldYieldedToOptional].fetch_add(1, std::memory_order_relaxed);
    }
    const bool shouldScanWorld = !deferToReservedWorldLane && esp::data::ShouldRunScheduledWorldScan(
        worldScanAdmissible,
        worldUrgentNow,
        _playerHierarchyActiveTick || optionalWorldLaneCollision,
        worldMaximumDeferralElapsed && esp::data::IsWorldScanDue(
            s_lastWorldFailedAttemptUs, nowUs, kWorldHeavyLaneMaximumDeferralUs));
