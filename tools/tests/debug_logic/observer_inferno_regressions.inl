struct PlayerAuxReplay {
    PlayerRepairReplay::Reader mem;
    struct Offsets {
        ptrdiff_t CBasePlayerController_m_iszPlayerName = 0x10, CBasePlayerController_m_iPing = 0x90;
        ptrdiff_t CCSPlayerController_m_pInGameMoneyServices = 0xA0;
        ptrdiff_t CCSPlayerController_InGameMoneyServices_m_iAccount = 0x10;
        ptrdiff_t C_CSPlayerPawnBase_m_pItemServices = 0x20, CCSPlayer_ItemServices_m_bHasDefuser = 0x10;
        ptrdiff_t C_BasePlayerPawn_m_pObserverServices = 0, CPlayer_ObserverServices_m_iObserverMode = 0;
        ptrdiff_t CPlayer_ObserverServices_m_hObserverTarget = 0, CCSPlayerController_m_hObserverPawn = 0;
        ptrdiff_t CBasePlayerController_m_hPawn = 0, CCSPlayerController_m_hPlayerPawn = 0;
    } ofs;
    struct Spectator { bool valid = false; char name[128]{}, targetName[128]{}; bool targetIsLocal = false; };
    struct Scratch { bool moneyServiceRefreshMask[64]{}, itemServiceRefreshMask[64]{}; Spectator resolvedSpectators[64]{}; } s_playerReadScratch;
    struct EntityBlockCache {
        enum { kBlockCount = 64 };
        uintptr_t Get(uint32_t) { return 0; }
        void Store(uint32_t, uintptr_t) {}
        void Invalidate(uint32_t) {}
    } s_entityBlockCache;
    enum { kEntityHandleMask = 0x7FFF, kEntitySlotMask = 0x1FF };
    int s_activeEntitySlotSize = 0x70, handle = 0, localControllerMaskBit = 0, s_localTeam = 3, s_spectatorCount = 0;
    uintptr_t entityList = 0, localPawn = 0, s_localPawn = 0, localController = 0;
    uint32_t localControllerPawnHandle = 0, pawnHandles[64]{};
    bool s_localIsDead = false, _playerAuxActiveTick = false, _playerHierarchyActiveTick = false, prioritizeBoneLane = false;
    bool webRadarDemandActive = true, wantsEspName = false, wantsRadarSpectatorList = false;
    bool reservedWorldLane = false;
    bool wantsEspFlags = false, wantsEspFlagMoney = false, wantsTargetWeaponState = false;
    bool wantsEspBombInfo = false, wantsRadarShowBomb = false, wantsEspFlagKit = false;
    bool coreReadPlausible[64]{};
    int healths[64]{}, teams[64]{};
    uint8_t lifeStates[64]{};
    uintptr_t controllers[64]{}, pawns[64]{}, moneyServices[64]{}, itemServices[64]{};
    uintptr_t s_cachedIdentityControllers[64]{}, s_cachedMoneyControllers[64]{}, s_cachedMoneyServices[64]{};
    uintptr_t s_cachedDynamicPawns[64]{}, s_cachedItemServicePawns[64]{}, s_cachedItemServices[64]{};
    char names[64][128]{}, s_cachedPlayerNames[64][128]{}, s_localName[128]{};
    uint32_t pings[64]{}, s_cachedPlayerPings[64]{};
    int moneys[64]{}, s_cachedPlayerMoneys[64]{};
    uint64_t s_moneySampleUs[64]{};
    DWORD moneyBytesRead[64]{};
    uint8_t hasDefuserFlags[64]{}, s_cachedHasDefuserFlags[64]{};
    Spectator s_spectators[64]{};
    std::atomic<uint64_t> s_sceneResetSerial{0};
    std::atomic<uint64_t> s_spectatorPollStat{0}, s_spectatorPollTimeUs{0};
    std::atomic<uint32_t> s_spectatorPanelStat{0};
    uint64_t nowUs = 1000000;
    uint64_t TickNowUs() { return nowUs; }
    esp::data::DeferredLaneFairness deferredFairness;
    esp::data::DeferredLane forcedDeferredLane = esp::data::DeferredLane::None;
    static bool isLikelyGamePointer(uintptr_t value) { return value >= 0x10000 && value <= 0x7FFFFFFFFFFF; }
    static void logUpdateDataIssue(const char*, const char*) {}
    void Tick(uint64_t step = 400000) {
        using esp::data::DeferredLane;
        memcpy(names, s_cachedPlayerNames, sizeof(names));
        memcpy(pings, s_cachedPlayerPings, sizeof(pings));
        memcpy(moneyServices, s_cachedMoneyServices, sizeof(moneyServices));
        memcpy(moneys, s_cachedPlayerMoneys, sizeof(moneys));
        memcpy(itemServices, s_cachedItemServices, sizeof(itemServices));
        memcpy(hasDefuserFlags, s_cachedHasDefuserFlags, sizeof(hasDefuserFlags));
        memset(moneyBytesRead, 0, sizeof(moneyBytesRead));
        #include "../../../src/Features/ESP/DataReader/player_aux_reads.inl"
        nowUs += step;
    }
};

