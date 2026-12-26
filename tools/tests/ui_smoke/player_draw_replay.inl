#include "Features/ESP/esp_renderer.h"
#include "Features/ESP/esp_helpers.h"

// The production renderer consumes synthetic snapshots and an independent camera.
// Keep the fixture offline. No game, graphics device or external reader is needed.
namespace esp {
    std::atomic<bool> s_engineStatusResolved{true}, s_engineInGame{true}, s_engineMenu{false};
    std::atomic<uint64_t> s_sceneResetSerial{1}, s_publishCount{0};
    const BonePair skeletonPairs[] = {{PELVIS, CHEST}};
    const int skeletonPairCount = 1;
    static SnapshotSlot replaySlots[2];
    static std::atomic<int> replayIndex{-1};
    static uint64_t replayTimeUs = 1000000;
    static CameraFrame replayCamera{};

    uint64_t TickNowUs() { return replayTimeUs; }
    state::SnapshotLease<EntitySnapshot> AcquireCurrentSnapshotLease() noexcept {
        return state::TryAcquirePublishedLease(replaySlots, replayIndex);
    }
    bool ReadCameraFrame(CameraFrame& out) { out = replayCamera; return out.viewValid; }
    bool ReadPlayerVisibilityFrame(PlayerVisibilityFrame&) { return false; }
    bool IsLocalSnapshotSlot(const EntitySnapshot& snap, SnapshotPlayerIdentity p) noexcept {
        return p.slotIndex == snap.localPlayerIndex || (p.pawn && p.pawn == snap.localPawn);
    }
    void RecordEspEvent(EspEventDescriptor) {}
    ActiveMapStateSnapshot CopyActiveMapState() { return {}; }
}

