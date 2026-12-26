#include "Features/ESP/DataReader/intervals.h"
#include "Features/ESP/DataReader/deferred_lane_policy.h"
#include "Features/ESP/DataReader/view_offset_sample.h"
#include "Features/ESP/DataReader/checked_scatter_batch.h"
#include "Features/ESP/DataReader/recoil_sample.h"

// Large per-tick arrays live in thread-local scratch storage. The remaining
// analyzer estimate is small relative to the configured 8 MiB stack reserve.
#pragma warning(suppress: 6262)
bool esp::PlayerDataReader::UpdateData()
{
    static thread_local esp::data::BonePoseAnchor bonePoseAnchors[64] = {};
    if (s_dmaAdminPauseActive.load(std::memory_order_acquire))
        return false;

    std::shared_lock<std::shared_timed_mutex> dmaSessionLock(s_dmaLifecycleMutex);
    if (s_dmaAdminPauseActive.load(std::memory_order_acquire))
        return false;

    static thread_local esp::data::WorldReadReservation worldReadReservation;
    static thread_local uint64_t s_lastPrimaryKeyboardPollUs = 0;
    const uint64_t prePollNowUs = TickNowUs();
    const bool reservedWorldLane = worldReadReservation.Consume(
        s_sceneResetSerial.load(std::memory_order_relaxed), prePollNowUs);
    const bool primaryKeyboardDue =
        s_lastPrimaryKeyboardPollUs == 0u ||
        prePollNowUs < s_lastPrimaryKeyboardPollUs ||
        (prePollNowUs - s_lastPrimaryKeyboardPollUs) >= 8000u;
    const bool primaryKeyboardOverdue =
        s_lastPrimaryKeyboardPollUs != 0u &&
        prePollNowUs >= s_lastPrimaryKeyboardPollUs &&
        (prePollNowUs - s_lastPrimaryKeyboardPollUs) >= 16000u;
    if (primaryKeyboardDue && (!reservedWorldLane || primaryKeyboardOverdue)) {
        s_lastPrimaryKeyboardPollUs = prePollNowUs;
        (void)app::input::PollPrimaryKeyboard();
    }

    struct ReaderHandlesExceptionGuard {
        int uncaughtAtEntry = std::uncaught_exceptions();

        ~ReaderHandlesExceptionGuard()
        {
            if (std::uncaught_exceptions() > uncaughtAtEntry)
                CloseReaderScatterHandles(mem);
        }
    } readerHandlesExceptionGuard;

    struct ScopedDirectReadWarningSuppression {
        Memory& memory;

        explicit ScopedDirectReadWarningSuppression(Memory& memRef) : memory(memRef)
        {
            memory.SetDirectReadWarningSuppressed(true);
        }

        ~ScopedDirectReadWarningSuppression()
        {
            memory.SetDirectReadWarningSuppressed(false);
        }
    } directReadWarningScope(mem);

    struct ScopedScatterHandleCloser {
        Memory& memory;
        VMMDLL_SCATTER_HANDLE& scatterHandle;
        bool closeOnExit = true;

        ScopedScatterHandleCloser(Memory& memRef, VMMDLL_SCATTER_HANDLE& handleRef)
            : memory(memRef), scatterHandle(handleRef)
        {
        }

        ~ScopedScatterHandleCloser()
        {
            if (closeOnExit)
                Close();
        }

        void Close()
        {
            if (scatterHandle) {
                CloseTrackedScatterHandle(memory, scatterHandle);
                scatterHandle = nullptr;
            }
        }

        void KeepOpen()
        {
            closeOnExit = false;
        }
    };

    static thread_local DataSettingsSnapshot settingsSnapshot;
    static thread_local bool settingsSnapshotInitialized = false;
    bool settingsSnapshotRead =
        TryReadDataSettingsSnapshot(settingsSnapshot);
    if (!settingsSnapshotRead && !settingsSnapshotInitialized) {
        PublishDataSettingsSnapshot();
        settingsSnapshotRead =
            TryReadDataSettingsSnapshot(settingsSnapshot);
    }
    if (settingsSnapshotRead)
        settingsSnapshotInitialized = true;
    else
        s_settingsSnapshotReuseCount.fetch_add(1, std::memory_order_relaxed);

    const bool wantsEspSkeleton =
        settingsSnapshot.espSkeleton || settingsSnapshot.targetNeedsBones;
    const bool wantsEspShowTeammates = settingsSnapshot.espShowTeammates;
    const bool wantsEspWeaponIconNoKnife = settingsSnapshot.espWeaponIconNoKnife;
    const bool wantsEspBombInfo = settingsSnapshot.espBombInfo;
    const bool wantsRadarShowBomb = settingsSnapshot.radarShowBomb;
    const bool wantsEspWeapon = settingsSnapshot.espWeapon;
    const bool wantsEspWeaponAmmo = settingsSnapshot.espWeaponAmmo;
    const bool wantsEspName = settingsSnapshot.espName;
    const bool wantsRadarSpectatorList = settingsSnapshot.radarSpectatorList;
    const bool wantsEspFlags = settingsSnapshot.espFlags;
    const bool wantsEspFlagMoney = settingsSnapshot.espFlagMoney;
    const bool wantsEspFlagScoped = settingsSnapshot.espFlagScoped;
    const bool wantsEspFlagDefusing = settingsSnapshot.espFlagDefusing;
    const bool wantsEspFlagBlind = settingsSnapshot.espFlagBlind;
    const bool wantsEspFlagKit = settingsSnapshot.espFlagKit;
    const bool wantsRadarEnabled = settingsSnapshot.radarEnabled;
    const bool wantsRadarShowAngles = settingsSnapshot.radarShowAngles;
    const bool wantsPlayerVisibility =
        settingsSnapshot.espVisibilityColoring ||
        settingsSnapshot.targetNeedsVisibility;
    const bool wantsTargetRecoil = settingsSnapshot.targetNeedsRecoil;
    const bool wantsTargetVelocity = settingsSnapshot.targetNeedsVelocity;
    const bool wantsTargetWeaponState =
        settingsSnapshot.targetNeedsWeaponState;
    const bool wantsGrenadeHelperWeaponState = settingsSnapshot.grenadeHelperNeedsWeaponState;
    s_visibilityEnabled.store(wantsPlayerVisibility, std::memory_order_relaxed);
    const bool wantsWebRadarEnabled = settingsSnapshot.webRadarEnabled;
    const bool wantsWebRadarRemoteEnabled = settingsSnapshot.webRadarRemoteEnabled;
    const auto& espItemEnabledMaskSnapshot = settingsSnapshot.espItemEnabledMask;
    const bool wantsEspItem = settingsSnapshot.espItem;
    const bool wantsEspWorld = settingsSnapshot.espWorld;
    const bool wantsEspWorldProjectiles = settingsSnapshot.espWorldProjectiles;

#include "update_parts/update_bootstrap.inl"
#include "update_parts/update_engine_state.inl"

    // Menu/loading entities may remain readable long after leaving the map.
    // The confirmed scene transition publishes a cleared snapshot once. Do not
    // refill it from those entities or run population recovery in an idle scene.
    if (!engineSignonResolved || !engineSignonInGame || engineSignonMenu) {
        s_requiredReadFailureCount = 0;
        s_lastLiveMapNameSeenUs.store(0, std::memory_order_relaxed);
        const auto engineStageUs = TickNowUs() - _stagePipelineStart;
        s_stageEngineUs.store(engineStageUs, std::memory_order_relaxed);
        s_measuredDataCycleStages[0] = engineStageUs;
        s_measuredDataCycleActiveMask = (1u << 0u);
        if (engineSignonResolved)
            MarkDmaReadSuccess();
        else
            MarkDmaReadDegraded();
        return false;
    }

    uintptr_t entityList = 0;
    uintptr_t localPawn = 0;
    uintptr_t localController = 0;
    uintptr_t gameRules = 0;
    uintptr_t globalVars = 0;
    uintptr_t plantedC4Entity = 0;
    uintptr_t weaponC4Entity = 0;
    uintptr_t sensPtr = 0;
    uintptr_t listEntry = 0;
    int highestEntityIndex = 0;
    std::string liveMapKey;
    view_matrix_t viewMatrix = {};
    memcpy(&viewMatrix, &s_viewMatrix, sizeof(viewMatrix));
    Vector3 viewAngles = s_viewAngles;
    dma::ReadPriority::Foreground dmaTickForeground(mem.READ_PRIORITY);
    auto& handle = s_dataScatterHandle;
    if (!handle)
        handle = CreateTrackedScatterHandle(mem);
    if (!handle) {
        MarkDmaReadFailure();
        return false;
    }

    ScopedScatterHandleCloser scatterHandleScope(mem, handle);

    struct ScopedScatterWarningSuppression {
        Memory& memory;

        explicit ScopedScatterWarningSuppression(Memory& memRef) : memory(memRef)
        {
            memory.SetScatterReadWarningSuppressed(true);
        }

        ~ScopedScatterWarningSuppression()
        {
            memory.SetScatterReadWarningSuppressed(false);
        }
    } scatterWarningScope(mem);

    esp::diagnostics::WorldPass worldPass;
    const auto timedService = [&](auto batch) {
        if (!worldPass.sinceUs)
            return mem.ExecuteReadScatter(batch);
        uint64_t libraryUs = 0;
        const auto begin = TickNowUs();
        const auto result = mem.ExecuteReadScatter(batch, &libraryUs);
        worldPass.Service(TickNowUs() - begin, libraryUs);
        return result;
    };
    auto executeOptionalScatterRead = [&]() -> bool {
        return timedService(handle);
    };

    auto logUpdateDataIssue = [&](const char* stage, const char* reason) {
        const auto curStatus = static_cast<esp::GameStatus>(s_gameStatus.load(std::memory_order_relaxed));
        static uint32_t s_detailCount = 0;
        if (!esp::diagnostics::ShouldEmitUpdateIssue(
                reason,
                curStatus == esp::GameStatus::Ok,
                s_detailCount)) {
            return;
        }

        const std::string_view stageSv = stage ? stage : "unknown";
        const char* stageLabel = "unknown";
        if (stageSv == "engine_signon") stageLabel = "engine network client sign-on state";
        else if (stageSv == "scatter_1") stageLabel = "base pointers (entityList/localPawn/view/sensitivity)";
        else if (stageSv == "scatter_2") stageLabel = "local state (team/pos/listEntry/gameRules/globalVars)";
        else if (stageSv == "scatter_3") stageLabel = "planted C4 state";
        else if (stageSv == "scatter_4") stageLabel = "planted C4 world position";
        else if (stageSv == "scatter_5") stageLabel = "controller array";
        else if (stageSv == "scatter_6") stageLabel = "controller data (pawn/name/ping/moneyService)";
        else if (stageSv == "scatter_7") stageLabel = "money service account";
        else if (stageSv == "scatter_8") stageLabel = "pawn entries";
        else if (stageSv == "scatter_9") stageLabel = "pawn pointers";
        else if (stageSv == "scatter_10" || stageSv == "scatter_10_core") stageLabel = "player state batch";
        else if (stageSv == "scatter_11") stageLabel = "defuser flags";
        else if (stageSv == "scatter_11_spotted") stageLabel = "spotted state flags";
        else if (stageSv == "scatter_12") stageLabel = "active weapon handles";
        else if (stageSv == "scatter_12_inv") stageLabel = "inventory weapon handles";
        else if (stageSv == "scatter_13") stageLabel = "active weapon entries";
        else if (stageSv == "scatter_14") stageLabel = "active weapon entities";
        else if (stageSv == "scatter_15") stageLabel = "weapon id/ammo";
        else if (stageSv == "scatter_16") stageLabel = "bone array pointers";
        else if (stageSv == "scatter_17") stageLabel = "bone positions";
        else if (stageSv == "scatter_18") stageLabel = "world blocks";
        else if (stageSv == "scatter_19") stageLabel = "world entity pointers";
        else if (stageSv == "scatter_20") stageLabel = "world entity details";
        else if (stageSv == "scatter_21") stageLabel = "world entity positions";
        else if (stageSv == "scatter_bomb_1") stageLabel = "bomb scan blocks";
        else if (stageSv == "scatter_bomb_2") stageLabel = "bomb scan entity pointers";
        else if (stageSv == "scatter_bomb_3") stageLabel = "bomb scan entity details";
        else if (stageSv == "scatter_bomb_4") stageLabel = "bomb scan entity positions";
        else if (stageSv == "base_ptrs") stageLabel = "required base pointers";
        else if (stageSv == "entity_list_entry") stageLabel = "entity list entry";

        DmaLogPrintf(
            "[WARN] UpdateData stage=%s (%s) reason=%s",
            stage ? stage : "unknown",
            stageLabel,
            reason ? reason : "unknown");

        if (stageSv == "scatter_1" || stageSv == "base_ptrs") {
            DmaLogPrintf(
                "[WARN] UpdateData details: ptrs client=0x%llX entityList=0x%llX localPawn=0x%llX",
                static_cast<unsigned long long>(g::clientBase),
                static_cast<unsigned long long>(entityList),
                static_cast<unsigned long long>(localPawn));
        } else if (stageSv == "scatter_10" || stageSv == "scatter_10_core") {
            DmaLogPrintf(
                "[WARN] UpdateData details: player-batch listEntry=0x%llX localPawn=0x%llX",
                static_cast<unsigned long long>(listEntry),
                static_cast<unsigned long long>(localPawn));
        } else if (stageSv == "scatter_13" || stageSv == "scatter_12" || stageSv == "scatter_14") {
            DmaLogPrintf(
                "[WARN] UpdateData details: weapon-chain entityList=0x%llX listEntry=0x%llX",
                static_cast<unsigned long long>(entityList),
                static_cast<unsigned long long>(listEntry));
        }
    };

    auto failRequiredRead = [&](const char* stage, const char* reason) -> bool {
        ++s_requiredReadFailureCount;
        scatterHandleScope.Close();

        if (s_requiredReadFailureCount >= RECOVERY_FAILURE_THRESHOLD) {
            const auto reset = esp::recovery::EvaluateResetPolicy(
                esp::recovery::ResetTrigger::RequiredReadsPersistent);
            ResetRuntimeStateHard(reset.reason, reset.publishClearedSnapshot);
            g::clientBase = 0;
            g::engine2Base = 0;
            logUpdateDataIssue(stage, reason);
            RequestDmaRecovery("required_reads_persistent");
            MarkDmaReadFailure();
            return true;
        }

        MarkDmaReadDegraded();
        return true;
    };
    auto failScatter = [&](const char* stage) -> bool {
        return failRequiredRead(stage, "scatter_read_failed");
    };

    auto failMissing = [&](const char* stage, const char* what) -> bool {
        return failRequiredRead(stage, what);
    };

    const esp::diagnostics::NarrowDebugOptions narrowDebug;

#include "update_parts/update_scheduler_state.inl"

    const uint64_t _stageEngineEnd = TickNowUs();
#include "base_reads.inl"
    {
        static bool s_entityShapeLiveConfirmed = false;
        static uint32_t s_entityShapeLiveStreak = 0;
        static uint64_t s_entityShapeLiveSinceUs = 0;
        static uint64_t s_lastEntityShapeTransitionUs = 0;
        static uint64_t s_entityShapeSessionGeneration = 0;
        const uint64_t shapeNowUs = TickNowUs();
        const uint64_t shapeSessionGeneration =
            s_dmaSessionGeneration.load(std::memory_order_relaxed);
        if (s_entityShapeSessionGeneration != shapeSessionGeneration) {
            s_entityShapeSessionGeneration = shapeSessionGeneration;
            s_entityShapeLiveConfirmed = false;
            s_entityShapeLiveStreak = 0;
            s_entityShapeLiveSinceUs = 0;
            s_lastEntityShapeTransitionUs = 0;
        }
        const bool definitelyMenuByEngine =
            s_engineStatusResolved.load(std::memory_order_relaxed) &&
            s_engineMenu.load(std::memory_order_relaxed) &&
            !s_engineInGame.load(std::memory_order_relaxed);
        const bool entityShapeLive =
            esp::data::IsEntityShapeLive(
                definitelyMenuByEngine,
                g::clientBase != 0,
                g::engine2Base != 0,
                entityList != 0,
                listEntry != 0,
                playerSlotScanLimit,
                highestEntityIndex);
        if (entityShapeLive) {
            if (s_entityShapeLiveSinceUs == 0)
                s_entityShapeLiveSinceUs = shapeNowUs;
            if (s_entityShapeLiveStreak < 0xFFFFFFFFu)
                ++s_entityShapeLiveStreak;
        } else {
            s_entityShapeLiveStreak = 0;
            s_entityShapeLiveSinceUs = 0;
            s_entityShapeLiveConfirmed = false;
        }

        if (esp::data::ShouldTransitionOnEntityShapeLive(
                s_entityShapeLiveStreak,
                s_entityShapeLiveSinceUs,
                s_entityShapeLiveConfirmed,
                s_lastEntityShapeTransitionUs,
                shapeNowUs)) {
            s_entityShapeLiveConfirmed = true;
            s_lastEntityShapeTransitionUs = shapeNowUs;
            const bool engineAlreadyLive = esp::data::IsConfirmedLiveEngineState(
                s_engineStatusResolved.load(std::memory_order_relaxed),
                s_engineInGame.load(std::memory_order_relaxed),
                s_engineMenu.load(std::memory_order_relaxed),
                s_engineSignOnState.load(std::memory_order_relaxed),
                s_engineMaxClients.load(std::memory_order_relaxed));
            if (!engineAlreadyLive) {
                BumpSceneReset(shapeNowUs);
                SetSceneWarmupState(esp::SceneWarmupState::HierarchyWarming, shapeNowUs);
                RecordDmaEvent({
                    .action = "rewarm",
                    .reason = "entity_shape_match_enter"
                });
            }
        }
    }
    const uint64_t _stageBaseEnd = TickNowUs();
#include "player_reads.inl"
    const uint64_t _stagePlayerEnd = TickNowUs();
    const SharedLocalIdentitySlotData sharedLocalIdentitySlots{
        .names = names,
        .healths = healths,
        .lifeStates = lifeStates,
        .armors = armors,
        .moneys = moneys,
        .hasDefuserFlags = hasDefuserFlags
    };
    auto applyLiveLocalPawnCoreIdentity = [&](SharedLocalIdentity& identity) {
        if (!localPawnCoreLiveResolved)
            return;
        identity.isDead = localPawnHealth <= 0 || localPawnLifeState != 0;
        identity.health = identity.isDead ? 0 : std::clamp(localPawnHealth, 0, 100);
    };
    auto resolveSharedLocalIdentity = [&](
        int localPlayerIndex,
        SharedLocalIdentity& identity) {
        ResolveSharedLocalIdentityFromSlot(
            localPlayerIndex,
            sharedLocalIdentitySlots,
            identity);
        applyLiveLocalPawnCoreIdentity(identity);
    };
{
#include "commit_state.inl"
}
    const uint64_t _stageCommitEnd = TickNowUs();
    if (wantsPlayerVisibility)
        PublishPlayerVisibilityFrame();
    static thread_local uint64_t lastBoneLaneOpportunityUs = 0;
    static thread_local bool prioritizedBonesLastTick = false;
    deferredFairness.Observe(DeferredLane::Bones, wantsEspSkeleton &&
        TickNowUs() - lastBoneLaneOpportunityUs >= esp::intervals::kBoneReadsUs, TickNowUs());
    const bool prioritizeBoneLane = forcedDeferredLane == DeferredLane::Bones ||
        (forcedDeferredLane == DeferredLane::None && esp::data::ShouldPrioritizeBoneLane(
            wantsEspSkeleton, prioritizedBonesLastTick, lastBoneLaneOpportunityUs, TickNowUs()));
    prioritizedBonesLastTick = prioritizeBoneLane;
#include "player_aux_reads.inl"
    const uint64_t _stagePlayerAuxEnd = TickNowUs();
#include "Features/ESP/bone_reader.h"
#include "inventory_reads.inl"
    const uint64_t _stageInvEnd = TickNowUs();
    const uint64_t boneCheckNowUs = TickNowUs();
    const uint64_t elapsedBeforeBonesUs =
        boneCheckNowUs >= _stagePipelineStart ? (boneCheckNowUs - _stagePipelineStart) : 0u;
    const bool allowBoneLane = !reservedWorldLane && (prioritizeBoneLane ||
        (esp::data::ShouldRunBoneLane(
             _playerHierarchyActiveTick || _playerAuxActiveTick, _inventoryActiveTick, _inventoryFullTick) &&
         elapsedBeforeBonesUs <= 2500u));
    {
        esp::BoneReader boneReader;
        // Reader-owned cache, reset by scene/pawn changes inside ReadBones.
        boneReader.ReadBones(
            handle,
            wantsEspSkeleton,
            wantsEspShowTeammates,
            pawns,
            pawnHandles,
            healths,
            lifeStates,
            positions,
            coreReadPlausible,
            teams,
            liveTeamReads,
            playerResolvedSlots,
            playerResolvedSlotCount,
            localTeamLiveResolved,
            localControllerTeam,
            localTeamLikelySwitched,
            allowBoneLane,
            sceneNodes,
            hasBoneData,
            boneSampleTimeUs,
            bonePoseAnchors,
            allBones,
            allHitboxes,
            hitboxCounts,
            hasHitboxData,
            hitboxSampleTimeUs,
            _boneReadsActiveTick
        );
    }
    const uint64_t _stageBoneEnd = TickNowUs();
    if (allowBoneLane) {
        lastBoneLaneOpportunityUs = _stageBoneEnd;
        deferredFairness.Served(DeferredLane::Bones);
    }
    const uint64_t nowUs = TickNowUs();
    static uintptr_t s_worldSeedWeaponC4Entity = 0;
    static Vector3 s_worldSeedWeaponC4WorldPos = { NAN, NAN, NAN };
    static bool s_worldSeedWeaponC4PosValid = false;
    static uint64_t s_worldSeedWeaponC4PosUs = 0;
    static uint64_t s_worldSeedBombEpoch = 0;
    const uint64_t worldSeedBombEpoch = s_bombEpoch.load(std::memory_order_relaxed);
    if (s_worldSeedBombEpoch != worldSeedBombEpoch ||
        bombRoundChangedThisTick ||
        bombPlantedByRules) {
        s_worldSeedBombEpoch = worldSeedBombEpoch;
        s_worldSeedWeaponC4Entity = 0;
        s_worldSeedWeaponC4WorldPos = { NAN, NAN, NAN };
        s_worldSeedWeaponC4PosValid = false;
        s_worldSeedWeaponC4PosUs = 0;
    }
    // world_reads expects the resolved C_C4* entity and position, whereas
    // base_reads populated weaponC4Entity with the raw dwWeaponC4 root pointer.
    const uintptr_t weaponC4RootFromBase = weaponC4Entity;
    const bool worldSeedWeaponPosFresh =
        s_worldSeedWeaponC4Entity != 0 &&
        s_worldSeedWeaponC4PosValid &&
        esp::data::IsBombPositionSampleFresh(
            s_worldSeedWeaponC4PosUs, nowUs, esp::data::kWeaponC4PositionFreshUs);
    weaponC4Entity = s_worldSeedWeaponC4Entity;
    weaponC4PosValid = worldSeedWeaponPosFresh;
    weaponC4WorldPos = worldSeedWeaponPosFresh ? s_worldSeedWeaponC4WorldPos : Vector3{ NAN, NAN, NAN };
    using esp::diagnostics::WorldPhase;
    ULONG64 worldBeginCycles = 0;
#include "world_reads.inl"
    const uint64_t _stageWorldEnd = TickNowUs();
    if (worldPass.sinceUs) {
        worldPass.Step(WorldPhase::Count, _stageWorldEnd);
        worldPass.sinceUs = 0;
        if (worldScanAttempted) {
            ULONG64 endCycles = 0;
            const bool haveCycles = worldBeginCycles && QueryThreadCycleTime(GetCurrentThread(), &endCycles);
            esp::diagnostics::worldTiming.Record(worldPass, heavyWorldScanDue, worldScanCommitted,
                _stageWorldEnd - _stageBoneEnd, haveCycles && endCycles >= worldBeginCycles ? endCycles - worldBeginCycles : 0);
        }
    }
    weaponC4Entity = weaponC4RootFromBase;
    weaponC4PosValid = false;
    weaponC4WorldPos = { NAN, NAN, NAN };
#include "bomb_reads.inl"
    const uint64_t _stageBombEnd = TickNowUs();
    s_worldSeedBombEpoch = s_bombEpoch.load(std::memory_order_relaxed);
    s_worldSeedWeaponC4Entity = (!bombPlantedByRules && weaponC4Entity != 0) ? weaponC4Entity : 0;
    s_worldSeedWeaponC4PosValid =
        !bombPlantedByRules &&
        weaponC4Entity != 0 &&
        weaponC4PosValid &&
        isValidWorldPos(weaponC4WorldPos);
    s_worldSeedWeaponC4WorldPos =
        s_worldSeedWeaponC4PosValid ? weaponC4WorldPos : Vector3{ NAN, NAN, NAN };
    s_worldSeedWeaponC4PosUs =
        s_worldSeedWeaponC4PosValid ? s_cachedWeaponPositionUs : 0;
    uint64_t _stageWeaponTelemetryUs = 0;
    uint64_t _stageHelmetReadsUs = 0;
{
#include "commit_enrichment_state.inl"
}
    const uint64_t _stageEnrichEnd = TickNowUs();
#include "update_parts/update_stage_metrics.inl"
    scatterHandleScope.KeepOpen();
    return true;
}
