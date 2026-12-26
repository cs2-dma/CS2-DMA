void TestWorldTimerRendering()
{
    using esp::WorldMarker;
    using esp::WorldMarkerType;
    using esp::kWeaponC4Id;
    using namespace esp::weapons;
    const auto saved = g::espSettings;
    g::espWorld = true;
    g::espWorldSmokeTimer = g::espWorldInfernoTimer = true;
    g::espWorldSmokeTimerColor[0] = 0.1f;
    g::espWorldInfernoTimerColor[0] = 0.9f;
    const auto ColorToImU32 = [](const float* c) {
        return ImGui::ColorConvertFloat4ToU32(ImVec4(c[0], c[1], c[2], c[3]));
    };
    const auto PickWeaponIconFont = [](float) { return ImGui::GetFont(); };
    const auto WorldMarkerName = [](WorldMarkerType type, uint16_t) {
        return type == WorldMarkerType::Smoke ? "Smoke" : "Molotov";
    };
    const auto WorldToScreen = [](const Vector3& p, int, float, float) {
        return ScreenPos{p.x, p.y, true};
    };
    auto* drawList = ImGui::GetWindowDrawList();
    const float screenW = ImGui::GetIO().DisplaySize.x, screenH = ImGui::GetIO().DisplaySize.y;
    const int viewMatrix = 0, worldMarkerCount = 2;
    const bool localHasBomb = false;
    const bool bombWorldBoxDrawn = false;
    esp::BombState bombState;
    esp::PlayerData players[64] = {};
    const ImU32 worldCol = IM_COL32_WHITE;
    WorldMarker worldMarkers[2];
    worldMarkers[0].type = WorldMarkerType::Smoke;
    worldMarkers[1].type = WorldMarkerType::Inferno;
    for (int i = 0; i < 2; ++i) {
        worldMarkers[i].valid = true;
        worldMarkers[i].position = {screenW * 0.5f, 100.0f + i * 40.0f, 40};
        worldMarkers[i].sourceSampleUs = 1000000;
        worldMarkers[i].expiresUs = 6000000;
    }
    struct Text { std::string value; ImU32 color; ImVec2 point; };
    std::vector<Text> texts;
    const auto DrawTextShadow = [&](ImDrawList* list, ImFont*, float, ImVec2 point, ImU32 color, const char* text) {
        texts.push_back({text, color, point});
        list->AddText(point, color, text);
    };
    uint64_t nowUs = 1000000;
    for (int scenario = 0; scenario < 3; ++scenario) {
        texts.clear();
        g::espWorldSmokeTimer = g::espWorldInfernoTimer = scenario != 1;
        if (scenario == 2) nowUs = 6000000;
        #include "../../../src/Features/ESP/Render/world_esp.inl"
        CHECK(texts.size() == (scenario == 2 ? 0u : 2u));
        if (texts.size() == 2) {
            const char* suffix = scenario == 0 ? " 5.0s" : "";
            CHECK(texts[0].value == std::string(app::localization::Get("Smoke")) + suffix);
            CHECK(texts[1].value == std::string(app::localization::Get("Molotov")) + suffix);
            CHECK(texts[0].color == ColorToImU32(g::espWorldSmokeTimerColor));
            CHECK(texts[1].color == ColorToImU32(g::espWorldInfernoTimerColor));
            for (const auto& label : texts) {
                const float width = ImGui::CalcTextSize(label.value.c_str()).x;
                CHECK(std::fabs(label.point.x + width * 0.5f - screenW * 0.5f) < 0.01f);
            }
        }
    }
    nowUs = 1000000;
    g::espEnabled = false;
    g::espWorld = false;
    g::espItem = g::espItemText = true;
    g::espItemIcon = g::espItemHighlight = false;
    CHECK(esp::render::HasOverlayDrawDemand(g::espEnabled, g::espWorld, g::espItem,
        false, false, false, false));
    for (int i = 0; i < 2; ++i) {
        worldMarkers[i].type = WorldMarkerType::DroppedWeapon;
        worldMarkers[i].weaponId = i == 0 ? 7 : 48;
        g::espItemEnabledMask.set(worldMarkers[i].weaponId);
    }
    texts.clear();
    {
        #include "../../../src/Features/ESP/Render/world_esp.inl"
    }
    CHECK(texts.size() == 2);
    g::espItemEnabledMask.reset(48);
    texts.clear();
    {
        #include "../../../src/Features/ESP/Render/world_esp.inl"
    }
    CHECK(texts.size() == 1);
    g::espSettings = saved;
}
