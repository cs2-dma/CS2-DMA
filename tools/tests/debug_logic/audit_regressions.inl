#include "Features/WebRadar/web_remote.h"
#include "app/Platform/overlay.h"
#include "../../../src/Features/ESP/DataReader/intervals.h"

struct FullInventoryReplay {
    static constexpr int kMaxInventoryWeapons = 16;
    static constexpr uint16_t kWeaponC4Id = 49;
    static constexpr uint32_t kEntityHandleMask = 0x7FFF, kEntitySlotMask = 0x1FF;
    struct Reader : PlayerRepairReplay::Reader {
        int failAtBatch = 0;
        bool ExecuteReadScatter(int) { return Execute() && batches != failAtBatch; }
    } mem;
    esp::data::PreservedScatterReads<64 * (2 * kMaxInventoryWeapons + 6)> reads;
    struct Offsets {
        uintptr_t CPlayer_WeaponServices_m_hMyWeapons = 0x10;
        uintptr_t CPlayer_WeaponServices_m_iAmmo = 0;
        uintptr_t C_EconEntity_m_AttributeManager = 0x20;
        uintptr_t C_AttributeContainer_m_Item = 0x20;
        uintptr_t C_EconItemView_m_iItemDefinitionIndex = 0x20;
    } ofs;
    struct EntityBlockCache {
        static constexpr int kBlockCount = 64;
        uintptr_t blocks[kBlockCount]{};
        uintptr_t Get(uint32_t block) const { return block < kBlockCount ? blocks[block] : 0; }
        void Invalidate(uint32_t block) { if (block < kBlockCount) blocks[block] = 0; }
    } s_entityBlockCache;
    bool fullInventoryLaneDue = true, webRadarDemandActive = true, wantsNoKnifeInventoryData = false;
    bool wantsEspBombInfo = true, wantsRadarShowBomb = false;
    bool fullInventoryReadFailed = false, fullInventoryC4CoverageComplete = false;
    bool fullInventoryPlayerCoverageComplete[64]{}, inventoryHasBombBySlot[64]{}, s_cachedInventoryHasBombResolved[64]{};
    int handle = 0, inventoryPlayerSlotCount = 1, inventoryPlayerSlots[64]{};
    int inventoryHandleFailures = 0, weaponEntryFailures = 0, weaponEntityFailures = 0, weaponMetaFailures = 0;
    int teams[64]{}, healths[64]{}, inventoryWeaponCounts[64]{}, s_cachedInvCounts[64]{};
    uint8_t lifeStates[64]{};
    uint32_t s_activeEntitySlotSize = 0x70;
    uint64_t inventoryNowUs = 1000000, s_lastFullInventoryLaneUs = 0, s_lastInventoryMetaRefreshUs = 0;
    uintptr_t entityList = 0x100000, weaponC4Entity = 0, pawns[64]{}, weaponServices[64]{};
    uint32_t pawnHandles[64]{};
    esp::data::FlashbangStock s_flashbangStock[64]{};
    uintptr_t inventoryWeaponHandleArrays[64]{}, s_cachedInvHandleArrays[64]{};
    uint32_t inventoryWeaponHandles[64][kMaxInventoryWeapons]{}, s_cachedInventoryWeaponHandlesResolved[64][kMaxInventoryWeapons]{};
    uintptr_t inventoryWeaponEntries[64][kMaxInventoryWeapons]{}, s_cachedInventoryWeaponEntries[64][kMaxInventoryWeapons]{};
    uintptr_t inventoryWeapons[64][kMaxInventoryWeapons]{}, s_cachedInventoryWeaponsResolved[64][kMaxInventoryWeapons]{};
    uint16_t inventoryWeaponIds[64][kMaxInventoryWeapons]{}, s_cachedInventoryWeaponIdsResolved[64][kMaxInventoryWeapons]{};
    static bool isLikelyGamePointer(uintptr_t pointer) { return pointer >= 0x10000 && pointer < 0x7FFFFFFFFFFF; }
    static bool isValidEntityHandle(uint32_t value) { return value != UINT32_MAX && (value & kEntityHandleMask) != 0; }
    static void logUpdateDataIssue(const char*, const char*) {}
    int getInventorySlotCount(int slot) const { return std::clamp(inventoryWeaponCounts[slot], 0, kMaxInventoryWeapons); }
    void queueInventoryRead(int readHandle, uintptr_t address, void* output, size_t bytes, DWORD* completed = nullptr) {
        reads.Add(mem, readHandle, address, output, bytes, completed);
    }
    bool executeInventoryReads(int readHandle) { return reads.Execute(mem, readHandle); }
    void storeInventoryFullSlotToCache(int slot) {
        s_cachedInvCounts[slot] = inventoryWeaponCounts[slot];
        s_cachedInvHandleArrays[slot] = inventoryWeaponHandleArrays[slot];
        memcpy(s_cachedInventoryWeaponHandlesResolved[slot], inventoryWeaponHandles[slot], sizeof(inventoryWeaponHandles[slot]));
        memcpy(s_cachedInventoryWeaponEntries[slot], inventoryWeaponEntries[slot], sizeof(inventoryWeaponEntries[slot]));
        memcpy(s_cachedInventoryWeaponsResolved[slot], inventoryWeapons[slot], sizeof(inventoryWeapons[slot]));
        memcpy(s_cachedInventoryWeaponIdsResolved[slot], inventoryWeaponIds[slot], sizeof(inventoryWeaponIds[slot]));
        s_cachedInventoryHasBombResolved[slot] = inventoryHasBombBySlot[slot];
    }
    FullInventoryReplay() {
        pawns[0] = 0x200000; weaponServices[0] = 0x300000; teams[0] = 2; healths[0] = 100;
        mem.Set(0x300010, int{1}); mem.Set(0x300018, uintptr_t{0x400000});
        mem.Set(0x400000, uint32_t{65});
        mem.Set(entityList + 0x10, uintptr_t{0x500000});
        mem.Set(0x500000 + 0x70 * 65, uintptr_t{0x600000});
        mem.Set(0x600060, uint16_t{kWeaponC4Id});
    }
    void Tick() {
        fullInventoryReadFailed = fullInventoryC4CoverageComplete = false;
        memset(fullInventoryPlayerCoverageComplete, 0, sizeof(fullInventoryPlayerCoverageComplete));
        inventoryPlayerSlotCount = 1;
        inventoryHandleFailures = weaponEntryFailures = weaponEntityFailures = weaponMetaFailures = 0;
        #include "../../../src/Features/ESP/DataReader/inventory_parts/inventory_full_lane.inl"
        inventoryNowUs += 1000000;
    }
};