void TestPlayerAuxiliaryReads()
{
    for (int scenario = 0; scenario < 9; ++scenario) {
        auto fixture = std::make_unique<PlayerAuxReplay>();
        auto& f = *fixture;
        f.s_sceneResetSerial = 9000 + scenario;
        f.controllers[0] = 0x100000;
        f.pawns[0] = 0x200000;
        char name[128] = "Alice";
        f.mem.Set(0x100010, name);
        f.mem.Set(0x100090, uint32_t{50});
        f.mem.Set(0x1000A0, uintptr_t{0x300000});
        f.mem.Set(0x300010, int{6000});
        f.mem.Set(0x200020, uintptr_t{0x400000});
        f.mem.Set(0x400010, uint8_t{1});
        f.Tick();
        CHECK(std::strcmp(f.names[0], "Alice") == 0 && f.moneys[0] == 6000 && f.hasDefuserFlags[0] == 1);
        CHECK(f.mem.batches == 2);
        if (scenario == 0) {
            f.mem.shortAddress = 0x100010;
            strcpy_s(name, "Corrupted"); f.mem.Set(0x100010, name);
            f.mem.Set(0x100090, uint32_t{75});
            f.mem.Set(0x300010, int{6500});
            f.mem.failedBatchesRemaining = 1;
            f.Tick();
            CHECK(std::strcmp(f.names[0], "Alice") == 0 && f.pings[0] == 75 && f.moneys[0] == 6500);
        } else if (scenario == 1) {
            f.controllers[0] = 0x110000;
            f.mem.Set(0x110010, name); f.mem.shortAddress = 0x110010;
            f.Tick();
            CHECK(f.names[0][0] == 0 && f.pings[0] == 0 && f.moneys[0] == 0 && f.moneyServices[0] == 0);
        } else if (scenario == 2) {
            f.pawns[0] = f.s_cachedDynamicPawns[0] = 0x210000;
            f.mem.Set(0x210020, uintptr_t{0x410000});
            f.mem.Set(0x410010, uint8_t{0});
            f.Tick();
            CHECK(f.itemServices[0] == 0x410000 && f.hasDefuserFlags[0] == 0);
        } else if (scenario == 3) {
            f.pawns[0] = f.s_cachedDynamicPawns[0] = 0x210000;
            f.mem.Set(0x210020, uintptr_t{0x410000}); f.mem.shortAddress = 0x210020;
            f.mem.Set(0x410010, uint8_t{1});
            f.Tick();
            CHECK(f.itemServices[0] == 0 && f.hasDefuserFlags[0] == 0);
        } else if (scenario == 4) {
            f.mem.Set(0x400010, uint8_t{255}); f.Tick();
            CHECK(f.hasDefuserFlags[0] == 1);
            f.mem.Set(0x400010, uint8_t{0}); f.Tick();
            CHECK(f.hasDefuserFlags[0] == 0);
        } else if (scenario == 5) {
            f.mem.memory.erase(0x100010);
            f.mem.Set(0x300010, int{0}); f.Tick();
            CHECK(std::strcmp(f.names[0], "Alice") == 0 && f.moneys[0] == 0);
        } else if (scenario == 6) {
            f.controllers[0] = 0x110000;
            f.mem.Set(0x110010, name); f.mem.Set(0x110090, uint32_t{75});
            f.mem.Set(0x1100A0, uintptr_t{0x310000}); f.mem.Set(0x310010, int{4000});
            f.mem.failedBatchesRemaining = 2; f.Tick();
            CHECK(f.moneyServices[0] == 0x310000 && f.moneys[0] == 4000 && f.pings[0] == 75);
        } else if (scenario == 7) {
            memset(name, 0, sizeof(name)); f.mem.Set(0x100010, name); f.Tick();
            CHECK(std::strcmp(f.names[0], "Alice") == 0);
        } else {
            f.s_cachedItemServices[0] = 0;
            f.mem.Set(0x200020, uintptr_t{0}); f.Tick();
            CHECK(f.itemServices[0] == 0 && f.hasDefuserFlags[0] == 0);
        }
    }
}

