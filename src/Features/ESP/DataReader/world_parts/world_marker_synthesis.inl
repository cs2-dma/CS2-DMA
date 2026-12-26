        bool worldPositionsOk = worldScanOk;
        const bool reuseCachedWorldUtilityDetails =
            worldScanOk &&
            worldPositionsOk &&
            wantsWorldUtilityData &&
            !shouldReadWorldUtilityDetails;

        int scannedDroppedWeaponCount = 0;
        int scannedDroppedBombCount = 0;
        int scannedUtilityEffectCount = 0;
        int scannedProjectileCount = 0;
        uintptr_t emittingWorldEntity = 0;
        int emittingWorldSlot = 0;
        uint64_t emittingWorldSampleUs = 0;
        std::array<std::bitset<kMaxTrackedWorldEntities + 1>,
            static_cast<size_t>(WorldMarkerType::DecoyProjectile) + 1> emittedWorldMarkers{};
        auto pushWorldMarker = [&](WorldMarkerType type, const Vector3& pos, uint16_t weaponId, float lifeHint, uint64_t expiresAtUs) {
            if (!IsFiniteVec(pos))
                return;
            if (std::fabs(pos.x) < 1.0f && std::fabs(pos.y) < 1.0f && std::fabs(pos.z) < 1.0f)
                return;
            if (scannedMarkerCount >= static_cast<int>(std::size(scannedMarkers))) {
                ++worldMarkerCapacityDrops;
                return;
            }
            if (type == WorldMarkerType::DroppedWeapon && weaponId == kWeaponC4Id) {
                if (scannedDroppedBombCount >= esp::data::kMaxDroppedBombMarkers) {
                    ++worldMarkerCapacityDrops;
                    return;
                }
                ++scannedDroppedBombCount;
            } else if (type == WorldMarkerType::DroppedWeapon) {
                if (scannedDroppedWeaponCount >= esp::data::kMaxDroppedWeaponMarkers) {
                    ++worldMarkerCapacityDrops;
                    return;
                }
                ++scannedDroppedWeaponCount;
            } else {
                const bool isProjectile =
                    type == WorldMarkerType::SmokeProjectile ||
                    type == WorldMarkerType::MolotovProjectile ||
                    type == WorldMarkerType::DecoyProjectile;
                if (isProjectile) {
                    if (scannedProjectileCount >= esp::data::kMaxProjectileMarkers) {
                        ++worldMarkerCapacityDrops;
                        return;
                    }
                    ++scannedProjectileCount;
                } else {
                    if (scannedUtilityEffectCount >= esp::data::kMaxUtilityEffectMarkers) {
                        ++worldMarkerCapacityDrops;
                        return;
                    }
                    ++scannedUtilityEffectCount;
                }
            }
            WorldMarker& m = scannedMarkers[scannedMarkerCount++];
            m.valid = true;
            m.type = type;
            m.position = pos;
            m.weaponId = weaponId;
            m.lifeHint = lifeHint;
            m.expiresUs = expiresAtUs;
            m.sourceEntity = emittingWorldEntity;
            m.sourceSlot = static_cast<uint16_t>(emittingWorldSlot);
            m.sourceSampleUs = emittingWorldSampleUs;
            emittedWorldMarkers[static_cast<size_t>(type)].set(static_cast<size_t>(emittingWorldSlot));
        };

        // World domains run at independent cadences. Preserve markers owned by
        // domains that were not refreshed by this scan; otherwise a bomb-only
        // rescue pass can erase a valid smoke/inferno marker between utility
        // passes.
        auto retainWorldMarkers = [&] {
        for (int markerIndex = 0; markerIndex < s_worldMarkerCount && markerIndex < std::ssize(s_worldMarkers); ++markerIndex) {
            const WorldMarker& marker = s_worldMarkers[markerIndex];
            if (!esp::data::IsWorldMarkerLifetimeValid(
                    marker.valid, marker.sourceSampleUs, marker.expiresUs, nowUs))
                continue;

            esp::data::WorldMarkerDomain markerDomain =
                esp::data::WorldMarkerDomain::ActiveUtility;
            if (marker.type == WorldMarkerType::DroppedWeapon) {
                markerDomain = marker.weaponId == kWeaponC4Id
                    ? esp::data::WorldMarkerDomain::DroppedBomb
                    : esp::data::WorldMarkerDomain::DroppedItem;
            }
            const int sourceSlot = static_cast<int>(marker.sourceSlot);
            const bool validSourceSlot = sourceSlot >= esp::data::kFirstWorldEntitySlot &&
                sourceSlot <= kMaxTrackedWorldEntities;
            if (!validSourceSlot || emittedWorldMarkers[static_cast<size_t>(marker.type)].test(sourceSlot))
                continue;
            const bool sourceReplaced = validSourceSlot &&
                s_worldCandidateMask[sourceSlot] != 0 &&
                worldEntityReadComplete[sourceSlot] != 0 &&
                worldEntities[sourceSlot] != marker.sourceEntity;
            if (sourceReplaced)
                continue;
            const bool slotSampled = s_worldCandidateMask[sourceSlot] != 0 &&
                worldEntityReadComplete[sourceSlot] != 0;
            if (markerDomain == esp::data::WorldMarkerDomain::DroppedItem) {
                if (!wantsDroppedItemMarkers || marker.weaponId >= espItemEnabledMaskSnapshot.size() ||
                    !espItemEnabledMaskSnapshot.test(marker.weaponId))
                    continue;
                if (slotSampled && (worldSceneNodeChanged[sourceSlot] != 0u ||
                    esp::data::ResolveWorldOwnerEvidence(ofs.C_BaseEntity_m_hOwnerEntity > 0,
                        worldOwnerReadBytes[sourceSlot] == sizeof(uint32_t), worldOwnerHandles[sourceSlot]) ==
                        esp::data::WorldOwnerEvidence::Held ||
                    (worldBasicDetailsComplete[sourceSlot] != 0u &&
                     worldClassKinds[sourceSlot] != static_cast<uint8_t>(esp::data::WorldEntityClass::Unknown) &&
                     (!esp::data::IsDroppedWorldItem(worldItemDefs[sourceSlot],
                        static_cast<esp::data::WorldEntityClass>(worldClassKinds[sourceSlot])) ||
                      worldItemDefs[sourceSlot] != marker.weaponId))))
                    continue;
            }
            const bool ownerEvidenceAvailable = markerDomain == esp::data::WorldMarkerDomain::ActiveUtility ||
                esp::data::IsWorldOwnerEvidenceFresh(
                    static_cast<esp::data::WorldOwnerEvidence>(s_cachedWorldOwnerEvidence[sourceSlot]),
                    s_cachedWorldOwnerSampleUs[sourceSlot], nowUs);
            const bool currentDetailsComplete = worldBasicDetailsComplete[sourceSlot] != 0 && ownerEvidenceAvailable &&
                (markerDomain != esp::data::WorldMarkerDomain::DroppedItem ||
                    (worldPositionReadBytes[sourceSlot] == sizeof(Vector3) && isValidWorldPos(worldPositions[sourceSlot])));
            const bool preserveByDomain = esp::data::ShouldPreserveWorldMarker(
                markerDomain,
                worldDomainBombRescueDue,
                worldDomainDroppedItemsDue,
                worldDomainActiveUtilityDue);
            const bool retainIncompleteSlot = !preserveByDomain &&
                esp::data::ShouldHoldWorldMarkerOnReadGap(
                    marker.sourceEntity, s_worldCandidateMask[sourceSlot] != 0,
                    worldEntityReadComplete[sourceSlot] != 0,
                    worldEntities[sourceSlot], currentDetailsComplete,
                    marker.sourceSampleUs, nowUs);
            if (preserveByDomain || retainIncompleteSlot) {
                const int before = scannedMarkerCount;
                emittingWorldEntity = marker.sourceEntity;
                emittingWorldSlot = sourceSlot;
                emittingWorldSampleUs = marker.sourceSampleUs;
                pushWorldMarker(
                    marker.type,
                    marker.position,
                    marker.weaponId,
                    marker.lifeHint,
                    marker.expiresUs);
                if (scannedMarkerCount > before) {
                    scannedMarkers[scannedMarkerCount - 1] = marker;
                    if (retainIncompleteSlot && s_worldCandidateMask[sourceSlot] != 0u)
                        ++worldMarkerReadGapHolds;
                }
            }
        }
        };

        if (s_worldWarmupScans < 2u)
            ++s_worldWarmupScans;
        const bool warmupWorldScan = (s_worldWarmupScans < 2u);

        if (intervalPerTick > 0.0001f && intervalPerTick < 0.10f)
            s_lastStableIntervalPerTick = intervalPerTick;
        const float safeIntervalPerTick = s_lastStableIntervalPerTick;
        // A frozen extrapolated clock is not a new measurement. Repeatedly
        // converting it into now + remaining would keep extending every timer.
        const float utilityGameTime = currentGameTimeFresh ||
            esp::data::IsWorldMarkerSourceFresh(s_lastStableGameTimeUs, nowUs)
                ? currentGameTime : 0.0f;
        auto calcRemainingFromTick = [&](int tickStart, float durationSec) -> float {
            return esp::data::CalculateUtilityRemainingFromTick(
                tickStart,
                durationSec,
                safeIntervalPerTick,
                utilityGameTime);
        };

        auto pushUtility = [&](bool signal,
                               bool terminal,
                               float remainingSec,
                               esp::data::UtilityTimerSource timerSource,
                               bool& latched,
                               uint64_t& startUs,
                               uint64_t& deadlineUs,
                               uint64_t fallbackDurationUs,
                               WorldMarkerType type,
                               uint16_t weaponId,
                               const Vector3& pos,
                               float lifeHint) {
            if (terminal)
                emittedWorldMarkers[static_cast<size_t>(type)].set(static_cast<size_t>(emittingWorldSlot));
            const uint64_t expiresAt = esp::data::UpdateUtilityMarkerDeadline(
                signal, terminal, remainingSec, nowUs, fallbackDurationUs, deadlineUs, timerSource);
            latched = expiresAt > nowUs;
            if (!latched) {
                startUs = 0;
                return;
            }
            if (startUs == 0)
                startUs = nowUs;
            pushWorldMarker(type, pos, weaponId, lifeHint, expiresAt);
        };

        constexpr float kSmokeDurationSec = esp::data::kSmokeDurationSec;
        constexpr float kDecoyDurationSec = esp::data::kDecoyDurationSec;
        constexpr float kExplosiveDurationSec = esp::data::kExplosiveDurationSec;
        constexpr uint64_t kSmokeFallbackUs = esp::data::kSmokeFallbackUs;
        constexpr uint64_t kDecoyFallbackUs = esp::data::kDecoyFallbackUs;
        constexpr uint64_t kExplosiveFallbackUs = esp::data::kExplosiveFallbackUs;
        struct DebugSample {
            int idx = 0;
            uint16_t itemId = 0;
            uint32_t owner = 0;
            int smokeTick = 0;
            int infernoTick = 0;
            int decoyTick = 0;
            int decoyClientTick = 0;
            int explodeTick = 0;
            int infernoFireCount = 0;
            int smokeActive = 0;
            float smokeRemaining = 0.0f;
            float infernoRemaining = 0.0f;
            float decoyRemaining = 0.0f;
            float explodeRemaining = 0.0f;
        };
        int dbgRawSmoke = 0, dbgRawInferno = 0, dbgRawDecoy = 0, dbgRawExplosive = 0;
        int dbgSignalSmoke = 0, dbgSignalInferno = 0, dbgSignalDecoy = 0, dbgSignalExplosive = 0;
        int dbgEvidenceEntities = 0, dbgNoSignalSamples = 0;
        int dbgTimerTick = 0, dbgTimerEffect = 0, dbgTimerStationary = 0, dbgTimerTerminal = 0;
        DebugSample dbgSamples[3] = {};
        auto bumpEvidenceCounter = [](bool evidence, uint8_t& counter) {
            if (!evidence) {
                counter = 0;
                return;
            }
            if (counter < 0xFFu)
                ++counter;
        };

        // Capacity selection happens after entity processing, at publication.