void TestFullInventoryReadContinuity()
{
    {
        auto fixture = std::make_unique<FullInventoryReplay>();
        auto& f = *fixture;
        using Stock = esp::data::FlashbangStock;
        f.pawnHandles[0] = 65;
        f.ofs.CPlayer_WeaponServices_m_iAmmo = 0x40;
        const auto address = f.weaponServices[0] + f.ofs.CPlayer_WeaponServices_m_iAmmo +
            Stock::kAmmoIndex * sizeof(uint16_t);
        auto readStock = [&](uint64_t sampleTime) {
            return f.s_flashbangStock[0].Current(f.pawns[0], f.weaponServices[0], f.pawnHandles[0], sampleTime);
        };
        for (const uint16_t count : {uint16_t{2}, uint16_t{1}, uint16_t{0}}) {
            f.mem.Set(address, count);
            const auto sampleTime = f.inventoryNowUs;
            f.Tick();
            CHECK(readStock(sampleTime) == count);
            uint16_t grenades[4]{Stock::kItemId, 45};
            CHECK(esp::data::ApplyFlashbangStock(grenades, 2, readStock(sampleTime)) == count + 1);
            CHECK(grenades[0] == 45);
            for (int i = 1; i <= count; ++i) CHECK(grenades[i] == Stock::kItemId);
            CHECK(readStock(sampleTime + 200001) == -1);
            ++f.pawnHandles[0];
            CHECK(readStock(sampleTime) == -1);
        }
        f.mem.memory.erase(address);
        const auto sampleTime = f.inventoryNowUs;
        f.Tick();
        CHECK(readStock(sampleTime) == -1);
        uint16_t grenades[4]{Stock::kItemId, 45};
        CHECK(esp::data::ApplyFlashbangStock(grenades, 2, readStock(sampleTime)) == 2);
        CHECK(grenades[0] == Stock::kItemId);
    }
    for (int scenario = 0; scenario < 5; ++scenario) {
        auto fixture = std::make_unique<FullInventoryReplay>();
        auto& f = *fixture;
        if (scenario == 0) f.mem.memory.erase(0x500000 + 0x70 * 65);
        f.Tick();
        if (scenario == 0) {
            CHECK(f.inventoryWeapons[0][0] == 0 && !f.inventoryHasBombBySlot[0]);
            CHECK(!f.fullInventoryC4CoverageComplete);
            continue;
        }
        CHECK(f.inventoryWeaponIds[0][0] == 49 && f.inventoryHasBombBySlot[0]);
        CHECK(f.fullInventoryC4CoverageComplete);
        if (scenario == 1) {
            f.mem.Set(0x300018, uintptr_t{0x410000});
            f.Tick();
            CHECK(f.inventoryWeaponHandles[0][0] == 0 && f.inventoryWeapons[0][0] == 0);
            CHECK(!f.inventoryHasBombBySlot[0] && !f.fullInventoryC4CoverageComplete);
            f.mem.Set(0x410000, uint32_t{66});
            f.mem.Set(0x500000 + 0x70 * 66, uintptr_t{0x610000});
            f.mem.Set(0x610060, uint16_t{7});
            f.Tick();
            CHECK(f.inventoryWeaponIds[0][0] == 7 && !f.inventoryHasBombBySlot[0]);
            CHECK(f.fullInventoryC4CoverageComplete);
        } else if (scenario == 2) {
            f.mem.Set(0x300010, int{2});
            f.mem.Set(0x300018, uintptr_t{0x410000});
            f.mem.shortAddress = 0x300018;
            f.Tick();
            CHECK(f.inventoryWeaponCounts[0] == 1 && f.inventoryWeaponHandleArrays[0] == 0x400000);
            CHECK(!f.fullInventoryC4CoverageComplete);
        } else if (scenario == 3) {
            f.mem.Set(0x400000, uint32_t{513});
            f.mem.Set(f.entityList + 0x18, uintptr_t{0x510000});
            f.Tick();
            CHECK(f.inventoryWeaponHandles[0][0] == 513 && f.inventoryWeapons[0][0] == 0);
            CHECK(f.inventoryWeaponIds[0][0] == 0 && !f.inventoryHasBombBySlot[0]);
            CHECK(!f.fullInventoryC4CoverageComplete);
            f.mem.Set(0x510000 + 0x70, uintptr_t{0x620000});
            f.mem.Set(0x620060, uint16_t{9});
            f.Tick();
            CHECK(f.inventoryWeaponIds[0][0] == 9 && f.fullInventoryC4CoverageComplete);
        } else {
            f.mem.Set(0x400000, uint32_t{0});
            f.Tick();
            CHECK(f.inventoryWeaponIds[0][0] == 0 && !f.inventoryHasBombBySlot[0]);
        }
    }
    for (int failedStage = 1; failedStage <= 5; ++failedStage) {
        auto fixture = std::make_unique<FullInventoryReplay>();
        auto& f = *fixture;
        f.Tick();
        f.mem.Set(0x300018, uintptr_t{0x410000});
        f.mem.Set(0x410000, uint32_t{513});
        f.mem.Set(f.entityList + 0x18, uintptr_t{0x510000});
        f.mem.Set(0x510000 + 0x70, uintptr_t{0x620000});
        f.mem.Set(0x620060, uint16_t{9});
        f.mem.failAtBatch = f.mem.batches + failedStage;
        f.Tick();
        CHECK(f.fullInventoryReadFailed && !f.fullInventoryC4CoverageComplete);
        CHECK(f.inventoryWeaponHandleArrays[0] == 0x400000 && f.s_cachedInvHandleArrays[0] == 0x400000);
        CHECK(f.inventoryWeaponHandles[0][0] == 65 && f.s_cachedInventoryWeaponHandlesResolved[0][0] == 65);
        CHECK(f.inventoryWeapons[0][0] == 0x600000 && f.s_cachedInventoryWeaponsResolved[0][0] == 0x600000);
        CHECK(f.inventoryWeaponIds[0][0] == 49 && f.s_cachedInventoryWeaponIdsResolved[0][0] == 49);
        f.mem.failAtBatch = 0;
        f.Tick();
        CHECK(f.inventoryWeaponHandles[0][0] == 513 && f.inventoryWeaponIds[0][0] == 9);
        CHECK(!f.inventoryHasBombBySlot[0] && f.fullInventoryC4CoverageComplete);
    }
}

namespace engine_read_replay {
    namespace g {
        inline std::atomic<uintptr_t> clientBase{0x200000}, engine2Base{0x100000};
    }
    namespace runtime_offsets {
        struct Offsets {
            std::ptrdiff_t dwNetworkGameClient = 0x100;
            std::ptrdiff_t dwNetworkGameClient_signOnState = 0x230;
            std::ptrdiff_t dwNetworkGameClient_localPlayer = 0x240;
            std::ptrdiff_t dwNetworkGameClient_maxClients = 0x250;
            std::ptrdiff_t dwNetworkGameClient_isBackgroundMap = 0x260;
        };
        inline const Offsets& Get() { static const Offsets offsets; return offsets; }
    }
    struct Fixture {
        struct Reader : PlayerRepairReplay::Reader {
            uintptr_t GetModuleBase(const char*) { return g::engine2Base.load(); }
            void AddScatterReadRequest(int*, uintptr_t address, void* output, size_t size, DWORD* completed) {
                PlayerRepairReplay::Reader::AddScatterReadRequest(0, address, output, size, completed);
            }
            bool ExecuteReadScatter(int*) { return Execute(); }
        } mem;
        struct Event { const char* action; const char* reason; };
        enum class DmaCacheMode { Live, Maintenance };
        int handleToken = 0;
        int* s_engineScatterHandle = nullptr;
        std::atomic<uint64_t> s_dmaSessionGeneration{0};
        std::atomic<bool> s_dmaRecovering{false};
        std::atomic<bool> s_engineStatusResolved{false}, s_engineBackgroundMap{false};
        std::atomic<bool> s_engineMenu{false}, s_engineInGame{false};
        std::atomic<int32_t> s_engineSignOnState{-1}, s_engineLocalPlayerSlot{-1}, s_engineMaxClients{0};
        uint64_t nowUs = 1000000;
        std::string failureStage, failureDetail;
        int transitions = 0;
        Fixture() {
            static uint64_t generation = 300000;
            s_dmaSessionGeneration = ++generation;
            mem.Set(0x100100, uintptr_t{0x300000});
            mem.Set(0x300230, int32_t{6});
            mem.Set(0x300228, int32_t{6});
            mem.Set(0x300240, int32_t{0});
            mem.Set(0x300250, int32_t{64});
            mem.Set(0x300260, uint8_t{0});
        }
        uint64_t TickNowUs() const { return nowUs; }
        int* CreateTrackedScatterHandle(Reader&) { return &handleToken; }
        static void CloseTrackedScatterHandle(Reader&, int*) {}
        void RecordEngineReadFailure(Event event) { failureStage = event.action; failureDetail = event.reason; }
        template<class... T> static void DmaLogPrintf(T...) {}
        template<class... T> static void ApplyDmaRuntimeCacheProfile(T...) {}
        template<class... T> static void refreshDmaCaches(T...) {}
        template<class... T> void handleSceneTransition(T...) { ++transitions; }
        static void RequestDmaRecovery(const char*) {}
        void Run() {
            using esp::DmaRefreshTier;
            #include "../../../src/Features/ESP/DataReader/update_parts/update_engine_state.inl"
        }
    };
}

void TestEngineReadContinuity()
{
    using engine_read_replay::Fixture;
    Fixture engine;
    engine.Run();
    CHECK(engine.s_engineStatusResolved && engine.s_engineInGame && !engine.s_engineMenu);
    engine.nowUs += 30000;
    engine.mem.failedBatchesRemaining = 1;
    engine.Run();
    CHECK(engine.s_engineStatusResolved && engine.s_engineInGame);
    CHECK(engine.failureStage == "root_batch");
    engine.nowUs += 30000;
    engine.mem.Set(0x300230, int32_t{3});
    engine.Run();
    CHECK(engine.s_engineInGame);
    engine.nowUs += 200000;
    engine.mem.shortAddress = 0x300230;
    engine.Run();
    CHECK(engine.failureStage == "signon_incomplete");
    CHECK(engine.s_engineInGame);
    engine.nowUs += 60000;
    engine.mem.shortAddress = 0;
    engine.Run();
    CHECK(engine.s_engineInGame && !engine.s_engineMenu);
    engine.nowUs += 260000;
    engine.Run();
    CHECK(engine.s_engineMenu && !engine.s_engineInGame);

    Fixture zero;
    zero.Run();
    zero.nowUs += 30000;
    zero.mem.Set(0x100100, uintptr_t{0});
    zero.Run();
    CHECK(zero.s_engineInGame);
    zero.nowUs += 300000;
    zero.mem.shortAddress = 0x100100;
    zero.Run();
    CHECK(zero.failureStage == "root_incomplete");
    CHECK(zero.s_engineInGame);
    zero.nowUs += 240000;
    zero.mem.shortAddress = 0;
    zero.Run();
    CHECK(!zero.s_engineMenu);
    zero.nowUs += 510000;
    zero.Run();
    CHECK(zero.s_engineMenu && zero.s_engineStatusResolved);

    Fixture stale;
    stale.Run();
    const int initialTransitions = stale.transitions;
    stale.nowUs += 600000;
    stale.mem.shortAddress = 0x300230;
    stale.Run();
    CHECK(!stale.s_engineStatusResolved && !stale.s_engineInGame && !stale.s_engineMenu);
    CHECK(stale.failureDetail.find("sign=1/") != std::string::npos);
    CHECK(stale.transitions == initialTransitions);
    stale.mem.shortAddress = 0;
    stale.nowUs += 30000;
    stale.Run();
    CHECK(stale.s_engineInGame);
    CHECK(stale.transitions == initialTransitions);
}

