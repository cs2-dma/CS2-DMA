    static uint64_t s_lastPlayerIdentityAuxUs = 0;

    static uint64_t s_lastPlayerMoneyAuxUs = 0;
    static uint64_t s_lastPlayerDefuserAuxUs = 0;
    static uint64_t s_lastPlayerSpectatorAuxUs = 0;
    static uint64_t s_playerAuxTickResetSerial = 0;
    {
        const uint64_t auxResetSerial = s_sceneResetSerial.load(std::memory_order_relaxed);
        if (s_playerAuxTickResetSerial != auxResetSerial) {
            s_playerAuxTickResetSerial = auxResetSerial;
            s_lastPlayerIdentityAuxUs = 0;
            s_lastPlayerMoneyAuxUs = 0;
            s_lastPlayerDefuserAuxUs = 0;
            s_lastPlayerSpectatorAuxUs = 0;
        }
    }

    const uint64_t playerAuxNowUs = TickNowUs();
    const bool wantsPlayerIdentityAux =
        webRadarDemandActive ||
        wantsEspName ||
        wantsRadarSpectatorList;
    const bool wantsPlayerMoneyAux =
        webRadarDemandActive ||
        (wantsEspFlags && wantsEspFlagMoney);
    const bool wantsPlayerDefuserAux =
        webRadarDemandActive ||
        wantsTargetWeaponState ||
        wantsEspBombInfo ||
        wantsRadarShowBomb ||
        (wantsEspFlags && wantsEspFlagKit);
    const bool hasObserverOffsets =
        ofs.C_BasePlayerPawn_m_pObserverServices > 0 &&
        ofs.CPlayer_ObserverServices_m_iObserverMode > 0 &&
        ofs.CPlayer_ObserverServices_m_hObserverTarget > 0;
    const bool wantsPlayerSpectatorAux =
        wantsRadarSpectatorList && entityList && hasObserverOffsets &&
        (ofs.CCSPlayerController_m_hObserverPawn > 0 ||
         ofs.CBasePlayerController_m_hPawn > 0 || ofs.CCSPlayerController_m_hPlayerPawn > 0);

    const bool playerIdentityAuxDue =
        wantsPlayerIdentityAux &&
        (s_lastPlayerIdentityAuxUs == 0 ||
         (playerAuxNowUs - s_lastPlayerIdentityAuxUs) >= esp::intervals::kPlayerIdentityAuxUs);
    const bool playerMoneyAuxDue =
        wantsPlayerMoneyAux &&
        (s_lastPlayerMoneyAuxUs == 0 ||
         (playerAuxNowUs - s_lastPlayerMoneyAuxUs) >= esp::intervals::kPlayerMoneyAuxUs);
    const bool playerDefuserAuxDue =
        wantsPlayerDefuserAux &&
        (s_lastPlayerDefuserAuxUs == 0 ||
         (playerAuxNowUs - s_lastPlayerDefuserAuxUs) >= esp::intervals::kPlayerDefuserAuxUs);
    const bool playerSpectatorAuxDue =
        wantsPlayerSpectatorAux &&
        (s_lastPlayerSpectatorAuxUs == 0 ||
         (playerAuxNowUs - s_lastPlayerSpectatorAuxUs) >= esp::intervals::kPlayerSpectatorAuxUs);
    const bool anyPlayerAuxDue = playerIdentityAuxDue || playerMoneyAuxDue ||
        playerDefuserAuxDue || playerSpectatorAuxDue;
    deferredFairness.Observe(DeferredLane::Auxiliary, anyPlayerAuxDue, playerAuxNowUs);
    _playerAuxActiveTick = anyPlayerAuxDue && !_playerHierarchyActiveTick && !reservedWorldLane &&
        (forcedDeferredLane == DeferredLane::Auxiliary ||
            (forcedDeferredLane == DeferredLane::None && !prioritizeBoneLane));
    if (_playerAuxActiveTick) deferredFairness.Served(DeferredLane::Auxiliary);

    
    
    
    
    
    
    if (_playerAuxActiveTick) {
        bool queuedPrimary = false;
        DWORD nameReadBytes[64] = {}, pingReadBytes[64] = {};
        DWORD moneyServiceReadBytes[64] = {}, itemServiceReadBytes[64] = {}, defuserReadBytes[64] = {};
        auto& moneyServiceRefreshMask = s_playerReadScratch.moneyServiceRefreshMask;
        auto& itemServiceRefreshMask = s_playerReadScratch.itemServiceRefreshMask;
        memset(moneyServiceRefreshMask, 0, sizeof(moneyServiceRefreshMask));
        memset(itemServiceRefreshMask, 0, sizeof(itemServiceRefreshMask));

        for (int i = 0; i < 64; ++i) {
            if (playerIdentityAuxDue && controllers[i]) {
                if (ofs.CBasePlayerController_m_iszPlayerName > 0) {
                    mem.AddScatterReadRequest(
                        handle,
                        controllers[i] + ofs.CBasePlayerController_m_iszPlayerName,
                        &names[i],
                        sizeof(names[i]), &nameReadBytes[i]);
                    queuedPrimary = true;
                }
                if (webRadarDemandActive && ofs.CBasePlayerController_m_iPing > 0) {
                    mem.AddScatterReadRequest(
                        handle,
                        controllers[i] + ofs.CBasePlayerController_m_iPing,
                        &pings[i],
                        sizeof(uint32_t), &pingReadBytes[i]);
                    queuedPrimary = true;
                }
            }

            if (playerMoneyAuxDue && controllers[i]) {
                if (controllers[i] != s_cachedMoneyControllers[i] || !s_cachedMoneyServices[i]) {
                    if (ofs.CCSPlayerController_m_pInGameMoneyServices > 0) {
                        mem.AddScatterReadRequest(
                            handle,
                            controllers[i] + ofs.CCSPlayerController_m_pInGameMoneyServices,
                            &moneyServices[i],
                            sizeof(uintptr_t), &moneyServiceReadBytes[i]);
                        moneyServiceRefreshMask[i] = true;
                        queuedPrimary = true;
                    }
                } else if (ofs.CCSPlayerController_InGameMoneyServices_m_iAccount > 0) {
                    mem.AddScatterReadRequest(
                        handle,
                        s_cachedMoneyServices[i] + ofs.CCSPlayerController_InGameMoneyServices_m_iAccount,
                        &moneys[i],
                        sizeof(int), &moneyBytesRead[i]);
                    queuedPrimary = true;
                }
            }

            if (playerDefuserAuxDue && pawns[i]) {
                if (pawns[i] != s_cachedItemServicePawns[i] || !s_cachedItemServices[i]) {
                    if (ofs.C_CSPlayerPawnBase_m_pItemServices > 0) {
                        mem.AddScatterReadRequest(
                            handle,
                            pawns[i] + ofs.C_CSPlayerPawnBase_m_pItemServices,
                            &itemServices[i],
                            sizeof(uintptr_t), &itemServiceReadBytes[i]);
                        itemServiceRefreshMask[i] = true;
                        queuedPrimary = true;
                    }
                } else if (ofs.CCSPlayer_ItemServices_m_bHasDefuser > 0) {
                    hasDefuserFlags[i] = esp::data::kInvalidPlayerFlagSample;
                    mem.AddScatterReadRequest(
                        handle,
                        s_cachedItemServices[i] + ofs.CCSPlayer_ItemServices_m_bHasDefuser,
                        &hasDefuserFlags[i],
                        sizeof(uint8_t), &defuserReadBytes[i]);
                    queuedPrimary = true;
                }
            }

        }

        
        bool primaryScatterOk = true;
        if (queuedPrimary)
            primaryScatterOk = mem.ExecuteReadScatter(handle);

        if (!primaryScatterOk)
            logUpdateDataIssue("scatter_aux_primary", "player_aux_primary_scatter_failed");

        bool queuedChainedRefresh = false;
        for (int i = 0; i < 64; ++i) {
            if (playerMoneyAuxDue && moneyServiceRefreshMask[i]) {
                if (moneyServiceReadBytes[i] != sizeof(uintptr_t) || !isLikelyGamePointer(moneyServices[i]))
                    moneyServices[i] = 0;
                if (moneyServices[i] && ofs.CCSPlayerController_InGameMoneyServices_m_iAccount > 0) {
                    mem.AddScatterReadRequest(handle,
                        moneyServices[i] + ofs.CCSPlayerController_InGameMoneyServices_m_iAccount,
                        &moneys[i], sizeof(int), &moneyBytesRead[i]);
                    queuedChainedRefresh = true;
                }
            }
            if (playerDefuserAuxDue && itemServiceRefreshMask[i]) {
                if (itemServiceReadBytes[i] != sizeof(uintptr_t) || !isLikelyGamePointer(itemServices[i]))
                    itemServices[i] = 0;
                if (itemServices[i] && ofs.CCSPlayer_ItemServices_m_bHasDefuser > 0) {
                    hasDefuserFlags[i] = esp::data::kInvalidPlayerFlagSample;
                    mem.AddScatterReadRequest(handle,
                        itemServices[i] + ofs.CCSPlayer_ItemServices_m_bHasDefuser,
                        &hasDefuserFlags[i], sizeof(uint8_t), &defuserReadBytes[i]);
                    queuedChainedRefresh = true;
                }
            }
        }
        if (queuedChainedRefresh && !mem.ExecuteReadScatter(handle))
            logUpdateDataIssue("scatter_aux_chain", "player_aux_chained_refresh_failed");

        for (int i = 0; i < 64; ++i) {
            if (playerIdentityAuxDue) {
                const bool sameController = controllers[i] && controllers[i] == s_cachedIdentityControllers[i];
                if (nameReadBytes[i] != sizeof(names[i]) || names[i][0] == '\0') {
                    if (sameController) memcpy(names[i], s_cachedPlayerNames[i], sizeof(names[i]));
                    else memset(names[i], 0, sizeof(names[i]));
                }
                names[i][sizeof(names[i]) - 1u] = '\0';
                if (pingReadBytes[i] != sizeof(pings[i]) || pings[i] > 100000u)
                    pings[i] = sameController ? s_cachedPlayerPings[i] : 0u;
            }
            if (playerMoneyAuxDue) {
                const bool sameController = controllers[i] && controllers[i] == s_cachedMoneyControllers[i];
                if (moneyServiceRefreshMask[i] && moneyServiceReadBytes[i] != sizeof(uintptr_t))
                    moneyServices[i] = sameController ? s_cachedMoneyServices[i] : 0;
                if (moneyBytesRead[i] == sizeof(int) && moneys[i] >= 0 && moneys[i] <= 1000000)
                    s_moneySampleUs[i] = playerAuxNowUs;
                else {
                    moneys[i] = sameController ? s_cachedPlayerMoneys[i] : 0;
                    if (!sameController) s_moneySampleUs[i] = 0;
                }
            }
            if (playerDefuserAuxDue) {
                const bool samePawn = pawns[i] && pawns[i] == s_cachedItemServicePawns[i];
                if (itemServiceRefreshMask[i] && itemServiceReadBytes[i] != sizeof(uintptr_t))
                    itemServices[i] = samePawn ? s_cachedItemServices[i] : 0;
                if (defuserReadBytes[i] != sizeof(uint8_t) || !esp::data::IsValidPlayerFlagSample(hasDefuserFlags[i]))
                    hasDefuserFlags[i] = samePawn && itemServices[i] ? s_cachedHasDefuserFlags[i] : 0;
            }
        }
        if (playerIdentityAuxDue) {
            memcpy(s_cachedPlayerNames, names, sizeof(s_cachedPlayerNames));
            memcpy(s_cachedPlayerPings, pings, sizeof(s_cachedPlayerPings));
            memcpy(s_cachedIdentityControllers, controllers, sizeof(s_cachedIdentityControllers));
        }
        if (playerMoneyAuxDue) {
            memcpy(s_cachedMoneyControllers, controllers, sizeof(s_cachedMoneyControllers));
            memcpy(s_cachedMoneyServices, moneyServices, sizeof(s_cachedMoneyServices));
            memcpy(s_cachedPlayerMoneys, moneys, sizeof(s_cachedPlayerMoneys));
        }
        if (playerDefuserAuxDue) {
            memcpy(s_cachedItemServicePawns, pawns, sizeof(s_cachedItemServicePawns));
            memcpy(s_cachedItemServices, itemServices, sizeof(s_cachedItemServices));
            memcpy(s_cachedHasDefuserFlags, hasDefuserFlags, sizeof(s_cachedHasDefuserFlags));
        }

        
        if (playerIdentityAuxDue)   s_lastPlayerIdentityAuxUs   = playerAuxNowUs;
        if (playerMoneyAuxDue)      s_lastPlayerMoneyAuxUs      = playerAuxNowUs;
        if (playerDefuserAuxDue)    s_lastPlayerDefuserAuxUs    = playerAuxNowUs;
    }

    constexpr int kIndependentLocalObserver = 64;
    static esp::data::ObserverState observerStates[65] = {};
    static uint64_t observerResetSerial = 0;
    static bool observerDemandLastTick = false;
    const auto currentObserverSerial = s_sceneResetSerial.load(std::memory_order_relaxed);
    if (observerResetSerial != currentObserverSerial || observerDemandLastTick != wantsPlayerSpectatorAux) {
        observerResetSerial = currentObserverSerial;
        for (auto& state : observerStates)
            state = {};
        s_lastPlayerSpectatorAuxUs = 0;
        s_spectatorPollTimeUs.store(0, std::memory_order_relaxed);
        s_spectatorPollStat.store(0, std::memory_order_relaxed);
    }
    observerDemandLastTick = wantsPlayerSpectatorAux;

    int localIdx = -1;
    const bool localDead = s_localIsDead || s_localTeam == 1;
    const auto isAliveForObserver = [&](int i) {
        return coreReadPlausible[i] && healths[i] > 0 && lifeStates[i] == 0 && teams[i] != 1;
    };
    if (wantsPlayerSpectatorAux) {
        for (int i = 0; i < 64; ++i) {
            if (localController != 0 && controllers[i] == localController) {
                localIdx = i;
                break;
            }
        }
        if (localIdx < 0 && localController == 0) {
            for (int i = 0; i < 64; ++i) {
                if (localPawn && localPawn == pawns[i] && controllers[i]) {
                    localIdx = i;
                    break;
                }
            }
            if (localIdx < 0 && localControllerMaskBit > 0 && localControllerMaskBit <= 64 &&
                controllers[localControllerMaskBit - 1] && (!localPawn || localDead))
                localIdx = localControllerMaskBit - 1;
        }
        for (int i = 0; i < 64; ++i) {
            if ((isAliveForObserver(i) && !(localDead && i == localIdx)) ||
                !esp::data::IsObserverStateFresh(observerStates[i], controllers[i], playerAuxNowUs))
                observerStates[i] = {};
        }
        if (localIdx >= 0 || !localDead ||
            !esp::data::IsObserverStateFresh(observerStates[kIndependentLocalObserver], localController, playerAuxNowUs))
            observerStates[kIndependentLocalObserver] = {};
    }
    if (_playerAuxActiveTick && playerSpectatorAuxDue) {
        const auto observerReadStartUs = TickNowUs();
        esp::data::ObserverSample samples[65]{};
        for (int i = 0; i < 64; ++i) {
            if (!isAliveForObserver(i) || (localDead && i == localIdx))
                samples[i].controller = controllers[i];
        }
        if (localDead && localIdx < 0)
            samples[kIndependentLocalObserver].controller = localController;
        const esp::data::ObserverOffsets observerOffsets = {
            ofs.CCSPlayerController_m_hObserverPawn, ofs.CBasePlayerController_m_hPawn,
            ofs.CCSPlayerController_m_hPlayerPawn, ofs.C_BasePlayerPawn_m_pObserverServices,
            ofs.CPlayer_ObserverServices_m_iObserverMode, ofs.CPlayer_ObserverServices_m_hObserverTarget
        };
        esp::data::ReadObserverBatch(samples, observerOffsets,
            [&](uintptr_t address, void* destination, size_t bytes, esp::data::ObserverReadBytes* completed) {
                mem.AddScatterReadRequest(handle, address, destination, bytes, completed);
            }, [&]() { return mem.ExecuteReadScatter(handle); },
            [&](auto& candidates) {
                constexpr auto blockCount = EntityBlockCache::kBlockCount;
                uintptr_t blocks[blockCount] = {};
                DWORD blockBytes[blockCount] = {};
                bool blockQueued[blockCount] = {};
                bool queuedBlocks = false;
                for (const auto& row : candidates) {
                    for (const auto& candidate : row) {
                        if (!candidate.handle)
                            continue;
                        const auto block = (candidate.handle & kEntityHandleMask) >> 9;
                        if (block >= blockCount || blockQueued[block] || blocks[block])
                            continue;
                        const auto cached = s_entityBlockCache.Get(block);
                        if (isLikelyGamePointer(cached)) {
                            blocks[block] = cached;
                        } else {
                            mem.AddScatterReadRequest(handle, entityList + 0x10u + 8ull * block,
                                &blocks[block], sizeof(uintptr_t), &blockBytes[block]);
                            blockQueued[block] = queuedBlocks = true;
                        }
                    }
                }
                if (queuedBlocks)
                    mem.ExecuteReadScatter(handle);
                for (uint32_t block = 0; block < blockCount; ++block) {
                    if (!blockQueued[block])
                        continue;
                    if (blockBytes[block] == sizeof(uintptr_t) && isLikelyGamePointer(blocks[block]))
                        s_entityBlockCache.Store(block, blocks[block]);
                    else
                        blocks[block] = 0;
                }
                bool queuedPawns = false;
                for (auto& row : candidates) {
                    for (auto& candidate : row) {
                        if (!candidate.handle)
                            continue;
                        const auto index = candidate.handle & kEntityHandleMask;
                        const auto block = index >> 9;
                        if (block >= blockCount || !blocks[block])
                            continue;
                        mem.AddScatterReadRequest(handle,
                            blocks[block] + static_cast<uintptr_t>(s_activeEntitySlotSize) * (index & kEntitySlotMask),
                            &candidate.pawn, sizeof(candidate.pawn), &candidate.pawnBytes);
                        queuedPawns = true;
                    }
                }
                if (queuedPawns)
                    mem.ExecuteReadScatter(handle);
                for (const auto& row : candidates) {
                    for (const auto& candidate : row) {
                        const auto block = (candidate.handle & kEntityHandleMask) >> 9;
                        if (candidate.handle && block < blockCount && blocks[block] &&
                            candidate.pawnBytes != sizeof(uintptr_t))
                            s_entityBlockCache.Invalidate(block);
                    }
                }
            }, isLikelyGamePointer);
        uint32_t candidateCount = 0, resolvedCount = 0, heldCount = 0;
        for (int i = 0; i <= kIndependentLocalObserver; ++i) {
            esp::data::CommitObserverSample(observerStates[i], samples[i], playerAuxNowUs);
            if (!samples[i].controller)
                continue;
            ++candidateCount;
            resolvedCount += samples[i].resolved;
            heldCount += !samples[i].resolved && observerStates[i].sampleUs != 0;
        }
        const uint64_t observerReadEndUs = TickNowUs();
        s_spectatorPollStat.store((observerReadEndUs - observerReadStartUs) << 24 |
            (static_cast<uint64_t>(heldCount) << 16) | (static_cast<uint64_t>(resolvedCount) << 8) | candidateCount,
            std::memory_order_relaxed);
        s_spectatorPollTimeUs.store(observerReadEndUs, std::memory_order_relaxed);
        s_lastPlayerSpectatorAuxUs = playerAuxNowUs;
    }

    auto& resolvedSpectators = s_playerReadScratch.resolvedSpectators;
    int resolvedSpectatorCount = 0;
    if (wantsPlayerSpectatorAux) {
        const auto& localObserver = observerStates[localIdx >= 0 ? localIdx : kIndependentLocalObserver];
        const auto watchedHandle = esp::data::SelectWatchedObserverHandle(localDead, &localObserver,
            localIdx >= 0 ? pawnHandles[localIdx] : 0u, localControllerPawnHandle);
        if (esp::data::IsObserverHandle(watchedHandle)) {
            const auto currentName = [&](int i) {
                return controllers[i] && controllers[i] == s_cachedIdentityControllers[i] ? s_cachedPlayerNames[i] : "";
            };
            const char* targetName = !localDead ? s_localName : "";
            if (localDead) {
                for (int j = 0; j < 64; ++j) {
                    if (pawnHandles[j] == watchedHandle && controllers[j]) {
                        targetName = currentName(j);
                        break;
                    }
                }
            }
            for (int i = 0; i < 64; ++i) {
                const auto& state = observerStates[i];
                if (i == localIdx || (localController != 0 && controllers[i] == localController) ||
                    !esp::data::IsObserverStateFresh(state, controllers[i], playerAuxNowUs) ||
                    !esp::data::IsFollowingObserver(state.mode) || state.target != watchedHandle)
                    continue;
                auto& out = resolvedSpectators[resolvedSpectatorCount++];
                out = {};
                out.valid = true;
                const char* name = currentName(i);
                if (name[0])
                    strncpy_s(out.name, sizeof(out.name), name, _TRUNCATE);
                else
                    std::snprintf(out.name, sizeof(out.name), "Player %d", i + 1);
                out.targetIsLocal = !localDead;
                if (targetName[0])
                    strncpy_s(out.targetName, sizeof(out.targetName), targetName, _TRUNCATE);
            }
        }
    }
    s_spectatorCount = resolvedSpectatorCount;
    if (resolvedSpectatorCount > 0)
        memcpy(s_spectators, resolvedSpectators, sizeof(s_spectators[0]) * resolvedSpectatorCount);
    s_spectatorPanelStat.store(wantsPlayerSpectatorAux ? resolvedSpectatorCount + 1u : 0u, std::memory_order_relaxed);
