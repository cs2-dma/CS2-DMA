#include "app/Core/globals.h"
namespace esp {
    EntitySnapshot source;
    CameraFrame camera;
    uint64_t clockUs = 1000000;
    bool readable = true;
    bool changeSceneDuringCameraRead = false;
    bool changeSceneDuringPositionCheck = false;
    bool exitDuringPositionCheck = false;
    uint64_t cameraReadElapsedUs = 0;
    std::atomic<bool> s_engineInGame{true}, s_engineMenu{false};
    std::atomic<uint64_t> s_sceneResetSerial{1};
    std::atomic<uint64_t> s_lastBulkEvictionUs{0};
    bool ReadCurrentSnapshot(EntitySnapshot& out) { if (!readable) return false; out = source; return true; }
    state::AtomicSlot<EntitySnapshot> s_mockSnapshotSlots[2]{};
    std::atomic<int> s_mockPublishedSnapshotIdx{-1};
    int s_mockNextSnapshotWriteIdx = 0;
    state::SnapshotLease<EntitySnapshot> AcquireCurrentSnapshotLease() noexcept {
        if (!readable)
            return {};
        state::TryPublishAtomicSlot(
            s_mockSnapshotSlots, s_mockPublishedSnapshotIdx, s_mockNextSnapshotWriteIdx,
            [&](EntitySnapshot& slot) { slot = source; });
        return state::TryAcquirePublishedLease(s_mockSnapshotSlots, s_mockPublishedSnapshotIdx);
    }
    bool GetPublishedEspWorldEnabled() noexcept { return g::espWorld; }
    bool ReadCameraFrame(CameraFrame& out) {
        out = camera;
        clockUs += cameraReadElapsedUs;
        if (changeSceneDuringCameraRead) ++s_sceneResetSerial;
        return true;
    }
    uint64_t TickNowUs() { return clockUs; }
    uint64_t TickNowMs() { return clockUs / 1000u; }
    bool isValidWorldPos(const Vector3& v) {
        if (changeSceneDuringPositionCheck) {
            ++s_sceneResetSerial;
            changeSceneDuringPositionCheck = false;
        }
        if (exitDuringPositionCheck) {
            s_engineMenu = true;
            s_engineInGame = false;
        }
        return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z) &&
            std::max({std::fabs(v.x), std::fabs(v.y), std::fabs(v.z)}) < 32768.0f;
    }
    void RecordEspEvent(EspEventDescriptor) {}
    bool GetWebRadarSnapshot(WebRadarSnapshot* out);
}
#include "../../../src/Features/ESP/Core/get_web_radar_snapshot.inl"