static void RunPlayerDrawReplay()
{
    using namespace esp;
    const auto savedEsp = g::espSettings;
    const auto savedRadar = g::radarSettings;
    const auto savedViewport = g::gameViewport;
    const bool savedMenu = g::menuOpen;
    const bool savedConfig = g::configJustLoaded;
    g::espSettings = {};
    g::espHealth = g::espWeapon = g::espFlags = g::espBombTime = false;
    g::radarEnabled = g::radarSpectatorList = g::menuOpen = false;
    g::gameViewport = app::display::Resolve({}, 1920, 1080);
    ImGui::CreateContext();
    auto& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = ImVec2(1920, 1080);
    io.Fonts->AddFontDefault();
    io.Fonts->Build();
    io.Fonts->SetTexID(static_cast<ImTextureID>(1));

    EspRenderer renderer;
    int cursor = 0;
    const auto publish = [&](uint64_t coreAge = 0, bool includeView = false, int team = 3) {
        CHECK(state::TryPublishAtomicSlot(replaySlots, replayIndex, cursor, [&](EntitySnapshot& s) {
            s.sceneSerial = s_sceneResetSerial;
            s.captureTimeUs = replayTimeUs;
            s.viewMatrixUpdatedAtUs = includeView ? replayCamera.viewUpdatedUs : 0;
            if (includeView)
                std::memcpy(s.viewMatrix, replayCamera.viewMatrix, sizeof(s.viewMatrix));
            s.localTeam = 2;
            s.localPlayerIndex = 3;
            for (int i = 0; i < 3; ++i) {
                auto& p = s.players[i];
                p.valid = true;
                p.pawn = i + 1;
                p.team = team;
                p.health = 100;
                p.position = {360.f, 16.f + (i - 1) * 180.f, 0.f};
                p.coreUpdatedAtUs = replayTimeUs - coreAge;
            }
            s.players[3] = s.players[0];
            s.players[3].pawn = 4;
            s.players[3].team = 2;
            s.players[3].coreUpdatedAtUs = replayTimeUs;
        }));
        ++s_publishCount;
    };
    const auto camera = [] {
        replayCamera.sceneSerial = s_sceneResetSerial;
        replayCamera.viewUpdatedUs = replayTimeUs;
        replayCamera.viewValid = true;
        auto& m = replayCamera.viewMatrix;
        m[0][1] = 1; m[0][3] = -16;
        m[1][2] = 1.75f; m[1][3] = -63;
        m[2][0] = 1; m[2][3] = -1;
        m[3][0] = 1; m[3][3] = 1;
    };
    using render::PlayerFrame;
    const auto draw = [&](const char* label, PlayerFrame expected, bool rejected = false) {
        const auto rejectedBefore = render::rejectedProjectionFrames.load();
        const auto index = static_cast<size_t>(expected);
        const auto before = render::playerFrames[index].load();
        ImGui::NewFrame();
        auto& list = *ImGui::GetBackgroundDrawList();
        renderer.Draw();
        // Three non-overlapping boxes, each in its own third of the display.
        bool boxes[3]{};
        for (const auto& vertex : list.VtxBuffer)
            boxes[std::clamp(static_cast<int>(vertex.pos.x / 640), 0, 2)] = true;
        const int count = boxes[0] + boxes[1] + boxes[2];
        std::cout << "Player draw: " << label << " -> " << count << " / 3\n";
        CHECK(count == (expected == PlayerFrame::Submitted ? 3 : 0));
        CHECK(render::playerFrames[index].load() == before + 1);
        CHECK(render::rejectedProjectionFrames.load() == rejectedBefore + rejected);
        ++g_framesTested;
        ImGui::Render();
    };
    draw("no initial snapshot", PlayerFrame::NoSnapshot);
    publish();
    camera();
    draw("valid, no bones", PlayerFrame::Submitted);
    replayTimeUs += 4000;
    replayCamera.viewValid = false;
    draw("one missed camera frame", PlayerFrame::Submitted);
    for (const int row : {0, 1, 3}) {
        replayTimeUs += 4000;
        camera();
        std::fill_n(replayCamera.viewMatrix[row], 4, 0.f);
        CHECK(IsLikelyViewMatrix(replayCamera.viewMatrix));
        draw(row == 0 ? "missing X" : row == 1 ? "missing Y" : "missing W", PlayerFrame::Submitted, true);
    }
    publish(0, true);
    replayCamera.viewValid = false;
    draw("missing W in snapshot", PlayerFrame::Submitted, true);
    // Bad samples must not reset the lifetime of the last valid projection.
    replayTimeUs = 1000000 + render::kCachedViewMatrixHoldUs;
    draw("camera at cache limit", PlayerFrame::Submitted, true);
    ++replayTimeUs;
    draw("camera cache expired", PlayerFrame::NoView, true);
    replayTimeUs += 4000;
    camera();
    publish();
    draw("camera restored", PlayerFrame::Submitted);
    ++s_sceneResetSerial;
    draw("snapshot from previous scene", PlayerFrame::SceneChanged);
    publish();
    draw("previous scene camera", PlayerFrame::NoView);
    camera();
    draw("new scene ready", PlayerFrame::Submitted);
    publish(render::kPlayerRenderMaxAgeUs + 1);
    draw("expired player data, fresh local slot", PlayerFrame::StalePlayers);
    publish(0, false, 2);
    draw("all players filtered", PlayerFrame::Filtered);
    publish();
    draw("fresh player data", PlayerFrame::Submitted);
    g::espBox = false;
    draw("all styles off", PlayerFrame::NoGeometry);
    g::espBox = true;
    replayCamera.viewMatrix[3][0] = -1;
    draw("outside camera view", PlayerFrame::NotProjected);
    replayTimeUs += 500001;
    camera();
    draw("expired snapshot", PlayerFrame::StaleSnapshot);
    s_engineStatusResolved = false;
    draw("unresolved scene", PlayerFrame::InactiveScene);
    s_engineStatusResolved = true;
    ImGui::DestroyContext();
    g::espSettings = savedEsp;
    g::radarSettings = savedRadar;
    g::gameViewport = savedViewport;
    g::menuOpen = savedMenu;
    g::configJustLoaded = savedConfig;
}