struct BonePipelineReplay {
    struct Reader : PlayerRepairReplay::Reader {
        bool Read(uintptr_t address, void* output, size_t size) {
            const auto it = memory.find(address);
            if (it == memory.end() || it->second.size() < size) return false;
            std::memcpy(output, it->second.data(), size);
            return true;
        }
    } mem;
    struct Offsets {
        uintptr_t C_BaseEntity_m_pGameSceneNode = 0x10;
        uintptr_t CGameSceneNode_m_vecAbsOrigin = 0x20;
        uintptr_t CSkeletonInstance_m_modelState = 0x40;
    } ofs;
    struct Debug {
        bool Enabled(uint32_t) const { return false; }
        bool Tick(uint32_t, uint32_t&, uint32_t) const { return false; }
    } narrowDebug;
    enum class RuntimeSubsystem { Bones };
    std::atomic<uint64_t> s_sceneResetSerial{0}, s_lastBulkEvictionUs{0};
    std::atomic<uint32_t> s_stageBonePoseSlots{0}, s_stageBonePointerValidationSlots{0};
    std::atomic<uint32_t> s_stageBonePoseRanges{0}, s_stageBonePoseBytes{0};
    esp::PlayerData s_players[64] = {}, s_prevPlayers[64] = {};
    uintptr_t pawns[64] = {}, sceneNodes[64] = {};
    uint32_t pawnHandles[64] = {};
    int healths[64] = {}, teams[64] = {}, playerResolvedSlots[64] = {};
    uint8_t lifeStates[64] = {}, hitboxCounts[64] = {};
    Vector3 positions[64] = {}, allBones[64][esp::kPlayerStoredBoneCount] = {};
    esp::HitboxCapsule allHitboxes[64][esp::kMaximumPlayerHitboxes] = {};
    esp::data::BonePoseAnchor poseAnchors[64] = {};
    bool coreReadPlausible[64] = {}, liveTeamReads[64] = {}, hasBoneData[64] = {}, hasHitboxData[64] = {};
    uint64_t boneSampleTimeUs[64] = {}, hitboxSampleTimeUs[64] = {};
    uint64_t nowUs = 2400000000ULL;
    int handle = 0, playerResolvedSlotCount = 2, s_localTeam = 2, localControllerTeam = 2;
    uintptr_t s_localPawn = 0;
    int s_localPlayerIndex = 0;
    bool wantsEspSkeleton = true, wantsEspShowTeammates = true, localTeamLiveResolved = true;
    bool localTeamLikelySwitched = false, allowScheduledBoneReads = true, _boneReadsActiveTick = false;
    uint64_t TickNowUs() const { return nowUs; }
    static bool isLikelyGamePointer(uintptr_t pointer) { return pointer >= 0x10000 && pointer < 0x0000800000000000ULL; }
    static bool isValidWorldPos(const Vector3& value) { return IsFiniteVec(value); }
    static void MarkSubsystemHealthy(RuntimeSubsystem, uint64_t) {}
    static void MarkSubsystemDegraded(RuntimeSubsystem, uint64_t) {}
    static void MarkSubsystemFailed(RuntimeSubsystem, uint64_t) {}
    static void SetSubsystemUnknown(RuntimeSubsystem) {}
    static void logUpdateDataIssue(const char*, const char*) {}
    template<class... T> static void DmaLogPrintf(const char*, T...) {}
    template<class... T> static void refreshDmaCaches(T...) {}
    BonePipelineReplay() {
        static uint64_t serial = 100000;
        s_sceneResetSerial = ++serial;
        for (int slot = 1; slot <= 2; ++slot) {
            playerResolvedSlots[slot - 1] = slot;
            pawns[slot] = 0x100000u + static_cast<uintptr_t>(slot) * 0x10000u;
            pawnHandles[slot] = static_cast<uint32_t>(slot + 64);
            healths[slot] = 100;
            teams[slot] = 3;
            coreReadPlausible[slot] = liveTeamReads[slot] = true;
            positions[slot] = {100, 200, 0};
            SetPose(slot, 0x200000u + static_cast<uintptr_t>(slot) * 0x10000u);
        }
    }
    void SetPose(int slot, uintptr_t node) {
        mem.Set(pawns[slot] + ofs.C_BaseEntity_m_pGameSceneNode, node);
        mem.Set(node + ofs.CSkeletonInstance_m_modelState + 0x80, node + 0x4000u);
        mem.Set(node + ofs.CGameSceneNode_m_vecAbsOrigin, positions[slot]);
        esp::data::BoneReadBatch pose;
        for (int i = 0; i < esp::kPlayerStoredBoneCount; ++i) {
            const int id = esp::kPlayerStoredBoneIds[i];
            float height = 30;
            if (id == esp::HEAD) height = 72;
            else if (id == esp::PELVIS) height = 36;
            else if (id == esp::CHEST) height = 55;
            else if (id == esp::SPINE2) height = 46;
            const esp::data::BoneTransform transform{{100, 200, height}, 1, {0, 0, 0, 1}};
            std::memcpy(pose.transforms.data() + static_cast<size_t>(id) * 32u, &transform, sizeof(transform));
        }
        mem.Set(node + 0x4000u, pose.transforms);
    }
    void Run() {
        using esp::DmaRefreshTier;
        using esp::DmaRefreshTrigger;
        #include "../../../src/Features/ESP/DataReader/bone_reads.inl"
    }
    void Publish() {
        for (int slot = 1; slot <= 2; ++slot) {
            CHECK(hasBoneData[slot]);
            CHECK(esp::data::EvaluateAnchoredBonePose(allBones[slot], poseAnchors[slot],
                pawns[slot], boneSampleTimeUs[slot]).plausible);
            auto& player = s_players[slot];
            player.valid = player.hasBones = player.boneAnchorValid = true;
            player.pawn = pawns[slot]; player.pawnHandle = pawnHandles[slot];
            player.health = 100; player.team = 3; player.position = positions[slot];
            player.bonesUpdatedAtUs = boneSampleTimeUs[slot];
            player.boneAnchorPosition = poseAnchors[slot].position;
            std::memcpy(player.bones, allBones[slot], sizeof(player.bones));
            s_prevPlayers[slot] = player;
        }
    }
};

