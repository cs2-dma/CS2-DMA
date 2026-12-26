        constexpr int kMaxInfernoIdentityProbes = 12;
        constexpr uint64_t kNewbornUnspecifiedFireProbeWindowUs = 1500000u;
        constexpr uint64_t kNewbornUnspecifiedFireProbeIntervalUs = 100000u;
        std::array<int, kMaxInfernoIdentityProbes> infernoProbeSlots{};
        int infernoProbeCount = 0;
        int infernoProbeAccepted = 0;
        static uint64_t s_fireProbeEpoch = 0;
        static int s_fireProbeCursor = esp::data::kFirstWorldEntitySlot;
        if (s_fireProbeEpoch != s_worldDataCacheEpoch || s_fireProbeCursor > worldLimit) {
            s_fireProbeEpoch = s_worldDataCacheEpoch;
            s_fireProbeCursor = esp::data::kFirstWorldEntitySlot;
        }
        if (worldScanOk && shouldReadWorldIdentityProbeDetails &&
            cachedUnknownIdentityRefreshCount > 0)
            s_lastWorldUtilityProbeScanUs = nowUs;
        const bool infernoProbeClockFresh =
            currentGameTimeFresh ||
            esp::data::IsWorldMarkerSourceFresh(s_lastStableGameTimeUs, nowUs);
        const bool newbornFireProbeWindowActive =
            s_lastUnspecifiedEntitySeenUs != 0u &&
            nowUs >= s_lastUnspecifiedEntitySeenUs &&
            (nowUs - s_lastUnspecifiedEntitySeenUs) <= kNewbornUnspecifiedFireProbeWindowUs;
        if (worldScanOk && wantsWorldUtilityData && infernoProbeClockFresh &&
            ofs.C_Inferno_m_nFireEffectTickBegin > 0 && ofs.C_Inferno_m_nFireLifetime > 0 &&
            ofs.C_Inferno_m_fireCount > 0 && ofs.C_Inferno_m_bInPostEffectTime > 0 &&
            ofs.C_Inferno_m_firePositions > 0 && ofs.C_Inferno_m_bFireIsBurning > 0 &&
            (newEntityCount != 0 ||
             (shouldReadWorldUtilityDetails && cachedUnknownIdentityRefreshCount != 0) ||
             newbornFireProbeWindowActive)) {
            const int first = esp::data::kFirstWorldEntitySlot;
            const int span = worldLimit - first + 1;
            const int start = s_fireProbeCursor;
            for (int n = 0; n < span && infernoProbeCount < kMaxInfernoIdentityProbes; ++n) {
                const int idx = first + (start - first + n) % span;
                if (s_worldCandidateMask[idx] == 0 || !worldEntityReadComplete[idx] ||
                    !worldEntities[idx] ||
                    worldClassKinds[idx] != static_cast<uint8_t>(esp::data::WorldEntityClass::Unknown))
                    continue;
                const bool freshIdentityRead =
                    worldDetailsReadQueued[idx] != 0u ||
                    (shouldReadWorldUtilityDetails && s_identityRefreshMask[idx] != 0u);
                const bool newbornReprobeDue =
                    !freshIdentityRead &&
                    s_cachedWorldConfirmedIrrelevant[idx] == 0u &&
                    s_cachedWorldUnspecifiedFirstSeenUs[idx] != 0u &&
                    nowUs >= s_cachedWorldUnspecifiedFirstSeenUs[idx] &&
                    (nowUs - s_cachedWorldUnspecifiedFirstSeenUs[idx]) <= kNewbornUnspecifiedFireProbeWindowUs &&
                    (s_cachedWorldUnspecifiedLastProbeUs[idx] == 0u ||
                     nowUs < s_cachedWorldUnspecifiedLastProbeUs[idx] ||
                     (nowUs - s_cachedWorldUnspecifiedLastProbeUs[idx]) >= kNewbornUnspecifiedFireProbeIntervalUs);
                if (!freshIdentityRead && !newbornReprobeDue)
                    continue;
                if (freshIdentityRead) {
                    const auto name = esp::data::ReadWorldDesignerName(
                        worldDesignerNames[idx], sizeof(worldDesignerNames[idx]), worldDesignerNameReadBytes[idx]);
                    if (!esp::data::IsUnspecifiedFireDesignerName(name))
                        continue;
                }
                infernoProbeSlots[infernoProbeCount++] = idx;
                s_cachedWorldUnspecifiedLastProbeUs[idx] = nowUs;
                s_fireProbeCursor = idx == worldLimit ? first : idx + 1;
                queueInfernoStateReads(idx, worldEntities[idx]);
            }
            if (infernoProbeCount != 0)
                executeOptionalScatterRead();
        }
        auto isInfernoProbeReady = [&](int idx) {
            if (worldInfernoTickReadBytes[idx] != sizeof(int) || worldInfernoTick[idx] < 4 ||
                !esp::data::IsUtilityTickSample(worldInfernoTick[idx]) ||
                worldInfernoLifeReadBytes[idx] != sizeof(float) ||
                !esp::data::IsInfernoLifetimeSample(worldInfernoLife[idx]) || worldInfernoLife[idx] < 0.5f ||
                worldInfernoFireCountReadBytes[idx] != sizeof(int) || worldInfernoFireCount[idx] <= 0 ||
                !esp::data::IsInfernoCountSample(worldInfernoFireCount[idx]) ||
                worldInfernoPostEffectReadBytes[idx] != sizeof(uint8_t) || worldInfernoInPostEffect[idx] != 0)
                return false;
            const float duration = worldInfernoLife[idx];
            const float elapsed = currentGameTime - static_cast<float>(worldInfernoTick[idx]) * s_lastStableIntervalPerTick;
            return s_lastStableIntervalPerTick > 0.0f && std::isfinite(elapsed) &&
                elapsed >= -0.10f && elapsed < duration;
        };