void TestSpectatorListReplay()
{
    auto fixture = std::make_unique<PlayerAuxReplay>();
    auto& f = *fixture;
    f.s_sceneResetSerial = 9100;
    f.webRadarDemandActive = false;
    f.wantsRadarSpectatorList = true;
    f.entityList = 0x500000;
    f.localController = 0x900000;
    f.localControllerPawnHandle = 0x8099;
    f.ofs.CCSPlayerController_m_hObserverPawn = 0xC0;
    f.ofs.CBasePlayerController_m_hPawn = 0xC4;
    f.ofs.CCSPlayerController_m_hPlayerPawn = 0xC8;
    f.ofs.C_BasePlayerPawn_m_pObserverServices = 0x30;
    f.ofs.CPlayer_ObserverServices_m_iObserverMode = 0x50;
    f.ofs.CPlayer_ObserverServices_m_hObserverTarget = 0x54;
    constexpr uintptr_t block = 0x600000;
    f.mem.Set(f.entityList + 0x10, block);
    auto registerObserver = [&](uintptr_t controller, uint32_t observerHandle, uintptr_t pawn,
        uintptr_t services, uint32_t target, const char* name) {
        f.mem.Set(controller + 0xC0, observerHandle);
        f.mem.Set(controller + 0xC4, observerHandle);
        f.mem.Set(controller + 0xC8, uint32_t{0});
        f.mem.Set(block + (observerHandle & 0x1FFu) * f.s_activeEntitySlotSize, pawn);
        f.mem.Set(pawn + 0x30, services);
        f.mem.Set(services + 0x50, uint8_t{2});
        f.mem.Set(services + 0x54, target);
        char buffer[128]{};
        strcpy_s(buffer, name);
        f.mem.Set(controller + 0x10, buffer);
    };
    for (int i = 0; i < 12; ++i) {
        f.controllers[i] = 0x100000 + i * 0x1000;
        registerObserver(f.controllers[i], 0x8001 + i, 0x200000 + i * 0x1000,
            0x300000 + i * 0x1000, i == 11 ? 0x10099 : 0x8099, "Viewer");
    }
    registerObserver(f.localController, 0x8040, 0x400000, 0x410000, 0x8099, "Local");
    f.Tick(4000);
    CHECK(f.s_spectatorCount == 11);
    CHECK(f.mem.batches == 6);
    CHECK(f.s_spectatorPollStat.load() % 256u == 12);
    CHECK(f.s_spectators[10].valid && f.s_spectators[10].targetIsLocal);

    f.s_localIsDead = true;
    f.nowUs += 75000;
    f.Tick(4000);
    CHECK(f.s_spectatorCount == 11 && !f.s_spectators[0].targetIsLocal);
    f.mem.Set(0x410000 + 0x54, uint32_t{0x10099});
    f.nowUs += 75000;
    f.Tick(4000);
    CHECK(f.s_spectatorCount == 1 && !f.s_spectators[0].targetIsLocal);

    f.mem.shortAddress = 0x30B000 + 0x54;
    f.nowUs += 75000;
    f.Tick(4000);
    CHECK(f.s_spectatorCount == 1);
    CHECK((f.s_spectatorPollStat.load() >> 16 & 0xFFu) == 1);
    f.nowUs += 250000;
    f.Tick(4000);
    CHECK(f.s_spectatorCount == 0);

    f.mem.shortAddress = 0;
    f.mem.Set(0x410000 + 0x50, uint8_t{4});
    f.nowUs += 75000;
    f.Tick(4000);
    CHECK(f.s_spectatorCount == 0);
    f.wantsRadarSpectatorList = false;
    f.Tick(4000);
    CHECK(f.s_spectatorCount == 0 && f.s_spectatorPanelStat.load() == 0);
}