void TestBonePipelineReadIsolation()
{
    auto replay = std::make_unique<BonePipelineReplay>();
    replay->mem.failedBatchesRemaining = 3;
    replay->Run();
    replay->Publish();
    CHECK(replay->boneSampleTimeUs[1] == replay->nowUs);
    CHECK(replay->boneSampleTimeUs[2] == replay->nowUs);
    replay->nowUs += 6000;
    replay->mem.failedBatchesRemaining = 1;
    replay->Run();
    replay->Publish();
    CHECK(replay->boneSampleTimeUs[1] == replay->nowUs);
    CHECK(replay->boneSampleTimeUs[2] == replay->nowUs);
    const auto previousSample = replay->boneSampleTimeUs[1];
    replay->nowUs += 6000;
    replay->mem.shortAddress = 0x214000;
    replay->Run();
    replay->Publish();
    CHECK(replay->boneSampleTimeUs[1] == previousSample);
    CHECK(replay->boneSampleTimeUs[2] == replay->nowUs);
    replay->nowUs += 6000;
    replay->SetPose(1, 0x310000);
    replay->mem.shortAddress = 0x314000;
    replay->Run();
    replay->Publish();
    CHECK(replay->sceneNodes[1] == 0x310000);
    CHECK(replay->boneSampleTimeUs[1] == previousSample);
    replay->nowUs += 6000;
    replay->mem.shortAddress = 0;
    const auto batches = replay->mem.batches;
    replay->Run();
    replay->Publish();
    CHECK(replay->mem.batches == batches + 1);
    CHECK(replay->boneSampleTimeUs[1] == replay->nowUs);
    CHECK(replay->boneSampleTimeUs[2] == replay->nowUs);
    const auto goodSample = replay->boneSampleTimeUs[1];
    replay->mem.memory.erase(0x314000);
    for (int tick = 0; tick < 160; ++tick) {
        replay->nowUs += 6000;
        replay->Run();
        CHECK(replay->boneSampleTimeUs[1] == goodSample || replay->boneSampleTimeUs[1] == 0);
        CHECK(replay->hasBoneData[2]);
        CHECK(replay->boneSampleTimeUs[2] == replay->nowUs);
    }
    CHECK(!replay->hasBoneData[1]);
    CHECK(replay->boneSampleTimeUs[1] == 0);
    replay->nowUs += 6000;
    replay->SetPose(1, 0x310000);
    replay->Run();
    replay->Publish();
    CHECK(replay->boneSampleTimeUs[1] == replay->nowUs);
    // Transient sceneNode / boneArray zero-reads must accept fresh pose batches via cache reuse.
    const auto reusedSample = replay->boneSampleTimeUs[1];
    replay->nowUs += 6000;
    replay->mem.memory.erase(replay->pawns[1] + replay->ofs.C_BaseEntity_m_pGameSceneNode);
    replay->Run();
    replay->Publish();
    CHECK(replay->hasBoneData[1]);
    CHECK(replay->boneSampleTimeUs[1] == replay->nowUs);
    CHECK(replay->boneSampleTimeUs[1] > reusedSample);
    replay->mem.Set(replay->pawns[1] + replay->ofs.C_BaseEntity_m_pGameSceneNode, uintptr_t{0x310000});
    replay->nowUs += 6000;
    replay->mem.memory.erase(0x310000u + replay->ofs.CSkeletonInstance_m_modelState + 0x80u);
    replay->Run();
    replay->Publish();
    CHECK(replay->hasBoneData[1]);
    CHECK(replay->boneSampleTimeUs[1] == replay->nowUs);
    replay->SetPose(1, 0x310000);
    replay->nowUs += 6000;
    ++replay->pawnHandles[1];
    replay->mem.memory.erase(0x314000);
    replay->Run();
    CHECK(!replay->hasBoneData[1]);
    CHECK(replay->boneSampleTimeUs[1] == 0);
    CHECK(replay->boneSampleTimeUs[2] == replay->nowUs);
    for (const auto start : {2147483000ULL, 4294967000ULL, 86400000000ULL}) {
        replay = std::make_unique<BonePipelineReplay>();
        replay->nowUs = start;
        for (int tick = 0; tick < 30; ++tick) {
            replay->Run();
            replay->Publish();
            CHECK(replay->boneSampleTimeUs[1] == replay->nowUs);
            CHECK(replay->boneSampleTimeUs[2] == replay->nowUs);
            replay->nowUs += 6000;
        }
    }
}

struct BombAcquisitionReplay {
    BonePipelineReplay::Reader mem;
    struct Offsets {
        uintptr_t dwPlantedC4 = 0, dwWeaponC4 = 0;
        uintptr_t C_BaseEntity_m_pGameSceneNode = 0x100, C_BaseEntity_m_hOwnerEntity = 0x110;
        uintptr_t C_CSWeaponBase_m_nDropTick = 0x120, C_CSWeaponBase_m_bCanBePickedUp = 0x130;
        uintptr_t C_BaseEntity_m_vecVelocity = 0x140, CGameSceneNode_m_vecAbsOrigin = 0x80;
        uintptr_t C_PlantedC4_m_bBombTicking = 0x200, C_PlantedC4_m_bBeingDefused = 0x210;
        uintptr_t C_PlantedC4_m_bHasExploded = 0x220, C_PlantedC4_m_bBombDefused = 0x230;
        uintptr_t C_PlantedC4_m_bC4Activated = 0x240, C_PlantedC4_m_hBombDefuser = 0x250;
        uintptr_t C_PlantedC4_m_flC4Blow = 0x260, C_PlantedC4_m_flTimerLength = 0x270;
        uintptr_t C_PlantedC4_m_flDefuseCountDown = 0x280, C_PlantedC4_m_flDefuseLength = 0x290;
    } ofs;
    esp::BombState s_bombState;
    enum { BombResolveSourceCarrySignal = 8, BombResolveSourceCarrySticky = 16, BombResolveSourceAttachGrace = 32 };
    int handle = 0, s_cachedBombCarryOwnerSlot = -1;
    uint64_t nowUs = 2400000000ULL, bombCacheEpoch = 0, s_cachedBombCarryOwnerUs = 0;
    bool bombPlantedByRules = false, bombDroppedByRules = false, bombDroppedRulesRoseThisTick = false;
    bool weaponC4RootFresh = false;
    bool plantedFromRecentEntity = false;
    bool s_bombTerminalAwaitingRulesClear = false;
    bool bombPlantedRulesRoseThisTick = false, inventoryC4CarrierEvidence = false, worldScanFoundC4 = false;
    bool _playerHierarchyActiveTick = false, _playerAuxActiveTick = false, _inventoryActiveTick = false;
    bool _inventoryFullTick = false, _boneReadsActiveTick = false, worldScanCommitted = false;
    bool plantedDefuseProbeHint = false;
    uintptr_t plantedC4Entity = 0, weaponC4Entity = 0x400000, worldScanC4Entity = 0, worldScanPlantedC4Entity = 0;
    uintptr_t s_cachedPlantedRootCandidate = 0, s_cachedPlantedMetaEntity = 0, s_explodedEntityTaintPtr = 0;
    uint64_t s_cachedPlantedRootSeenUs = 0, s_cachedPlantedMetaUs = 0;
    uint8_t s_cachedPlantedTicking = 0, s_cachedPlantedBeingDefused = 0, s_cachedPlantedHasExploded = 0;
    uint8_t s_cachedPlantedBombDefused = 0, s_cachedPlantedActivated = 0;
    uint32_t s_cachedPlantedDefuserHandle = 0;
    float s_cachedPlantedBlowTime = 0, s_cachedPlantedTimerLength = 0;
    float s_cachedPlantedDefuseEndTime = 0, s_cachedPlantedDefuseLength = 0;
    uintptr_t s_cachedPlantedPosEntity = 0, s_mergedPlantedEntity = 0, s_mergedBombSceneNode = 0;
    Vector3 s_cachedPlantedWorldPos{NAN,NAN,NAN};
    uintptr_t s_mergedWeaponEntity = 0, s_cachedWeaponRootCandidate = 0, s_mergedWeaponC4SceneNode = 0;
    uint64_t s_mergedWeaponEntityUs = 0;
    uint32_t s_mergedWeaponListOrdinal = 0, weaponC4ListOrdinal = 0;
    uint8_t weaponC4ResolutionMode = 0;
    uintptr_t s_cachedWeaponDynamicEntity = 0;
    uint64_t s_cachedWeaponDynamicUs = 0, s_cachedWeaponPositionUs = 0;
    uint32_t s_cachedWeaponOwnerHandle = 0, s_cachedWeaponDropTick = 0;
    uint8_t s_cachedWeaponCanBePickedUp = 0;
    bool s_cachedWeaponCanBePickedUpKnown = false, s_cachedWeaponPosValid = false;
    Vector3 s_cachedWeaponWorldPos{NAN,NAN,NAN}, s_cachedWeaponVelocity{};
    uintptr_t s_recentDropTickEdgeEntity = 0, s_ownerDetachedWeaponEntity = 0, s_recentOwnerAttachEntity = 0;
    uint32_t s_recentDropTickEdge = 0;
    uint64_t s_recentDropTickEdgeUntilUs = 0, s_recentOwnerAttachUntilUs = 0;
    uint32_t weaponC4OwnerHandle = 0, weaponC4DropTick = 0, bombDefuserHandle = 0;
    uint8_t weaponC4CanBePickedUp = 0, bombTicking = 0, bombBeingDefused = 0;
    uint8_t bombHasExploded = 0, bombDefused = 0, bombActivated = 0;
    float bombBlowTime = 0, bombTimerLength = 0, bombDefuseEndTime = 0, bombDefuseLength = 0;
    bool weaponC4CanBePickedUpKnown = false, weaponC4PosValid = false;
    bool weaponC4RecentDropTickEdge = false, weaponC4RecentOwnerAttach = false, weaponC4DetachedCurrent = false;
    uintptr_t bombSceneNode = 0, weaponC4SceneNode = 0;
    Vector3 weaponC4WorldPos{NAN,NAN,NAN}, bombWorldPos{NAN,NAN,NAN}, weaponC4Velocity{};
    Vector3 bombCollisionMins{}, bombCollisionMaxs{}, weaponC4CollisionMins{}, weaponC4CollisionMaxs{};
    bool metadataFresh = false, positionFresh = false, plantedFresh = false;
    static uintptr_t sanitizePointer(uintptr_t ptr) { return BonePipelineReplay::isLikelyGamePointer(ptr) ? ptr : 0; }
    static uintptr_t resolvePlantedC4Entity(uintptr_t ptr) { return sanitizePointer(ptr); }
    static uintptr_t resolveWeaponC4Entity(uintptr_t ptr) { return sanitizePointer(ptr); }
    static bool hasC4ItemDefinition(uintptr_t ptr) { return sanitizePointer(ptr) != 0; }
    static bool looksLikePlantedC4Entity(uintptr_t ptr) { return sanitizePointer(ptr) != 0; }
    static bool isValidWorldPos(const Vector3& value) { return IsFiniteVec(value); }
    static bool isDroppedC4PositionPlausible(const Vector3& value) { return IsFiniteVec(value); }
    bool readValue(uintptr_t address, void* output, size_t bytes) { return address != mem.shortAddress && mem.Read(address, output, bytes); }
    bool readPointer(uintptr_t address, uintptr_t* output) { return readValue(address, output, sizeof(*output)); }
    bool executeOptionalScatterRead() { return mem.Execute(); }
    void clearPlantedMetadataSample() {
        bombTicking = bombBeingDefused = bombHasExploded = bombDefused = bombActivated = 0;
        bombDefuserHandle = 0;
        bombBlowTime = bombTimerLength = bombDefuseEndTime = bombDefuseLength = 0;
    }
    void clearCachedPlantedRuntimeData() {
        s_cachedPlantedRootSeenUs = s_cachedPlantedMetaUs = 0;
        s_cachedPlantedMetaEntity = s_cachedPlantedPosEntity = 0;
        s_cachedPlantedTicking = s_cachedPlantedBeingDefused = s_cachedPlantedHasExploded = 0;
        s_cachedPlantedBombDefused = s_cachedPlantedActivated = 0;
        s_cachedPlantedDefuserHandle = 0;
        s_cachedPlantedBlowTime = s_cachedPlantedTimerLength = 0;
        s_cachedPlantedDefuseEndTime = s_cachedPlantedDefuseLength = 0;
        s_cachedPlantedWorldPos = {NAN,NAN,NAN};
    }
    BombAcquisitionReplay() {
        static uint64_t epoch = 700000;
        bombCacheEpoch = ++epoch;
        mem.Set(0x400100, uintptr_t{0x500000});
        mem.Set(0x400110, uint32_t{65});
        mem.Set(0x400120, uint32_t{1});
        mem.Set(0x400130, uint8_t{0});
        mem.Set(0x400140, Vector3{});
        mem.Set(0x500080, Vector3{100,200,30});
    }
    void Run() {
        namespace g = engine_read_replay::g;
        #include "../../../src/Features/ESP/DataReader/bomb_parts/bomb_entity_acquisition.inl"
        metadataFresh = weaponC4MetadataFresh;
        positionFresh = weaponC4PositionFresh;
        plantedFresh = plantedMetaFresh;
    }
};

