#include "Features/ESP/Render/style.h"
#include "Features/World/grenade_helper.h"
#include "app/UI/viewport_draw_scope.h"


void esp::EspRenderer::Draw()
{
    using render::PlayerFrame;
    using render::RecordPlayerFrame;
    static esp::render::BombPositionInterpolator bombInterpolator;
    static std::array<esp::render::HealthTrail,64> healthTrails;
    static std::array<esp::render::DistanceReadout,64> distanceReadouts;
    static thread_local state::SnapshotLease<EntitySnapshot> s_heldLease;
    static thread_local uint64_t s_lastDrawPublishCount =
        (std::numeric_limits<uint64_t>::max)();
    // A background menu camera can still produce a valid projection matrix.
    // Do not project the last gameplay frame through that unrelated camera.
    if (!s_engineStatusResolved.load(std::memory_order_relaxed) ||
        !s_engineInGame.load(std::memory_order_relaxed) ||
        s_engineMenu.load(std::memory_order_relaxed)) {
        s_heldLease.Reset();
        s_lastDrawPublishCount = (std::numeric_limits<uint64_t>::max)();
        bombInterpolator.Reset();
        return RecordPlayerFrame(PlayerFrame::InactiveScene);
    }

    if (!esp::render::HasOverlayDrawDemand(g::espEnabled, g::espWorld, g::espItem,
        g::radarEnabled, g::radarSpectatorList, g::espBombTime, g::grenadeHelperEnabled)) {
        s_heldLease.Reset();
        s_lastDrawPublishCount = (std::numeric_limits<uint64_t>::max)();
        return RecordPlayerFrame(PlayerFrame::Disabled);
    }

    const float screenW = g::gameViewport.width;
    const float screenH = g::gameViewport.height;
    if (screenW <= 0 || screenH <= 0) return RecordPlayerFrame(PlayerFrame::NoViewport);

    const uint64_t publishCount = s_publishCount.load(std::memory_order_acquire);
    if (!s_heldLease || publishCount != s_lastDrawPublishCount) {
        if (auto freshLease = AcquireCurrentSnapshotLease()) {
            s_heldLease = std::move(freshLease);
            s_lastDrawPublishCount = publishCount;
        } else if (!s_heldLease || !state::IsSceneSnapshotFresh(
                       s_heldLease->sceneSerial,
                       s_sceneResetSerial.load(std::memory_order_relaxed),
                       s_heldLease->captureTimeUs,
                       TickNowUs(),
                       state::kPresentationReadGapHoldUs)) {
            s_heldLease.Reset();
            return RecordPlayerFrame(PlayerFrame::NoSnapshot);
        }
    }
    const EntitySnapshot& snap = *s_heldLease;

    PlayerVisibilityFrame visibilityFrame = {};
    const bool hasVisibilityFrame = ReadPlayerVisibilityFrame(visibilityFrame);
    CameraFrame cameraFrame = {};
    const bool hasCameraFrame = ReadCameraFrame(cameraFrame);
    // Sample time after acquiring every frame: a concurrent publication must
    // not make a freshly acquired frame appear to come from the future.
    const uint64_t nowUs = TickNowUs();
    const auto currentScene = s_sceneResetSerial.load(std::memory_order_relaxed);
    if (!state::IsSceneSnapshotFresh(snap.sceneSerial, currentScene, snap.captureTimeUs, nowUs)) {
        bombInterpolator.Reset();
        return RecordPlayerFrame(snap.sceneSerial == currentScene
            ? PlayerFrame::StaleSnapshot : PlayerFrame::SceneChanged);
    }
#include "../Render/spectator_list_overlay.inl"
    const bool applyVisibilityFrame = hasVisibilityFrame &&
        state::ShouldApplyPlayerVisibilityFrame(
            visibilityFrame.sceneSerial,
            snap.sceneSerial,
            visibilityFrame.captureTimeUs,
            snap.captureTimeUs,
            nowUs);

    const esp::PlayerData* players = snap.players;
    const esp::PlayerData* prevPlayers = snap.prevPlayers;
    view_matrix_t viewMatrix = {};
    const int localTeam = snap.localTeam;
    Vector3 localPos = snap.localPos;
    Vector3 prevLocalPos = snap.prevLocalPos;
    Vector3 viewAngles = snap.viewAngles;
    const bool localHasBomb = snap.localHasBomb;
    const Vector3 minimapMins = snap.minimapMins;
    const Vector3 minimapMaxs = snap.minimapMaxs;
    const bool hasMinimapBounds = snap.hasMinimapBounds;
    const WorldMarker* worldMarkers = snap.worldMarkers;
    const int worldMarkerCount = std::clamp(
        snap.worldMarkerCount, 0, static_cast<int>(std::size(snap.worldMarkers)));
    BombState bombState = snap.bombState;
    bombState.position = bombInterpolator.Update(
        bombState.position, bombState.dropped,
        (bombState.sourceFlags & (BombResolveSourceStickyDrop |
            BombResolveSourceStickyState | BombResolveSourcePositionFallback)) == 0u,
        bombState.positionSampleTimeUs, nowUs, snap.sceneSerial,
        bombState.positionGeneration, bombState.positionEntity);
    const uint64_t captureTimeUs = snap.captureTimeUs;
    const uint64_t prevCaptureTimeUs = snap.prevCaptureTimeUs;
    const uint64_t playerCaptureTimeUs =
        snap.playerCoreCaptureTimeUs != 0
            ? snap.playerCoreCaptureTimeUs
            : captureTimeUs;
    const uint64_t prevPlayerCaptureTimeUs =
        snap.prevPlayerCoreCaptureTimeUs != 0
            ? snap.prevPlayerCoreCaptureTimeUs
            : prevCaptureTimeUs;

    bool usingLiveLocalPos = false;
    static view_matrix_t s_lastGoodDrawViewMatrix = {};
    static bool s_lastGoodDrawViewMatrixValid = false;
    static uint64_t s_lastGoodDrawViewMatrixUs = 0;
    static uint64_t s_drawViewCacheSceneSerial = 0;
    if (s_drawViewCacheSceneSerial != snap.sceneSerial) {
        s_drawViewCacheSceneSerial = snap.sceneSerial;
        memset(&s_lastGoodDrawViewMatrix, 0, sizeof(s_lastGoodDrawViewMatrix));
        s_lastGoodDrawViewMatrixValid = false;
        s_lastGoodDrawViewMatrixUs = 0;
    }
    bool projectionRejected = false;
    const auto considerView = [&](const view_matrix_t& matrix, uint64_t updatedUs) {
        if (!render::ShouldUpdateCachedViewMatrix(IsLikelyViewMatrix(matrix), updatedUs,
                s_lastGoodDrawViewMatrixValid, s_lastGoodDrawViewMatrixUs, nowUs))
            return;
        // A partial matrix can pass the nonzero-element count even when the
        // entire X, Y or W row is missing. Never replace a good view with it.
        for (const int row : {0, 1, 3}) {
            if (matrix[row][0] == 0 && matrix[row][1] == 0 &&
                matrix[row][2] == 0 && matrix[row][3] == 0) {
                projectionRejected = true;
                return;
            }
        }
        memcpy(&s_lastGoodDrawViewMatrix, &matrix, sizeof(view_matrix_t));
        s_lastGoodDrawViewMatrixValid = true;
        s_lastGoodDrawViewMatrixUs = updatedUs;
    };
    considerView(snap.viewMatrix, snap.viewMatrixUpdatedAtUs);

    {
        const bool cameraSceneMatches =
            hasCameraFrame &&
            cameraFrame.sceneSerial == snap.sceneSerial;
        const bool liveViewFresh =
            cameraSceneMatches &&
            cameraFrame.viewValid &&
            cameraFrame.viewUpdatedUs > 0 &&
            nowUs >= cameraFrame.viewUpdatedUs &&
            (nowUs - cameraFrame.viewUpdatedUs) <= kLiveCameraFreshnessUs;
        if (liveViewFresh)
            considerView(cameraFrame.viewMatrix, cameraFrame.viewUpdatedUs);
        if (cameraSceneMatches && cameraFrame.viewAnglesValid && IsFiniteVec(cameraFrame.viewAngles) &&
            esp::render::IsFreshTimestamp(cameraFrame.viewAnglesUpdatedUs, nowUs, kLiveCameraFreshnessUs)) {
            viewAngles = cameraFrame.viewAngles;
        }

        const bool liveLocalPosFresh =
            hasCameraFrame && state::ShouldApplyCameraLocalPosition(
                cameraFrame.sceneSerial, snap.sceneSerial,
                cameraFrame.localPosPawn, snap.localPawn,
                cameraFrame.localPosValid, cameraFrame.localPosUpdatedUs,
                nowUs, kLiveCameraFreshnessUs);
        if (liveLocalPosFresh) {
            localPos = cameraFrame.localPos;
            usingLiveLocalPos = true;
        }
    }

    if (projectionRejected)
        render::rejectedProjectionFrames.fetch_add(1, std::memory_order_relaxed);
    s_lastGoodDrawViewMatrixValid = render::ShouldReuseCachedViewMatrix(
        s_lastGoodDrawViewMatrixValid, s_lastGoodDrawViewMatrixUs, nowUs);
    const bool usableViewMatrix = s_lastGoodDrawViewMatrixValid;
    if (usableViewMatrix)
        memcpy(&viewMatrix, &s_lastGoodDrawViewMatrix, sizeof(view_matrix_t));

    ImDrawList* drawList = ImGui::GetBackgroundDrawList();
    if (!drawList)
        return RecordPlayerFrame(PlayerFrame::NoDrawList);

    {
    app::display::ViewportDrawScope viewportScope(*drawList, g::gameViewport);

    const uint64_t nominalIntervalUs = 1000000u / DATA_WORKER_HZ;
    const esp::render::SnapshotTimingResult localSnapshotTiming =
        esp::render::EvaluateSnapshotTiming({
            captureTimeUs,
            prevCaptureTimeUs,
            nowUs,
            nominalIntervalUs,
        });
    const esp::render::SnapshotTimingResult playerSnapshotTiming =
        esp::render::EvaluateSnapshotTiming({
            playerCaptureTimeUs,
            prevPlayerCaptureTimeUs,
            nowUs,
            nominalIntervalUs,
        });
    const float quinticT = playerSnapshotTiming.smoothAlpha;
    const float extrapolationSec = playerSnapshotTiming.extrapolationSec;
    auto lerpVec3 = [&](const Vector3& a, const Vector3& b) -> Vector3 {
        return {
            a.x + (b.x - a.x) * quinticT,
            a.y + (b.y - a.y) * quinticT,
            a.z + (b.z - a.z) * quinticT
        };
    };
    auto lerpLocalVec3 = [&](const Vector3& a, const Vector3& b) -> Vector3 {
        return {
            a.x + (b.x - a.x) * localSnapshotTiming.smoothAlpha,
            a.y + (b.y - a.y) * localSnapshotTiming.smoothAlpha,
            a.z + (b.z - a.z) * localSnapshotTiming.smoothAlpha
        };
    };

    Vector3 renderLocalPos = localPos;
    if (!usingLiveLocalPos && prevCaptureTimeUs > 0 && captureTimeUs > prevCaptureTimeUs)
        renderLocalPos = lerpLocalVec3(prevLocalPos, localPos);

    const float yawRad = viewAngles.y * (std::numbers::pi_v<float> / 180.0f);
    const float yawSin = sinf(yawRad);
    const float yawCos = cosf(yawRad);

    ImU32 boxCol = ColorToImU32(g::espBoxColor);
    ImU32 visibleCol = ColorToImU32(g::espVisibleColor);
    ImU32 hiddenCol = ColorToImU32(g::espHiddenColor);
    ImU32 skelCol = ColorToImU32(g::espSkeletonColor);
    ImU32 snapCol = ColorToImU32(g::espSnaplineColor);
    ImU32 worldCol = ColorToImU32(g::espWorldColor);
    ImU32 bombCol = ColorToImU32(g::espBombColor);
    auto getPlayerBone = [&](const esp::PlayerData& player, int boneId) -> Vector3 {
        const int idx = esp::PlayerStoredBoneIndex(boneId);
        if (idx < 0)
            return {};
        return player.bones[idx];
    };
    auto hasUsableBone = [&](const esp::PlayerData& player, int boneId) -> bool {
        const Vector3 bone = getPlayerBone(player, boneId);
        return IsFiniteVec(bone) &&
               ((player.hasBones && (boneId == esp::PELVIS || boneId == esp::HEAD)) ||
                !(bone.x == 0.0f && bone.y == 0.0f && bone.z == 0.0f));
    };
    auto isPlausibleToeSegment = [&](const Vector3& heel, const Vector3& toe) -> bool {
        if (!IsFiniteVec(heel) || !IsFiniteVec(toe))
            return false;
        const Vector3 delta = toe - heel;
        const float distance = delta.Length();
        return distance >= 1.0f &&
               distance <= 30.0f &&
               std::fabs(delta.z) <= 18.0f;
    };
    auto selectToeBoneId = [&](const esp::PlayerData& player, bool leftSide) -> int {
        const int primary = leftSide
            ? esp::LeftToeBoneForTeam(player.team)
            : esp::RightToeBoneForTeam(player.team);
        const int alternate = leftSide
            ? (primary == esp::FOOT_TOES_L_CT ? esp::FOOT_TOES_L_T : esp::FOOT_TOES_L_CT)
            : (primary == esp::FOOT_TOES_R_CT ? esp::FOOT_TOES_R_T : esp::FOOT_TOES_R_CT);
        if (hasUsableBone(player, primary))
            return primary;
        if (hasUsableBone(player, alternate))
            return alternate;
        return -1;
    };

    std::array<bool,64> snaplineSlots{};
    if (g::espEnabled && g::espSnaplines && usableViewMatrix) {
        std::array<std::pair<float,int>,64> candidates{};
        int count=0;
        const auto& options=g::espSettings.presentation;
        const float maxMeters=std::isfinite(options.snapMaxDistance) ? std::clamp(options.snapMaxDistance,1.0f,500.0f) : 150;
        for (int slot=0;slot<64;++slot) {
            const auto& candidate=players[slot];
            if (!candidate.valid || candidate.health<=0 || !candidate.pawn ||
                candidate.pawn==snap.localPawn || !IsFiniteVec(candidate.position) ||
                (!g::espShowTeammates && candidate.team==localTeam)) continue;
            const float meters=(candidate.position-renderLocalPos).Length()/39.37f;
            if (!std::isfinite(meters) || meters>maxMeters) continue;
            const ScreenPos point=WorldToScreen(candidate.position,viewMatrix,screenW,screenH);
            if (!point.onScreen) continue;
            candidates[count++]={meters,slot};
        }
        std::sort(candidates.begin(),candidates.begin()+count);
        const int limit=options.snapNearest ? 1 : std::clamp(options.snapLimit,1,64);
        for (int index=0;index<std::min(count,limit);++index) snaplineSlots[candidates[index].second]=true;
    }

    if (g::espEnabled && usableViewMatrix) {
        const int firstPlayerVertex = drawList->VtxBuffer.Size;
        auto outcome = PlayerFrame::NoLivePlayers;
        static uint64_t s_lastDrawValidHoldEventUs[64] = {};
        
        
        
        
        static uint64_t s_lastValidAliveUs[64] = {};
        static uintptr_t s_lastValidPawn[64] = {};
        static uint64_t s_playerRenderCacheSceneSerial = 0;
        if (s_playerRenderCacheSceneSerial != snap.sceneSerial) {
            s_playerRenderCacheSceneSerial = snap.sceneSerial;
            memset(s_lastDrawValidHoldEventUs, 0, sizeof(s_lastDrawValidHoldEventUs));
            memset(s_lastValidAliveUs, 0, sizeof(s_lastValidAliveUs));
            memset(s_lastValidPawn, 0, sizeof(s_lastValidPawn));
        }
        
        
        
        
        const auto viewColumns = esp::render::ViewMatrixColumns::FromMatrix(viewMatrix);
        for (int i = 0; i < 64; i++) {
            const esp::PlayerData& current = players[i];
            const esp::PlayerData& prevP = prevPlayers[i];


            const bool currentValid =
                current.valid && current.pawn != 0 && current.health > 0 &&
                isValidWorldPos(current.position);
            
            
            
            if (esp::render::ShouldTrackLastValidAlive(
                    currentValid,
                    IsLocalSnapshotSlot(snap, {
                        .slotIndex = i,
                        .pawn = current.pawn
                    }),
                    current.team)) {
                s_lastValidAliveUs[i] = current.coreUpdatedAtUs;
                s_lastValidPawn[i] = current.pawn;
            }
            const bool prevValidAlive =
                prevP.valid && prevP.pawn != 0 && prevP.health > 0 &&
                isValidWorldPos(prevP.position);
            
            
            
            
            
            
            
            
            
            
            
            
            
            
            const bool slotIdentityMatchesCurrent =
                esp::render::IsSameNonZeroPlayerIdentity(
                    current.pawn,
                    prevP.pawn) && current.pawnHandle == prevP.pawnHandle;
            const bool currentConfirmedDead =
                current.valid &&
                current.pawn != 0 &&
                current.pawn == prevP.pawn &&
                current.health <= 0;
            const bool slotIdentityMatchesCache =
                s_lastValidPawn[i] != 0 &&
                prevP.pawn == s_lastValidPawn[i];
            const bool prevIsLocal = IsLocalSnapshotSlot(snap, {
                .slotIndex = i,
                .pawn = prevP.pawn
            });
            const uint64_t lastValidAge =
                (s_lastValidAliveUs[i] > 0 && nowUs >= s_lastValidAliveUs[i])
                ? nowUs - s_lastValidAliveUs[i]
                : esp::render::kPrevTickFallbackMaxAgeUs + 1;
            const bool prevFallbackAllowed =
                esp::render::ShouldUsePrevTickFallback(
                    prevValidAlive,
                    slotIdentityMatchesCurrent,
                    slotIdentityMatchesCache,
                    currentConfirmedDead,
                    prevIsLocal,
                    lastValidAge);

            esp::PlayerData fallbackBuf;
            const esp::PlayerData* effective = nullptr;
            if (currentValid) {
                effective = &current;
            } else if (prevFallbackAllowed) {
                fallbackBuf = prevP;
                fallbackBuf.staleFrames =
                    esp::render::IncrementFallbackStaleFrames(fallbackBuf.staleFrames);
                effective = &fallbackBuf;
                if (esp::render::ShouldRecordDrawEvent(nowUs, s_lastDrawValidHoldEventUs[i])) {
                    s_lastDrawValidHoldEventUs[i] = nowUs;
                    RecordEspEvent({
                        .type = EspEventType::SnapshotFallback,
                        .slot = static_cast<uint8_t>(i)
                    });
                }
            } else {
                
                
                
                if (esp::render::ShouldClearLastAliveCache(current.pawn, s_lastValidPawn[i])) {
                    s_lastValidAliveUs[i] = 0;
                    s_lastValidPawn[i] = 0;
                }
                continue;
            }
            const esp::PlayerData& p = *effective;
            // A fresh local slot must not mask expired data for every eligible player.
            outcome = std::max(outcome, PlayerFrame::Filtered);
            if (IsLocalSnapshotSlot(snap, {.slotIndex = i, .pawn = p.pawn}))
                continue;
            if (!g::espShowTeammates && (localTeam == 2 || localTeam == 3) && p.team == localTeam)
                continue;
            outcome = std::max(outcome, PlayerFrame::StalePlayers);
            if (!esp::render::IsFreshTimestamp(p.coreUpdatedAtUs, nowUs, esp::render::kPlayerRenderMaxAgeUs))
                continue;
            outcome = std::max(outcome, PlayerFrame::NotProjected);
            bool effectiveVisible = p.visible;
            uint64_t effectiveVisibilityUpdatedAtUs = p.visibilityUpdatedAtUs;
            if (applyVisibilityFrame &&
                p.pawn != 0 &&
                p.pawn == visibilityFrame.players[i].pawn) {
                effectiveVisible = visibilityFrame.players[i].visible;
                effectiveVisibilityUpdatedAtUs = visibilityFrame.players[i].updatedAtUs;
            }

            const bool canBlendSnapshots =
                prevP.valid &&
                esp::render::CanInterpolatePlayer(p.pawn, prevP.pawn, p.pawnHandle,
                    prevP.pawnHandle, prevP.health, p.position, prevP.position) &&
                playerCaptureTimeUs > prevPlayerCaptureTimeUs;

            const Vector3& effectivePos = p.position;

            const Vector3 smoothedPos =
                canBlendSnapshots ? lerpVec3(prevP.position, effectivePos) : effectivePos;
            const esp::render::PlayerMotionTransform motion =
                esp::render::ResolvePlayerMotion(
                    effectivePos,
                    smoothedPos,
                    p.velocity,
                    p.velocityValid && esp::validation::IsValidVelocity(p.velocity),
                    extrapolationSec);
            const Vector3 renderPlayerPos = motion.renderPosition;
            if (!isValidWorldPos(renderPlayerPos))
                continue;
            const Vector3 fallbackFeetPos = renderPlayerPos;
            Vector3 fallbackHeadPos = renderPlayerPos;
            fallbackHeadPos.z += esp::render::kFallbackStandingHeight;

            
            Vector3 feetPos;
            Vector3 headPos;
            ScreenPos boneScreen[esp::kSkeletonScreenBoneCapacity] = {};
            esp::render::ClipSpacePoint boneClip[esp::kSkeletonScreenBoneCapacity] = {};
            Vector3 boneWorld[esp::kSkeletonScreenBoneCapacity] = {};
            bool boneWorldValid[esp::kSkeletonScreenBoneCapacity] = {};
            Vector3 poseRenderOffset = motion.interpolationOffset + motion.extrapolationOffset;
            bool boneScreenValid[esp::kSkeletonScreenBoneCapacity] = {};
            std::array<std::pair<ScreenPos, ScreenPos>, 24> clippedSkeletonSegments = {};
            int clippedSkeletonSegmentCount = 0;
            int validBoneSegmentCount = 0;
            bool renderHasReliableBones = false;
            int leftToeBoneId = -1;
            int rightToeBoneId = -1;
            bool hasLeftToeBone = false;
            bool hasRightToeBone = false;

            if (p.hasBones && esp::render::IsFreshTimestamp(p.bonesUpdatedAtUs, nowUs, esp::render::kPoseRenderMaxAgeUs)) {
                const Vector3 poseAnchor = p.boneAnchorValid && IsFiniteVec(p.boneAnchorPosition)
                    ? p.boneAnchorPosition : renderPlayerPos;
                leftToeBoneId = selectToeBoneId(p, true);
                rightToeBoneId = selectToeBoneId(p, false);
                const Vector3 headBone = getPlayerBone(p, esp::HEAD);
                const Vector3 pelvisBone = getPlayerBone(p, esp::PELVIS);
                poseRenderOffset = esp::render::PoseRenderOffset(p.boneAnchorPosition,p.boneAnchorValid,
                    effectivePos,renderPlayerPos,p.bonesUpdatedAtUs,p.coreUpdatedAtUs);
                const Vector3 chestBone = getPlayerBone(p, esp::CHEST);
                const Vector3 leftHeelBone = getPlayerBone(p, esp::FOOT_HEEL_L);
                const Vector3 rightHeelBone = getPlayerBone(p, esp::FOOT_HEEL_R);
                const Vector3 leftToeBone = leftToeBoneId >= 0 ? getPlayerBone(p, leftToeBoneId) : Vector3{};
                const Vector3 rightToeBone = rightToeBoneId >= 0 ? getPlayerBone(p, rightToeBoneId) : Vector3{};
                const bool hasHeadBone = hasUsableBone(p, esp::HEAD);
                const bool hasPelvisBone = hasUsableBone(p, esp::PELVIS);
                const bool hasChestBone = hasUsableBone(p, esp::CHEST);
                const bool hasLeftHeelBone = hasUsableBone(p, esp::FOOT_HEEL_L);
                const bool hasRightHeelBone = hasUsableBone(p, esp::FOOT_HEEL_R);
                hasLeftToeBone =
                    leftToeBoneId >= 0 &&
                    hasLeftHeelBone &&
                    isPlausibleToeSegment(leftHeelBone, leftToeBone);
                hasRightToeBone =
                    rightToeBoneId >= 0 &&
                    hasRightHeelBone &&
                    isPlausibleToeSegment(rightHeelBone, rightToeBone);
                const bool hasLeftFootBone = hasLeftHeelBone;
                const bool hasRightFootBone = hasRightHeelBone;
                const bool hasCoreBoneChain =
                    hasHeadBone &&
                    hasPelvisBone &&
                    (hasChestBone || hasUsableBone(p, esp::SPINE2));
                int validStoredBoneCount = 0;
                for (int bIdx = 0; bIdx < esp::kPlayerStoredBoneCount; ++bIdx) {
                    if (hasUsableBone(p, esp::kPlayerStoredBoneIds[bIdx]))
                        ++validStoredBoneCount;
                }
                float skeletonHeight = headBone.z - pelvisBone.z;
                if (hasHeadBone && (hasLeftFootBone || hasRightFootBone)) {
                    float lowestFootZ = FLT_MAX;
                    if (hasLeftHeelBone)
                        lowestFootZ = std::min(lowestFootZ, leftHeelBone.z);
                    if (hasRightHeelBone)
                        lowestFootZ = std::min(lowestFootZ, rightHeelBone.z);
                    skeletonHeight = headBone.z - lowestFootZ;
                }
                const float pelvisAnchor2D =
                    hasPelvisBone
                    ? static_cast<float>(std::hypot(
                        pelvisBone.x - poseAnchor.x,
                        pelvisBone.y - poseAnchor.y))
                    : FLT_MAX;
                float footAnchor2D = FLT_MAX;
                if (hasLeftFootBone) {
                    footAnchor2D = std::min(
                        footAnchor2D,
                        static_cast<float>(std::hypot(
                            leftHeelBone.x - poseAnchor.x,
                            leftHeelBone.y - poseAnchor.y)));
                }
                if (hasRightFootBone) {
                    footAnchor2D = std::min(
                        footAnchor2D,
                        static_cast<float>(std::hypot(
                            rightHeelBone.x - poseAnchor.x,
                            rightHeelBone.y - poseAnchor.y)));
                }
                const bool plausibleBoneAnchor =
                    pelvisAnchor2D <= 96.0f ||
                    footAnchor2D <= 96.0f;
                const bool plausibleBoneHeight =
                    skeletonHeight >= ((hasLeftFootBone || hasRightFootBone) ? 20.0f : 12.0f) &&
                    skeletonHeight <= 112.0f;
                renderHasReliableBones =
                    hasCoreBoneChain &&
                    validStoredBoneCount >= 6 &&
                    plausibleBoneAnchor &&
                    plausibleBoneHeight;

                if (renderHasReliableBones) {
                    headPos = headBone + poseRenderOffset;
                    headPos.z += esp::render::kFallbackHeadPadding;

                    Vector3 leftFoot = leftHeelBone;
                    Vector3 rightFoot = rightHeelBone;
                    leftFoot = leftFoot + poseRenderOffset;
                    rightFoot = rightFoot + poseRenderOffset;

                    const bool hasLeft = hasLeftFootBone;
                    const bool hasRight = hasRightFootBone;
                    if (hasLeft && hasRight)
                        feetPos = (leftFoot.z < rightFoot.z) ? leftFoot : rightFoot;
                    else if (hasLeft)
                        feetPos = leftFoot;
                    else if (hasRight)
                        feetPos = rightFoot;
                    else
                        feetPos = poseAnchor + poseRenderOffset;
                    feetPos.z -= esp::render::kFallbackFeetPadding;

                    for (int bIdx = 0; bIdx < esp::kPlayerStoredBoneCount; ++bIdx) {
                        const int b = esp::kPlayerStoredBoneIds[bIdx];
                        Vector3 bonePos = getPlayerBone(p, b);
                        const bool bonePosValid =
                            hasUsableBone(p, b);
                        if (!bonePosValid) {
                            boneScreenValid[b] = false;
                            continue;
                        }
                        bonePos = bonePos + poseRenderOffset;
                        boneWorld[b] = bonePos;
                        boneWorldValid[b] = true;
                        esp::render::ProjectBoneClipAndScreen(
                            bonePos, viewColumns, screenW, screenH, boneClip[b], boneScreen[b]);
                        boneScreenValid[b] = boneScreen[b].onScreen;
                    }
                    for (int pairIdx = 0; pairIdx < skeletonPairCount; ++pairIdx) {
                        const BonePair& pair = skeletonPairs[pairIdx];
                        ScreenPos a{}, b{};
                        if (boneClip[pair.from].valid && boneClip[pair.to].valid &&
                            esp::render::ClipProjectedClipPoints(boneClip[pair.from], boneClip[pair.to],
                                screenW, screenH, a, b)) {
                            ++validBoneSegmentCount;
                            if (clippedSkeletonSegmentCount < static_cast<int>(clippedSkeletonSegments.size()))
                                clippedSkeletonSegments[clippedSkeletonSegmentCount++] = {a, b};
                        }
                    }
                    if (boneScreenValid[esp::FOOT_HEEL_L] && hasLeftToeBone && boneScreenValid[leftToeBoneId])
                        ++validBoneSegmentCount;
                    if (boneScreenValid[esp::FOOT_HEEL_R] && hasRightToeBone && boneScreenValid[rightToeBoneId])
                        ++validBoneSegmentCount;
                }
            }

            if (!renderHasReliableBones) {
                feetPos = renderPlayerPos;
                headPos = feetPos;
                headPos.z += esp::render::kFallbackStandingHeight;
            }

            if (!IsFiniteVec(feetPos) || !IsFiniteVec(headPos))
                continue;

            ScreenPos screenFeet{}, screenHead{}, fallbackScreenFeet{}, fallbackScreenHead{};
            bool usingFallbackBox = false;
            bool onScreen = esp::render::ProjectPlayerExtent(headPos, feetPos,
                viewMatrix, screenW, screenH, screenHead, screenFeet);
            bool fallbackOnScreen = onScreen;
            if (renderHasReliableBones) {
                fallbackOnScreen = esp::render::ProjectPlayerExtent(fallbackHeadPos, fallbackFeetPos,
                    viewMatrix, screenW, screenH, fallbackScreenHead, fallbackScreenFeet);
            } else {
                fallbackScreenHead = screenHead;
                fallbackScreenFeet = screenFeet;
            }
            if (esp::render::ShouldUseFallbackProjectionBox(
                    onScreen,
                    screenFeet.y,
                    screenHead.y,
                    fallbackOnScreen)) {
                screenFeet = fallbackScreenFeet;
                screenHead = fallbackScreenHead;
                feetPos = fallbackFeetPos;
                headPos = fallbackHeadPos;
                onScreen = true;
                usingFallbackBox = true;
            }
            const int visibilityState = esp::render::VisibilityState(effectiveVisible,effectiveVisibilityUpdatedAtUs,nowUs);
            const ImU32 visibilityCol = visibilityState==1 ? visibleCol : visibilityState==0 ? hiddenCol :
                ColorToImU32(g::espSettings.presentation.unknownColor);
            const bool canRenderRealSkeleton = esp::render::ShouldDrawSkeleton(renderHasReliableBones, validBoneSegmentCount);
            if (!onScreen) {
                if (g::espSkeleton && canRenderRealSkeleton) {
#include "../Render/player_skeleton.inl"
                } else {
#include "../Render/player_offscreen_arrows.inl"
                }
                continue;
            }

            float boxHeight = screenFeet.y - screenHead.y;
            if (!esp::render::IsRenderableBoxHeight(boxHeight) && fallbackOnScreen) {
                screenFeet = fallbackScreenFeet;
                screenHead = fallbackScreenHead;
                feetPos = fallbackFeetPos;
                headPos = fallbackHeadPos;
                boxHeight = screenFeet.y - screenHead.y;
                usingFallbackBox = true;
            }
            if (!esp::render::IsRenderableBoxHeight(boxHeight))
                continue;
            outcome = PlayerFrame::NoGeometry;
            float boxWidth = boxHeight * 0.5f;
            float boxLeft = screenHead.x - boxWidth * 0.5f;
            float boxTop = screenHead.y;
            const float boxCenterX = boxLeft + boxWidth * 0.5f;
            bool isVisibleNow = effectiveVisible;
            const ImU32 entityCol = g::espVisibilityColoring && g::espSettings.presentation.visibilityBox ? visibilityCol : boxCol;



#include "../Render/player_box.inl"
#include "../Render/player_health_armor.inl"
#include "../Render/player_name.inl"

            float bottomTextY = barLayout.bottom + 2.0f;
            auto drawBottomLabel = [&](const char* text, ImU32 color, bool requireVisible, bool strictBounds, ImFont* font, float fontSize) {
                if (!text || text[0] == '\0')
                    return;
                if (requireVisible && !isVisibleNow)
                    return;
                if (!font)
                    font = ImGui::GetFont();
                if (!font)
                    return;
                if (fontSize <= 0.0f)
                    fontSize = ImGui::GetFontSize();
                ImVec2 textSize = font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, text, nullptr);
                float textX = boxCenterX - textSize.x * 0.5f;
                const float textY = bottomTextY;
                if (strictBounds) {
                    if (textX < 2.0f || textX + textSize.x > screenW - 2.0f || textY + textSize.y > screenH - 2.0f)
                        return;
                } else {
                    if (textX < 2.0f) textX = 2.0f;
                    if (textX + textSize.x > screenW - 2.0f) textX = screenW - textSize.x - 2.0f;
                    if (textY + textSize.y > screenH - 2.0f)
                        return;
                }
                drawList->AddText(font, fontSize, ImVec2(textX + 1.0f, textY + 1.0f), IM_COL32(0, 0, 0, 210), text);
                drawList->AddText(font, fontSize, ImVec2(textX, textY), color, text);
                bottomTextY += textSize.y + 1.0f;
            };

            auto drawBottomWeaponIcon = [&](uint16_t itemId, ImU32 color, float height) {
                ImVec2 iconSize = {};
                if (!esp::render::weapon_icons::CalculateDrawSize(itemId, height, &iconSize))
                    return false;

                const float iconX = boxCenterX - iconSize.x * 0.5f;
                const float iconY = bottomTextY;
                if (iconX < 2.0f ||
                    iconX + iconSize.x > screenW - 2.0f ||
                    iconY + iconSize.y > screenH - 2.0f) {
                    return false;
                }

                if (!esp::render::weapon_icons::Draw(
                        drawList,
                        itemId,
                        ImVec2(iconX, iconY),
                        height,
                        color)) {
                    return false;
                }
                bottomTextY += iconSize.y + 1.0f;
                return true;
            };

#include "../Render/player_weapon_and_bomb.inl"
#include "../Render/player_weapon_ammo.inl"
#include "../Render/player_flags.inl"
#include "../Render/player_skeleton.inl"
#include "../Render/player_snaplines.inl"
        }
        RecordPlayerFrame(drawList->VtxBuffer.Size > firstPlayerVertex ? PlayerFrame::Submitted : outcome);
    } else {
        RecordPlayerFrame(g::espEnabled ? PlayerFrame::NoView : PlayerFrame::Disabled);
    }

    if (usableViewMatrix) {
        bool bombWorldBoxDrawn = false;
#include "../Render/bomb_esp.inl"
#include "../Render/world_esp.inl"

        world::grenade_helper::DrawOverlay(
            viewMatrix,
            renderLocalPos,
            viewAngles,
            snap.activeMapKey,
            world::grenade_helper::FreshHeldItem(snap.localWeaponId, !snap.localIsDead,
                snap.localWeaponHandle, snap.localWeaponEntity, snap.localWeaponUpdatedAtUs, nowUs),
            screenW,
            screenH);

    }

#include "Features/Radar/Render/radar_overlay.inl"
    }
#include "../Render/bomb_timer_overlay.inl"

    g::configJustLoaded = false;
}