void TestObserverAndInfernoReads()
{
    using namespace esp::data;
    const ObserverOffsets offsets{0x10, 0x20, 0x30, 0x40, 0x50, 0x60};
    for (int scenario = 0; scenario < 14; ++scenario) {
        PlayerRepairReplay::Reader reader;
        ObserverSample samples[2] = {};
        samples[0].controller = 0x100000;
        reader.Set(0x100010, uint32_t{0x8080});
        reader.Set(0x100020, uint32_t{0x8090});
        reader.Set(0x100030, uint32_t{0x8090});
        reader.Set(0x200040, uintptr_t{0x300000});
        reader.Set(0x300050, uint8_t{2});
        reader.Set(0x300060, uint32_t{0x8099});
        if (scenario == 1) reader.shortAddress = 0x300060;
        if (scenario == 2) {
            reader.mutateAddress = 0x100010;
            reader.mutateValue = 0x10080;
            reader.mutateAtBatch = 2;
        }
        if (scenario == 3) {
            reader.mutateAddress = 0x200040;
            reader.mutateValue = 0x310000;
            reader.mutateAtBatch = 2;
        }
        if (scenario == 4) reader.Set(0x300050, uint8_t{4});
        if (scenario == 5) reader.Set(0x100010, uint32_t{0});
        if (scenario == 6) reader.Set(0x300050, uint8_t{255});
        if (scenario == 7) reader.Set(0x300050, uint8_t{3});
        if (scenario == 8) reader.failedBatchesRemaining = 3;
        if (scenario == 10) reader.shortAddress = 0x100030;
        if (scenario == 12) reader.Set(0x200040, uintptr_t{0});
        if (scenario == 13) reader.Set(0x300050, uint8_t{4});
        if (scenario >= 12) {
            reader.Set(0x210040, uintptr_t{0x310000});
            reader.Set(0x310050, uint8_t{2});
            reader.Set(0x310060, uint32_t{0x8100});
        }
        uint32_t resolvedHandle = 0;
        auto sampleOffsets = offsets;
        if (scenario == 9) sampleOffsets.services = 0;
        ReadObserverBatch(samples, sampleOffsets,
            [&](uintptr_t address, void* output, size_t size, ObserverReadBytes* bytes) {
                reader.AddScatterReadRequest(0, address, output, size, bytes);
            }, [&]() { return reader.Execute(); },
            [&](auto& candidates) {
                for (auto& row : candidates) {
                    for (auto& candidate : row) {
                        if (!candidate.handle)
                            continue;
                        if (!resolvedHandle)
                            resolvedHandle = candidate.handle;
                        if (scenario == 11 && candidate.handle == 0x8080u)
                            continue;
                        candidate.pawn = scenario >= 12 && candidate.handle == 0x8090u ? 0x210000u : 0x200000u;
                        candidate.pawnBytes = sizeof(uintptr_t);
                    }
                }
            },
            [](uintptr_t pointer) { return pointer >= 0x10000; });
        CHECK(resolvedHandle == (scenario == 9 ? 0u : scenario == 5 ? 0x8090u : 0x8080u));
        CHECK(reader.batches == (scenario == 9 ? 0 : 3));
        const bool expectedResolved = scenario == 0 || scenario == 4 || scenario == 5 || scenario == 7 ||
            scenario == 8 || scenario >= 10;
        CHECK(samples[0].resolved == expectedResolved);
        CHECK(!samples[1].resolved);
        ObserverState state{0x100000, 0x8080, 0x8099, 2, 1000000};
        CommitObserverSample(state, samples[0], 1100000);
        CHECK(state.sampleUs == (expectedResolved ? 1100000u : 1000000u));
        if (scenario == 4) CHECK(!IsFollowingObserver(state.mode));
        if (scenario == 7) CHECK(IsFollowingObserver(state.mode));
        if (scenario == 11 || scenario == 12) CHECK(state.pawnHandle == 0x8090u);
        if (scenario == 12) CHECK(state.target == 0x8100u);
        if (scenario == 13) CHECK(state.pawnHandle == 0x8080u && !IsFollowingObserver(state.mode));
        ObserverSample gap;
        gap.controller = 0x100000;
        CommitObserverSample(state, gap, 1700000);
        CHECK(state.sampleUs == 0);
    }
    ObserverState state{0x100000, 0x8080, 0x8099, 2, 1000000};
    CHECK(IsObserverStateFresh(state, 0x100000, 1250000));
    CHECK(!IsObserverStateFresh(state, 0x100000, 1250001));
    CHECK(!IsObserverStateFresh(state, 0x100001, 1100000));
    CHECK(!IsObserverStateFresh(state, 0x100000, 900000));
    ObserverSample replacement;
    replacement.controller = 0x100001;
    CommitObserverSample(state, replacement, 1100000);
    CHECK(state.sampleUs == 0);
    CHECK(IsFollowingObserver(2) && IsFollowingObserver(3));
    CHECK(!IsFollowingObserver(1) && !IsFollowingObserver(4) && !IsFollowingObserver(5));
    CHECK(IsObserverHandle(0x8080) && !IsObserverHandle(0xFFFFFFFFu));
    const ObserverState watching{0x100000, 0x8080, 0x8099, 2, 1000000};
    CHECK(SelectWatchedObserverHandle(true, &watching, 0x8090, 0x8091) == 0x8099);
    CHECK(SelectWatchedObserverHandle(true, nullptr, 0x8090, 0x8091) == 0);
    CHECK(SelectWatchedObserverHandle(false, nullptr, 0u, 0x8091) == 0x8091);
    Vector3 points[64] = {};
    points[0] = {NAN, 0, 0};
    points[1] = {200, 300, 50};
    points[63] = {400, 500, 50};
    Vector3 origin = {};
    const auto valid = [](const Vector3& p) {
        return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z) &&
            (std::fabs(p.x) + std::fabs(p.y) + std::fabs(p.z)) > 1.0f;
    };
    CHECK(ResolveInfernoOrigin(points, sizeof(points), 2, true, origin, valid));
    CHECK(origin.x == 200 && origin.y == 300);
    CHECK(ResolveInfernoOrigin(points, sizeof(points) - 1, 2, true, origin, valid));
    CHECK(ResolveInfernoOrigin(points, sizeof(Vector3) * 2, 2, true, origin, valid));
    CHECK(!ResolveInfernoOrigin(points, sizeof(Vector3) * 2 - 1, 2, true, origin, valid));
    CHECK(!ResolveInfernoOrigin(points, sizeof(points), 2, false, origin, valid));
    CHECK(!ResolveInfernoOrigin(points, sizeof(points), 1, true, origin, valid));
    CHECK(!ResolveInfernoOrigin(points, sizeof(points), 0, true, origin, valid));
    CHECK(!ResolveInfernoOrigin(points, sizeof(points), 65, true, origin, valid));
    CHECK(!ResolveInfernoOrigin(points, sizeof(points), -1, true, origin, valid));
    points[1] = {};
    CHECK(ResolveInfernoOrigin(points, sizeof(points), 64, true, origin, valid));
    CHECK(origin.x == 400);
    CHECK(CalculateUtilityRemainingFromTick(6400, 7, 1.0f / 64, 102) == 5.0f);
    CHECK(IsUtilityTickExpired(6400, 7, 1.0f / 64, 108));
    uint8_t burning[64]{};
    uint64_t mask=UINT64_MAX;
    CHECK(ReadInfernoBurningMask(burning,sizeof(burning),mask) && mask==0);
    burning[0]=burning[63]=1;
    CHECK(ReadInfernoBurningMask(burning,sizeof(burning),mask) && mask==((uint64_t{1}<<63)|1));
    CHECK(!ReadInfernoBurningMask(burning,63,mask) && mask==0);
    burning[2]=2;
    CHECK(!ReadInfernoBurningMask(burning,sizeof(burning),mask) && mask==0);
}