struct BombOwnerReplay : BombAcquisitionReplay {
    int weaponC4OwnerPlayerIndex = -1, s_lastObservedBombOwnerSlot = -1;
    int s_cachedBombAttachedOwnerSlot = -1, s_freshInventoryC4CarrierSlot = -1;
    uint64_t s_cachedBombAttachedOwnerUs = 0, s_freshInventoryC4CarrierUs = 0;
    uintptr_t s_freshInventoryC4Entity = 0;
    esp::data::BombCarrySample s_inventoryC4Sample;
    bool freshInventoryC4CarrierEvidence = false, strictInventoryC4CarrierEvidence = false;
    int inventoryC4CarrierSlot = -1, playerResolvedSlotCount = 1;
    int playerResolvedSlots[64] = {}, healths[64] = {}, teams[64] = {};
    uint8_t lifeStates[64] = {};
    Vector3 positions[64] = {};
    uintptr_t activeWeapons[64] = {};
    bool activeC4CarryBySlot[64] = {}, bombCarrierBySlot[64] = {};
    bool selected = false, carried = false, spatial = false;
    static int findPlayerIndexByEntityHandle(uint32_t handle) { return handle == 65 ? 0 : -1; }
    BombOwnerReplay() {
        metadataFresh = true;
        weaponC4OwnerHandle = 65;
        weaponC4WorldPos = {100,200,0};
        weaponC4PosValid = true;
        healths[0] = 100;
        teams[0] = 2;
        positions[0] = {100,200,0};
        activeWeapons[0] = weaponC4Entity;
    }
    void RunOwner() {
        weaponC4OwnerPlayerIndex = -1;
        const bool weaponC4MetadataFresh = metadataFresh;
        #include "../../../src/Features/ESP/DataReader/bomb_parts/bomb_owner_signals.inl"
        selected = weaponC4OwnerSelectedC4;
        carried = treatWeaponC4OwnerAsCarrier || anyBombCarrierNow;
        spatial = weaponC4SpatialCarryVeto || weaponC4LooksDroppedNearOwner || weaponC4SpatialCarrySlot >= 0;
    }
};

struct BombPublicationReplay : BombOwnerReplay {
    std::atomic<int> s_engineSignOnState{6};
    std::atomic<bool> s_engineInGame{true}, s_engineMenu{false};
    std::atomic<uint64_t> s_bombEpoch{bombCacheEpoch};
    uint64_t s_bombDropGeneration = 1, s_explodedEntityTaintUntilUs = 0;
    bool bombEpochJustWiped = false, sceneSettling = false;
    float currentGameTime = 2400.0f;
    Vector3 worldScanC4Pos{}, s_lastWorldC4Pos{NAN,NAN,NAN};
    int worldScanC4Score = 0, worldScanC4OwnerIdx = -1, s_lastWorldC4OwnerIdx = -1;
    bool worldScanC4NoOwner = false, worldScanC4OwnerAlive = false, worldScanC4OwnerNearby = false;
    bool s_lastWorldC4NoOwner = false, s_lastWorldC4OwnerAlive = false, s_lastWorldC4OwnerNearby = false;
    uintptr_t s_lastWorldC4Entity = 0;
    uint64_t worldScanC4PositionUs = 0;
    uint64_t s_lastWorldC4PosUs = 0, s_lastDroppedBombPosUs = 0, s_lastVisibleBombPosUs = 0;
    uint64_t s_lastConfirmedBombStateUs = 0;
    Vector3 s_lastDroppedBombPos{NAN,NAN,NAN}, s_lastVisibleBombPos{NAN,NAN,NAN};
    Vector3 s_lastVisibleBombBoundsMins{}, s_lastVisibleBombBoundsMaxs{};
    bool s_lastVisibleBombBoundsValid = false;
    esp::BombState s_lastConfirmedBombState;
    uintptr_t pawns[64] = {};
    uint32_t pawnHandles[64] = {};
    uint16_t weaponIds[64] = {};
    uint8_t defusingFlags[64] = {};
    bool inventoryHasBombBySlot[64] = {};
    static constexpr uint16_t kWeaponC4Id = 49;
    struct { bool Enabled(uint32_t) const { return false; } } narrowDebug;
    uint32_t rawFlags = 0;
    uint64_t dropGate = 0;
    int defuserSlot = -1;
    static bool isValidEntityHandle(uint32_t value) { return value != 0 && value != UINT32_MAX; }
    static bool isDroppedC4WeakPositionPlausible(const Vector3& value) { return IsFiniteVec(value); }
    static bool isValidBombBounds(const Vector3& lo, const Vector3& hi) {
        return IsFiniteVec(lo) && IsFiniteVec(hi) && lo.x < hi.x && lo.y < hi.y && lo.z < hi.z;
    }
    template<class... T> static void DmaLogPrintf(const char*, T...) {}
    void SetDropped(bool rules = true) {
        bombDroppedByRules = rules;
        mem.Set(0x400110, UINT32_MAX);
        mem.Set(0x400130, uint8_t{1});
        mem.Set(0x500080, Vector3{150,210,2});
    }
    void SetPlanted() {
        bombDroppedByRules = false;
        bombPlantedByRules = true;
        plantedC4Entity = 0x600000;
        mem.Set(0x600100, uintptr_t{0x700000});
        for (uintptr_t offset = 0x200; offset <= 0x240; offset += 0x10)
            mem.Set(0x600000 + offset, uint8_t{0});
        mem.Set(0x600200, uint8_t{1});
        mem.Set(0x600250, UINT32_MAX);
        mem.Set(0x600260, currentGameTime + 40.0f);
        mem.Set(0x600270, 40.0f);
        mem.Set(0x600280, 0.0f);
        mem.Set(0x600290, 0.0f);
        mem.Set(0x700080, Vector3{300,400,5});
    }
    void RunPipeline(uint64_t deltaUs = 40000) {
        nowUs += deltaUs;
        currentGameTime += static_cast<float>(deltaUs) / 1000000.0f;
        weaponC4OwnerPlayerIndex = -1;
        bombSceneNode = weaponC4SceneNode = 0;
        weaponC4OwnerHandle = weaponC4DropTick = bombDefuserHandle = 0;
        weaponC4CanBePickedUp = bombTicking = bombBeingDefused = 0;
        bombHasExploded = bombDefused = bombActivated = 0;
        bombBlowTime = bombTimerLength = bombDefuseEndTime = bombDefuseLength = 0;
        weaponC4CanBePickedUpKnown = weaponC4PosValid = false;
        weaponC4RecentDropTickEdge = weaponC4RecentOwnerAttach = weaponC4DetachedCurrent = false;
        weaponC4WorldPos = bombWorldPos = {NAN,NAN,NAN};
        weaponC4Velocity = {};
        std::fill(std::begin(bombCarrierBySlot), std::end(bombCarrierBySlot), false);
        namespace g = engine_read_replay::g;
        using esp::BombResolveResult;
        using esp::BombResolveKind;
        using esp::IsDroppedBombResolveKind;
        using enum esp::BombResolveSourceFlags;
        #include "../../../src/Features/ESP/DataReader/bomb_parts/bomb_entity_acquisition.inl"
        #include "../../../src/Features/ESP/DataReader/bomb_parts/bomb_owner_signals.inl"
        #include "../../../src/Features/ESP/DataReader/bomb_parts/bomb_state_resolve.inl"
        #include "../../../src/Features/ESP/DataReader/commit_bomb.inl"
        rawFlags = bombRawDebugFlags;
        dropGate = bombDropPublicationDebug;
        defuserSlot = bombDefuserSlotDebug;
    }
};