void TestSnapshotConsumers()
{
    using namespace esp;
    const bool savedWorld = g::espWorld;
    g::espWorld = true;
    CHECK(!esp::render::HasOverlayDrawDemand(false, false, false, false, false, false, false));
    for (int bit = 0; bit < 7; ++bit) {
        CHECK(esp::render::HasOverlayDrawDemand(bit == 0, bit == 1, bit == 2,
            bit == 3, bit == 4, bit == 5, bit == 6));
    }
    CHECK(esp::state::IsSceneSnapshotFresh(1, 1, 1000000, 1500000));
    CHECK(!esp::state::IsSceneSnapshotFresh(1, 1, 0, 1));
    CHECK(!esp::state::IsSceneSnapshotFresh(1, 2, 1000000, 1000000));
    CHECK(!esp::state::IsSceneSnapshotFresh(1, 1, 1000000, 1500001));
    CHECK(!esp::state::IsSceneSnapshotFresh(1, 1, 1000001, 1000000));
    const auto reset = [] {
        source = {};
        camera = {};
        clockUs = 1000000;
        s_sceneResetSerial = 1;
        readable = true;
        changeSceneDuringCameraRead = false;
        changeSceneDuringPositionCheck = false;
        exitDuringPositionCheck = false;
        cameraReadElapsedUs = 0;
        s_engineInGame = true;
        s_engineMenu = false;
        source.sceneSerial = 1;
        source.captureTimeUs = clockUs;
        source.localPawn = 0x10000;
        source.localPosValid = true;
        source.localPos = {100, 200, 10};
        source.localPosUpdatedAtUs = clockUs;
        source.localTeam = 3;
        source.localHealth = 100;
        strcpy_s(source.activeMapKey, "de_inferno");
        source.hasMinimapBounds = true;
        source.bombState.dropped = true;
        source.bombState.position = {10, 20, 30};
        source.bombState.positionSampleTimeUs = clockUs;
        source.worldMarkerCount = 1;
        auto& marker = source.worldMarkers[0];
        marker = {};
        marker.valid = true;
        marker.type = WorldMarkerType::Inferno;
        marker.position = {50, 60, 70};
        marker.expiresUs = clockUs + 5000000;
        marker.sourceSampleUs = clockUs;
        auto& player = source.webRadarPlayers[0];
        player.valid = true;
        player.pawn = 0x20000;
        player.team = 2;
        player.health = 100;
        player.position = {200, 100, 10};
        player.coreUpdatedAtUs = clockUs;
    };
    WebRadarSnapshot out;
    reset();
    CHECK(GetWebRadarSnapshot(&out));
    CHECK(out.players[0].valid && out.bomb.dropped && out.worldMarkerCount == 1);
    CHECK(out.localHealth == 100 && out.hasMinimapBounds);
    CHECK(out.sceneSerial == 1 && out.sceneState == WebRadarSceneState::Active);
    camera.localPosValid = true;
    camera.sceneSerial = source.sceneSerial;
    camera.localPosPawn = source.localPawn;
    camera.localPos = {300, 400, 50};
    cameraReadElapsedUs = 10;
    camera.localPosUpdatedUs = clockUs + cameraReadElapsedUs;
    CHECK(GetWebRadarSnapshot(&out));
    CHECK(out.localPos.x == 300 && out.localPosUpdatedAtUs == camera.localPosUpdatedUs);
    camera.localPosPawn += 0x1000;
    CHECK(GetWebRadarSnapshot(&out));
    CHECK(out.localPos.x == 100);
    s_sceneResetSerial = 2;
    CHECK(GetWebRadarSnapshot(&out));
    CHECK(!out.players[0].valid && !out.bomb.dropped && out.worldMarkerCount == 0);
    CHECK(out.mapKey[0] == 0 && !out.hasMinimapBounds && out.localTeam == 0);
    CHECK(!std::isfinite(out.localPos.x));
    CHECK(out.sceneSerial == 2 && out.sceneState == WebRadarSceneState::Stale);
    reset();
    s_engineMenu = true;
    readable = false;
    CHECK(GetWebRadarSnapshot(&out));
    CHECK(out.sceneState == WebRadarSceneState::Idle && !out.players[0].valid);
    reset();
    changeSceneDuringCameraRead = true;
    CHECK(GetWebRadarSnapshot(&out));
    CHECK(out.sceneSerial == 2 && out.sceneState == WebRadarSceneState::Stale);
    CHECK(!out.players[0].valid && !out.bomb.dropped && out.worldMarkerCount == 0);
    reset();
    g::espWorld = false;
    changeSceneDuringPositionCheck = true;
    CHECK(GetWebRadarSnapshot(&out));
    CHECK(out.sceneSerial == 2 && out.sceneState == WebRadarSceneState::Stale);
    CHECK(!out.players[0].valid && !out.bomb.dropped && out.mapKey[0] == 0);
    reset();
    exitDuringPositionCheck = true;
    CHECK(GetWebRadarSnapshot(&out));
    CHECK(out.sceneState == WebRadarSceneState::Idle && !out.players[0].valid);
    CHECK(!out.bomb.dropped && out.mapKey[0] == 0);
    g::espWorld = true;
    reset();
    clockUs += 500001;
    CHECK(GetWebRadarSnapshot(&out));
    CHECK(!out.players[0].valid && !out.bomb.dropped && out.worldMarkerCount == 0);
    CHECK(out.localHealth == 0);
    reset();
    source.captureTimeUs = clockUs + 1;
    CHECK(GetWebRadarSnapshot(&out));
    CHECK(!out.bomb.dropped && out.worldMarkerCount == 0);
    reset();
    source.worldMarkers[0].position.x = NAN;
    CHECK(GetWebRadarSnapshot(&out));
    CHECK(out.worldMarkerCount == 0);
    reset();
    source.worldMarkers[0].expiresUs = clockUs;
    CHECK(GetWebRadarSnapshot(&out) && out.worldMarkerCount == 0);
    reset();
    source.worldMarkers[0].sourceSampleUs = clockUs + 1;
    CHECK(GetWebRadarSnapshot(&out) && out.worldMarkerCount == 0);
    reset();
    source.worldMarkers[0].sourceSampleUs = clockUs - 350001;
    source.worldMarkers[0].expiresUs = 0;
    CHECK(GetWebRadarSnapshot(&out) && out.worldMarkerCount == 0);
    source.worldMarkers[0].expiresUs = clockUs + 1000000;
    CHECK(GetWebRadarSnapshot(&out) && out.worldMarkerCount == 1);
    reset();
    CHECK(GetWebRadarSnapshot(&out));
    readable = false;
    clockUs += 50000;
    CHECK(GetWebRadarSnapshot(&out) && out.worldMarkerCount==1);
    clockUs += 50001;
    CHECK(GetWebRadarSnapshot(&out));
    CHECK(out.sceneState == WebRadarSceneState::Stale && !out.players[0].valid && !out.bomb.dropped);
    reset();
    CHECK(GetWebRadarSnapshot(&out));
    readable=false;
    ++s_sceneResetSerial;
    CHECK(GetWebRadarSnapshot(&out));
    CHECK(out.sceneState == WebRadarSceneState::Stale && out.sceneSerial == 2 && !out.players[0].valid);
    CHECK(!GetWebRadarSnapshot(nullptr));
    PlayerData full;
    full.valid = true;
    full.pawn = 0x12340000;
    full.pawnHandle = 0x234567;
    full.health = 81;
    full.armor = 66;
    full.team = 3;
    full.money = 12500;
    full.ping = 25;
    full.position = {1, 2, 3};
    full.velocity = {4, 5, 6};
    std::fill_n(full.name, std::size(full.name), 'N');
    full.scoped = full.defusing = full.hasDefuser = full.flashed = full.hasBomb = true;
    full.weaponId = 7;
    full.ammoClip = 17;
    full.eyeYaw = 123;
    full.staleFrames = 2;
    full.coreUpdatedAtUs = 123456;
    full.grenadeCount = 999;
    for (int i = 0; i < PlayerData::kMaxGrenades; ++i)
        full.grenadeIds[i] = static_cast<uint16_t>(45 + i);
    const WebRadarPlayerData compact(full);
    CHECK(compact.valid && compact.pawn == full.pawn && compact.pawnHandle == full.pawnHandle);
    CHECK(compact.health == 81 && compact.armor == 66 && compact.team == 3);
    CHECK(compact.money == 12500 && compact.ping == 25);
    CHECK(compact.position.z == 3 && compact.velocity.z == 6);
    CHECK(compact.name[0] == 'N' && compact.name[127] == 0);
    CHECK(compact.scoped && compact.defusing && compact.hasDefuser && compact.flashed && compact.hasBomb);
    CHECK(compact.weaponId == 7 && compact.ammoClip == 17 && compact.eyeYaw == 123);
    CHECK(compact.staleFrames == 2 && compact.coreUpdatedAtUs == 123456);
    CHECK(compact.grenadeCount == PlayerData::kMaxGrenades && compact.grenadeIds[3] == 48);
    full.grenadeCount = -1;
    CHECK(WebRadarPlayerData(full).grenadeCount == 0);
    std::cout << "Snapshot sizes: player=" << sizeof(PlayerData)
        << " radar_player=" << sizeof(WebRadarPlayerData)
        << " radar_snapshot=" << sizeof(WebRadarSnapshot)
        << " entity_snapshot=" << sizeof(EntitySnapshot) << '\n';
    g::espWorld = savedWorld;
}