void TestBombPublicationContinuity()
{
    BombPublicationReplay moving;
    moving.SetDropped();
    moving.worldScanFoundC4 = true;
    moving.worldScanC4Entity = moving.weaponC4Entity;
    moving.worldScanC4NoOwner = true;
    moving.worldScanC4Score = 255;
    moving.worldScanC4Pos = {150,210,2};
    moving.RunPipeline();
    CHECK(moving.s_bombState.position.x == 150);
    // Matching world + weapon scan preserves WeaponEntity provenance so
    // confirmation advances immediately and survives a 120 ms gap between
    // world scans without evicting to a fallback entity or losing position.
    CHECK((moving.s_bombState.sourceFlags &
           (esp::BombResolveSourceWorldC4 | esp::BombResolveSourceWeaponEntity)) ==
          (esp::BombResolveSourceWorldC4 | esp::BombResolveSourceWeaponEntity));
    CHECK(((moving.dropGate >> 8) & 0xFFu) == 1u);
    const uintptr_t liveDroppedEntity = moving.weaponC4Entity;
    for (int sample = 1; sample <= 6; ++sample) {
        moving.worldScanFoundC4 = false;
        // Simulate a stale/different dwWeaponC4 root candidate during the
        // 120 ms interval between steady-state world scans.
        moving.weaponC4Entity = liveDroppedEntity + 0x10000;
        moving.mem.Set(0x500080, Vector3{150.0f + 4.0f * sample,210,2});
        moving.RunPipeline(20000);
        CHECK(moving.s_mergedWeaponEntity == liveDroppedEntity);
        CHECK(moving.s_bombState.dropped && IsFiniteVec(moving.s_bombState.position));
        if (sample >= 2) {
            CHECK(moving.s_bombState.position.x == 150.0f + 4.0f * sample);
            CHECK(moving.s_bombState.positionSampleTimeUs == moving.nowUs);
        }
    }
    BombPublicationReplay worldOnly;
    worldOnly.SetDropped();
    worldOnly.mem.memory.clear();
    worldOnly.worldScanFoundC4 = true;
    worldOnly.worldScanC4Entity = 0x900000;
    worldOnly.worldScanC4NoOwner = true;
    worldOnly.worldScanC4Score = 255;
    worldOnly.worldScanC4Pos = {220,330,4};
    worldOnly.worldScanC4PositionUs = worldOnly.nowUs;
    worldOnly.RunPipeline();
    CHECK(worldOnly.s_bombState.position.x == 220);
    CHECK(worldOnly.s_bombState.positionSampleTimeUs == worldOnly.worldScanC4PositionUs);
    const uint64_t worldSample = worldOnly.worldScanC4PositionUs;
    worldOnly.RunPipeline();
    CHECK(worldOnly.s_bombState.positionSampleTimeUs == worldSample);
    CHECK(worldOnly.s_lastWorldC4PosUs == worldSample);
    worldOnly.RunPipeline(3000000);
    CHECK(!IsFiniteVec(worldOnly.s_bombState.position));
    worldOnly.worldScanC4PositionUs = worldOnly.nowUs;
    worldOnly.worldScanC4Pos = {250,330,4};
    worldOnly.RunPipeline();
    CHECK(worldOnly.s_bombState.position.x == 250);
    for (const uint64_t start : {2400000000ULL, 4294967296ULL, 86400000000ULL}) {
        BombPublicationReplay dropped;
        dropped.nowUs = start;
        dropped.SetDropped();
        for (int sample = 0; sample < 3; ++sample)
            dropped.RunPipeline();
        CHECK(dropped.s_bombState.dropped && dropped.s_bombState.position.x == 150);
        const uint64_t readUs = dropped.s_bombState.positionSampleTimeUs;
        dropped.mem.shortAddress = 0x400110;
        dropped.mem.failedBatchesRemaining = 1;
        dropped.RunPipeline(200000);
        CHECK(dropped.s_bombState.dropped && dropped.s_bombState.position.x == 150);
        CHECK(dropped.s_bombState.positionSampleTimeUs == readUs);
        dropped.RunPipeline(3000000);
        CHECK(!IsFiniteVec(dropped.s_bombState.position));
        dropped.mem.shortAddress = 0;
        for (int sample = 0; sample < 3; ++sample)
            dropped.RunPipeline();
        CHECK(dropped.s_bombState.dropped && dropped.s_bombState.position.x == 150);
        dropped.bombDroppedByRules = false;
        dropped.mem.Set(0x400110, uint32_t{65});
        dropped.mem.Set(0x400130, uint8_t{0});
        dropped.RunPipeline();
        CHECK(!dropped.s_bombState.planted && !dropped.s_bombState.dropped);
        CHECK(!IsFiniteVec(dropped.s_bombState.position));
        CHECK(dropped.s_lastVisibleBombPosUs == 0 && dropped.s_lastConfirmedBombStateUs == 0);
        dropped.s_engineMenu = true;
        dropped.s_engineInGame = false;
        dropped.RunPipeline();
        CHECK(!dropped.s_bombState.planted && !dropped.s_bombState.dropped);
        CHECK(!IsFiniteVec(dropped.s_bombState.position));
    }
    BombPublicationReplay transition;
    transition.SetDropped(false);
    for (int sample = 0; sample < 3; ++sample)
        transition.RunPipeline();
    CHECK(transition.s_bombState.dropped && IsFiniteVec(transition.s_bombState.position));
    transition.bombPlantedByRules = true;
    transition.RunPipeline();
    CHECK(transition.s_bombState.planted && !IsFiniteVec(transition.s_bombState.position));
    BombPublicationReplay planted;
    planted.SetPlanted();
    planted.RunPipeline();
    CHECK(planted.s_bombState.planted && planted.s_bombState.ticking);
    CHECK(planted.s_bombState.position.x == 300);
    BombPublicationReplay plantedRootGap;
    plantedRootGap.SetPlanted();
    plantedRootGap.RunPipeline();
    for (int i = 0; i < 10; ++i) {
        plantedRootGap.RunPipeline(20000);
        CHECK(plantedRootGap.s_cachedPlantedRootSeenUs == plantedRootGap.nowUs);
    }
    plantedRootGap.plantedC4Entity = 0;
    plantedRootGap.RunPipeline(60000);
    CHECK(plantedRootGap.s_bombState.planted && plantedRootGap.s_bombState.ticking);
    CHECK(plantedRootGap.s_bombState.position.x == 300);
    CHECK(plantedRootGap.s_cachedPlantedRootSeenUs < plantedRootGap.nowUs);

    BombPublicationReplay oldPlantFlag;
    oldPlantFlag.bombPlantedByRules = true;
    oldPlantFlag.s_bombTerminalAwaitingRulesClear = true;
    oldPlantFlag.RunPipeline();
    CHECK(!oldPlantFlag.s_bombState.planted && !oldPlantFlag.s_bombState.ticking);
    BombPublicationReplay plantedTransform;
    plantedTransform.SetPlanted();
    plantedTransform.mem.shortAddress = 0x700080;
    plantedTransform.mem.Set(0x700010, Vector3{305,406,7});
    plantedTransform.RunPipeline();
    CHECK(plantedTransform.s_bombState.planted && plantedTransform.s_bombState.ticking);
    CHECK(plantedTransform.s_bombState.position.x == 305);
    CHECK(plantedTransform.s_bombState.positionEntity == plantedTransform.plantedC4Entity);
    const auto plantSampleUs = planted.s_bombState.positionSampleTimeUs;
    planted.mem.shortAddress = 0x600260;
    planted.RunPipeline(200000);
    CHECK(planted.s_bombState.planted && planted.s_bombState.position.x == 300);
    CHECK(planted.s_bombState.positionSampleTimeUs == plantSampleUs);
    planted.plantedC4Entity = 0x800000;
    planted.mem.Set(0x800100, uintptr_t{0x900000});
    planted.RunPipeline();
    CHECK(planted.s_bombState.planted && !IsFiniteVec(planted.s_bombState.position));
    CHECK(!planted.s_bombState.ticking && !planted.s_bombState.beingDefused);
    planted.plantedC4Entity = 0;
    planted.RunPipeline();
    CHECK(planted.s_bombState.planted && !IsFiniteVec(planted.s_bombState.position));
    BombPublicationReplay expired;
    expired.SetPlanted();
    expired.RunPipeline();
    expired.mem.shortAddress = 0x600260;
    expired.RunPipeline(3000000);
    CHECK(expired.s_bombState.planted && !IsFiniteVec(expired.s_bombState.position));
    CHECK(!expired.s_bombState.ticking);
    expired.mem.shortAddress = 0;
    expired.RunPipeline();
    CHECK(expired.s_bombState.planted && expired.s_bombState.ticking);
    CHECK(expired.s_bombState.position.x == 300);
    expired.mem.Set(0x600230, uint8_t{1});
    expired.RunPipeline();
    CHECK(!expired.s_bombState.planted && !expired.s_bombState.ticking && !expired.s_bombState.dropped);
    CHECK(esp::data::IsBombPositionIdentityCompatible(0x600000, 0x600000, 1, 1));
    CHECK(esp::data::IsBombPositionIdentityCompatible(0, 0x600000, 1, 1));
    CHECK(!esp::data::IsBombPositionIdentityCompatible(0, 0, 1, 1));
    CHECK(!esp::data::IsBombPositionIdentityCompatible(0x600000, 0x600000, 2, 1));
    CHECK(!esp::data::IsBombPositionIdentityCompatible(0x800000, 0x600000, 1, 1));
}

void TestGameRulesReadIsolation()
{
    constexpr uintptr_t rules = 0xA00000;
    for (const uint64_t start : {2400000000ULL, 4294967296ULL, 86400000000ULL}) {
        CHECK(esp::data::ShouldHoldGameRulesReadGap(true,rules,rules,start,start+100000));
        CHECK(!esp::data::ShouldHoldGameRulesReadGap(true,rules,rules,start,start+100001));
        CHECK(!esp::data::ShouldHoldGameRulesReadGap(true,rules,rules,start,start-1));
        CHECK(!esp::data::ShouldHoldGameRulesReadGap(true,rules+8,rules,start,start));
        CHECK(!esp::data::ShouldHoldGameRulesReadGap(false,rules,rules,start,start));
        CHECK(!esp::data::ShouldHoldGameRulesReadGap(true,0,rules,start,start));
        CHECK(!esp::data::ShouldHoldGameRulesReadGap(true,rules,rules,0,start));
    }
    CHECK(!esp::data::ShouldResetBombRoundCounter(true,0,rules));
    CHECK(!esp::data::ShouldResetBombRoundCounter(true,rules,rules));
    CHECK(esp::data::ShouldResetBombRoundCounter(true,rules+8,rules));
    CHECK(esp::data::ShouldResetBombRoundCounter(false,rules,rules));
    using esp::data::IsBombFieldReadComplete;
    using esp::data::IsGameRulesReadComplete;
    for (const bool executed : {false, true}) {
        for (const bool unrelatedPrepared : {false, true}) {
            for (const uint32_t completedMask : {0u, 1u, 2u, 3u}) {
                dma::ScatterReadTracker<uint32_t, 4, 1> reads;
                uint32_t plantedBytes = UINT32_MAX, droppedBytes = UINT32_MAX;
                uint32_t unrelatedBytes = UINT32_MAX;
                auto* planted = reads.Add(1, &plantedBytes);
                auto* dropped = reads.Add(1, &droppedBytes);
                auto* unrelated = reads.Add(8, &unrelatedBytes);
                CHECK(planted && dropped && unrelated);
                CHECK(plantedBytes == 0 && droppedBytes == 0 && unrelatedBytes == 0);
                if (!planted || !dropped || !unrelated)
                    continue;
                planted->prepared = dropped->prepared = true;
                planted->completed = (completedMask & 1u) != 0;
                dropped->completed = (completedMask & 2u) != 0;
                unrelated->prepared = unrelatedPrepared;
                unrelated->completed = 0;
                reads.Complete(executed);
                const bool fieldsComplete =
                    IsBombFieldReadComplete(true, plantedBytes, sizeof(uint8_t)) &&
                    IsBombFieldReadComplete(true, droppedBytes, sizeof(uint8_t));
                const bool currentSample = IsGameRulesReadComplete(rules, rules, fieldsComplete);
                CHECK(currentSample == (executed && completedMask == 3u));
                CHECK(!IsGameRulesReadComplete(rules, rules + 0x1000, fieldsComplete));
                CHECK(!IsGameRulesReadComplete(0, rules, fieldsComplete));
                CHECK(!IsGameRulesReadComplete(rules, 0, fieldsComplete));
                CHECK(unrelatedBytes == 0);
                if (currentSample) {
                    BombPublicationReplay bomb;
                    bomb.SetPlanted();
                    bomb.bombPlantedByRules = currentSample;
                    bomb.RunPipeline();
                    CHECK(bomb.s_bombState.planted && bomb.s_bombState.ticking);
                    CHECK(bomb.s_bombState.position.x == 300);
                }
                reads.Reset();
            }
        }
    }
}

void TestBombReadContinuityAndFrameHistory()
{
    BombOwnerReplay owner;
    owner.bombDroppedByRules = true;
    owner.weaponC4DetachedCurrent = true;
    owner.RunOwner();
    CHECK(!owner.selected && !owner.carried && owner.weaponC4DetachedCurrent);
    CHECK(owner.s_cachedBombCarryOwnerUs == 0);
    owner.freshInventoryC4CarrierEvidence = true;
    owner.s_freshInventoryC4CarrierSlot = 0;
    owner.s_freshInventoryC4Entity = 0x410000;
    owner.RunOwner();
    CHECK(!owner.selected && !owner.carried && owner.weaponC4DetachedCurrent);
    owner.weaponC4DetachedCurrent = false;
    owner.bombDroppedByRules = false;
    owner.freshInventoryC4CarrierEvidence = false;
    owner.activeC4CarryBySlot[0] = true;
    owner.RunOwner();
    CHECK(owner.selected && owner.carried);
    owner.nowUs += 900000;
    owner.metadataFresh = false;
    owner.activeC4CarryBySlot[0] = owner.bombCarrierBySlot[0] = false;
    owner.RunOwner();
    CHECK(owner.weaponC4OwnerPlayerIndex == -1 && !owner.carried);
    CHECK(owner.s_cachedBombCarryOwnerUs == 0);
    for (const uint64_t start : {2400000000ULL, 4294967296ULL, 86400000000ULL}) {
        BombAcquisitionReplay bomb;
        bomb.nowUs = start;
        bomb.Run();
        CHECK(bomb.metadataFresh && bomb.positionFresh && bomb.weaponC4OwnerHandle == 65);
        bomb.nowUs += 40000;
        bomb.mem.shortAddress = 0x400140;
        bomb.mem.failedBatchesRemaining = 1;
        bomb.mem.Set(0x400110, uint32_t{0xFFFFFFFFu});
        bomb.mem.Set(0x400120, uint32_t{2});
        bomb.mem.Set(0x400130, uint8_t{1});
        bomb.mem.Set(0x500080, Vector3{150,210,2});
        bomb.Run();
        CHECK(bomb.metadataFresh && bomb.positionFresh);
        CHECK(bomb.s_cachedWeaponDynamicUs == bomb.nowUs);
        CHECK(bomb.weaponC4OwnerHandle == 0xFFFFFFFFu && bomb.weaponC4DetachedCurrent);
        CHECK(bomb.weaponC4WorldPos.x == 150 && bomb.weaponC4Velocity.x == 0);
        const auto lastMetadata = bomb.s_cachedWeaponDynamicUs;
        bomb.mem.shortAddress = 0x400110;
        bomb.nowUs += 140000;
        bomb.Run();
        CHECK(!bomb.metadataFresh && bomb.s_cachedWeaponDynamicUs == lastMetadata);
        CHECK(!bomb.positionFresh && !bomb.weaponC4DetachedCurrent);
        bomb.mem.shortAddress = 0;
        bomb.mem.failedBatchesRemaining = 1;
        bomb.nowUs += 40000;
        bomb.Run();
        CHECK(bomb.metadataFresh && bomb.positionFresh);

        const esp::data::BombCarrySample carry{0x100000, 65, 0x400000, start};
        CHECK(carry.IsCurrent(0x100000, 65, start + 125000));
        CHECK(!carry.IsCurrent(0x100000, 65, start + 125001));
        CHECK(!carry.IsCurrent(0x110000, 65, start));
        CHECK(!carry.IsCurrent(0x100000, 65 + 32768, start));
        CHECK(!carry.IsCurrent(0x100000, 65, start - 1));
        CHECK(!esp::data::IsBombInventorySamplePastDropEdge(true, start + 1, carry.readUs));
    }
    BombAcquisitionReplay planted;
    planted.bombPlantedByRules = true;
    planted.plantedC4Entity = 0x600000;
    planted.mem.Set(0x600100, uintptr_t{0x700000});
    for (uintptr_t offset = 0x200; offset <= 0x240; offset += 0x10)
        planted.mem.Set(0x600000 + offset, uint8_t{0});
    planted.mem.Set(0x600200, uint8_t{1});
    planted.mem.Set(0x600250, uint32_t{0xFFFFFFFFu});
    planted.mem.Set(0x600260, 120.0f);
    planted.mem.Set(0x600270, 40.0f);
    planted.mem.Set(0x600280, 0.0f);
    planted.mem.Set(0x600290, 0.0f);
    planted.mem.Set(0x700080, Vector3{300,400,5});
    planted.mem.failedBatchesRemaining = 2;
    planted.Run();
    CHECK(planted.plantedFresh && planted.bombWorldPos.x == 300);
    CHECK(planted.s_cachedPlantedPosEntity == 0x600000 && planted.s_cachedPlantedWorldPos.y == 400);
    overlay::FrameHistory frames;
    frames.Record({1000000, 1641750, 100, 1640000, 600, 200, 800}, false);
    CHECK(frames.worst.syncUs == 1640000 && frames.worst.unaccountedUs == 50);
    frames.Record({2000000, 4000, 10, 20, 500, 100, 3370}, false);
    CHECK(frames.worst.frameUs == 1641750 && frames.slowFrames == 1);
    frames.Record({3000000, 100500, 20, 30, 200, 100, 100000}, true);
    CHECK(frames.pacingTimeouts == 1 && frames.lastSlow.pacingWaitUs == 100000);
    CHECK(frames.slowFrames == 2 && frames.worst.timestampUs == 1000000);
}

void TestAuditRegressions()
{
    using esp::data::DeferredLane;
    for (uint64_t step : {4000u, 12000u, 24000u}) {
        esp::data::DeferredLaneFairness fairness;
        std::array<uint64_t,5> last{};
        std::array<int,5> serviced{};
        const std::array<uint64_t,5> intervals{20000,40000,10000,80000,5000};
        for (uint64_t now = 1000000; now < 25000000; now += step) {
            const auto forced = fairness.Select(now);
            std::array<bool,5> due{};
            for (size_t lane = 0; lane < last.size(); ++lane) {
                due[lane] = now-last[lane] >= intervals[lane];
                if (lane) fairness.Observe(static_cast<DeferredLane>(lane), due[lane], now);
            }
            size_t selected = 5;
            if (forced != DeferredLane::None) selected = static_cast<size_t>(forced);
            else for (size_t lane = 0; lane < due.size(); ++lane)
                if (due[lane]) { selected = lane; break; }
            if (selected < 5 && due[selected]) {
                if (serviced[selected]) CHECK(now-last[selected] <= 500000);
                last[selected] = now;
                ++serviced[selected];
                if (selected) fairness.Served(static_cast<DeferredLane>(selected));
            }
        }
        for (int count : serviced) CHECK(count > 20);
        fairness = {};
        CHECK(fairness.Select(1) == DeferredLane::None);
    }
    using webradar::remote::Settings;
    for (const auto& invalid : {nlohmann::json(nullptr), nlohmann::json("123"),
            nlohmann::json(-1), nlohmann::json(UINT64_MAX), nlohmann::json(1.25), nlohmann::json::array()}) {
        Settings value;
        webradar::remote::ParseSettingsJson({{"WebPort",invalid},{"SshPort",invalid},{"EnableWeb",invalid}},value);
        CHECK(value.webPort == 8080 && value.sshPort == 22 && !value.enabled);
    }
    Settings value;
    webradar::remote::ParseSettingsJson({{"WebPort",65535},{"EnableWeb",true},{"Host","example.test"}},value);
    CHECK(value.enabled && value.webPort == 65535 && value.host == "example.test");
}

void TestLostReleaseAndCircleCancellation(app::input::DeviceKind kind)
{
    using namespace app::input;
    WSADATA data{};
    CHECK(WSAStartup(MAKEWORD(2,2), &data) == 0);
    SOCKET server = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    CHECK(server != INVALID_SOCKET);
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    CHECK(bind(server,reinterpret_cast<sockaddr*>(&address),sizeof(address)) == 0);
    int length = sizeof(address);
    CHECK(getsockname(server,reinterpret_cast<sockaddr*>(&address),&length) == 0);
    u_long nonblocking = 1;
    ioctlsocket(server,FIONBIO,&nonblocking);
    std::atomic<bool> running{true}, down{false}, pauseFirstMove{false}, movePaused{false};
    std::atomic<int> ups{0}, downs{0}, moves{0};
    std::jthread simulation([&] {
        while (running) {
            std::array<char,1024> bytes{};
            sockaddr_in sender{};
            int senderLength = sizeof(sender);
            const int count = recvfrom(server,bytes.data(),static_cast<int>(bytes.size()),0,
                reinterpret_cast<sockaddr*>(&sender),&senderLength);
            if (count >= 16) {
                uint32_t command = 0;
                std::memcpy(&command,bytes.data()+12,4);
                if (command == 0x9823AE8Du && count >= 20) {
                    int32_t buttons = 0;
                    std::memcpy(&buttons,bytes.data()+16,4);
                    if (buttons & 1) { ++downs; down = true; }
                    else if (++ups == 1) continue;
                    else down = false;
                }
                if (command == 0xAEDE7345u) {
                    ++moves;
                    if (pauseFirstMove.exchange(false)) {
                        movePaused = true;
                        while (running && movePaused) std::this_thread::sleep_for(std::chrono::milliseconds(1));
                    }
                }
                sendto(server,bytes.data(),16,0,reinterpret_cast<sockaddr*>(&sender),senderLength);
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    });
    const auto wait = [&](auto predicate) {
        const auto until = std::chrono::steady_clock::now()+std::chrono::seconds(4);
        while (!predicate() && std::chrono::steady_clock::now()<until)
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        CHECK(predicate());
    };
    SetSelectedDevice(kind);
    SetKmBoxNetConfig({"127.0.0.1",ntohs(address.sin_port),"A1B2C3D4"});
    CHECK(RequestConnectAndTest());
    wait([] { return GetDeviceStatus().state == ConnectionState::Connected; });
    CHECK(TryRequestLeftClick(18,0) == ClickRequestResult::Unavailable);
    CHECK(RequestLeftClick(18));
    wait([&] { return ups >= 1; });
    CHECK(down && GetLeftClickStatus().outputDown);
    wait([&] { return ups >= 2 && !GetLeftClickStatus().active; });
    CHECK(!down && downs == 1 && !GetLeftClickStatus().outputDown);
    CHECK(RequestDisconnect());
    wait([] { return GetDeviceStatus().state == ConnectionState::Disconnected; });
    pauseFirstMove = true;
    CHECK(RequestConnectAndTest());
    wait([&] { return movePaused.load(); });
    const int before = moves;
    SetSelectedDevice(DeviceKind::None);
    movePaused = false;
    wait([] { return GetDeviceStatus().state == ConnectionState::Disconnected; });
    std::this_thread::sleep_for(std::chrono::milliseconds(60));
    CHECK(moves == before);
    running = false;
    simulation.join();
    closesocket(server);
    WSACleanup();
}
