    using Clock = std::chrono::steady_clock;
    auto nextLimitedFrame = Clock::now();
    int overlayToggleKey = 0;
    int menuToggleKey = 0;
    bool vsyncSetting = false;
    int fpsLimitSetting = 0;
    {
        std::lock_guard<std::recursive_mutex> lock(g::settingsMutex);
        overlayToggleKey = g::overlayToggleKey;
        menuToggleKey = g::menuToggleKey;
        vsyncSetting = g::vsyncEnabled;
        fpsLimitSetting = g::fpsLimit;
    }
    bool previousVsync = vsyncSetting;
    int previousFpsLimit = fpsLimitSetting;
    int previousOverlayKey = overlayToggleKey;
    int previousMenuKey = menuToggleKey;
    const auto localKeyDown = [](int key) {
        return key > 0 && key <= 0xFE &&
            app::input::IsLocalControlKeyDown(key, GetAsyncKeyState(key));
    };
    bool overlayKeyWasDown = localKeyDown(previousOverlayKey);
    bool menuKeyWasDown = localKeyDown(previousMenuKey);

    const auto controlKeyPressed = [&](
        int key,
        int& trackedKey,
        bool& wasDown) {
        // Screen/Menu belong to the overlay PC, not the game's DMA bitmap.
        const bool down = localKeyDown(key);
        if (trackedKey != key) {
            trackedKey = key;
            wasDown = down;
            return false;
        }
        const bool pressed = down && !wasDown;
        wasDown = down;
        return pressed;
    };

    const auto pumpMessages = [] {
        MSG msg = {};
        for (unsigned n = 0; n < 64 && PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE); ++n) {
            if (msg.message == WM_QUIT) {
                g::running = false;
                break;
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        return g::running.load(std::memory_order_relaxed);
    };
    const auto waitIdle = [&] {
        const auto deadline = Clock::now() + std::chrono::milliseconds(16);
        if (app::platform::WaitWithMessages(nullptr, deadline, pumpMessages) == app::platform::WindowWait::Failed)
            std::this_thread::sleep_until(deadline);
    };
    const auto pollMenuKey = [&] {
        if (!controlKeyPressed(menuToggleKey, previousMenuKey, menuKeyWasDown))
            return;
        const bool open = g::menuOpen.load(std::memory_order_relaxed);
        if (!open || !s_overlayVisible || !ImGui::GetIO().WantTextInput)
            g::menuOpen = !open;
    };
    bool menuWasOpen = g::menuOpen.load(std::memory_order_relaxed);
    const auto saveMenuEdits = [&] {
        const bool open = g::menuOpen.load(std::memory_order_relaxed);
        if (open || menuWasOpen)
            config::SaveIfDirty(!open);
        menuWasOpen = open;
    };
    while (g::running) {
        const auto frameStart = Clock::now();
        pumpMessages();
        auto messagesDuration = Clock::now() - frameStart;
        if (!g::running)
            break;

        {
            std::lock_guard<std::recursive_mutex> lock(g::settingsMutex);
            overlayToggleKey = g::overlayToggleKey;
            menuToggleKey = g::menuToggleKey;
            vsyncSetting = g::vsyncEnabled;
            fpsLimitSetting = g::fpsLimit;
        }

        if (controlKeyPressed(
                overlayToggleKey,
                previousOverlayKey,
                overlayKeyWasDown))
            ApplyOverlayWindowMode(!s_overlayVisible);
        pollMenuKey();
        if (GetAsyncKeyState(VK_END) & 1)
            g::running = false;
        if (!g::running)
            break;

        webradar::ApplySettingsFromGlobals();
        if (!s_overlayVisible) {
            esp::PublishDataSettingsSnapshot();
            saveMenuEdits();
            nextLimitedFrame = Clock::now();
            waitIdle();
            continue;
        }

        if (!RecoverGraphics()) {
            waitIdle();
            continue;
        }
        const auto syncStart = Clock::now();
        SyncOverlayBounds();
        const auto syncEnd = Clock::now();
        if (s_graphicsRecovery.Pending() || !s_rtv) {
            waitIdle();
            continue;
        }

        const bool vsyncEnabled = vsyncSetting;
        const int fpsLimit = std::clamp(fpsLimitSetting, 0, 500);
        if (vsyncEnabled != previousVsync || fpsLimit != previousFpsLimit) {
            nextLimitedFrame = Clock::now();
            previousVsync = vsyncEnabled;
            previousFpsLimit = fpsLimit;
        }

        uint64_t pacingWaitUs = 0;
        bool pacingTimedOut = false;
        const auto beforeWaitMessages = messagesDuration;
        const auto dispatchDuringWait = [&] {
            const auto begin = Clock::now();
            const bool running = pumpMessages();
            messagesDuration += Clock::now() - begin;
            return running;
        };
        const auto pacingElapsedUs = [&](Clock::time_point start) {
            return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(
                Clock::now() - start - (messagesDuration - beforeWaitMessages)).count());
        };
        if (vsyncEnabled && s_waitableSwapChainEnabled && s_frameLatencyWaitableObject) {
            const auto pacingStart = Clock::now();
            const auto waitResult = app::platform::WaitWithMessages(s_frameLatencyWaitableObject.Get(),
                pacingStart + std::chrono::milliseconds(100), dispatchDuringWait);
            if (waitResult == app::platform::WindowWait::Stopped)
                break;
            pacingWaitUs = pacingElapsedUs(pacingStart);
            pacingTimedOut = waitResult == app::platform::WindowWait::Timeout;
            if (waitResult == app::platform::WindowWait::Failed)
                s_frameLatencyWaitableObject.Reset();
        } else if (!vsyncEnabled && fpsLimit > 0) {
            constexpr auto second = std::chrono::duration_cast<Clock::duration>(std::chrono::seconds(1));
            const auto frameInterval = second / fpsLimit;
            const auto pacingStart = Clock::now();
            if (nextLimitedFrame > pacingStart && !WaitForOverlayDeadline(nextLimitedFrame, dispatchDuringWait))
                break;
            pacingWaitUs = pacingElapsedUs(pacingStart);
            nextLimitedFrame = app::platform::NextFrameDeadline(nextLimitedFrame, Clock::now(), frameInterval);
        } else {
            nextLimitedFrame = Clock::now();
        }

        if (pacingWaitUs != 0u) {
            const auto inputStart = Clock::now();
            pumpMessages();
            if (!g::running)
                break;
            pollMenuKey();
            messagesDuration += Clock::now() - inputStart;
        }
        const auto drawStart = Clock::now();
        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();

        uint64_t menuUs = 0;
        std::string_view menuTab;
        const bool menuOpen = g::menuOpen.load(std::memory_order_relaxed);
        {
            std::lock_guard<std::recursive_mutex> lock(g::settingsMutex);
            const float cameraAspect = g::displaySettings.mapping.autoAspect
                ? esp::GetCameraAspect() : 0.0f;
            g::gameViewport = app::display::Resolve(g::displaySettings.mapping,
                ImGui::GetIO().DisplaySize.x, ImGui::GetIO().DisplaySize.y, cameraAspect);
            esp::Draw();
            target::DrawOverlay();
            const auto menuStart = menuOpen ? Clock::now() : Clock::time_point{};
            menuTab = ui::RenderMenu();
            if (menuOpen)
                menuUs = static_cast<uint64_t>(
                    std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - menuStart).count());
            esp::PublishDataSettingsSnapshot();
        }
        saveMenuEdits();

        ImGui::Render();

        
        
        const float clearColor[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
        ID3D11RenderTargetView* rtvRaw = s_rtv.Get();
        s_context->OMSetRenderTargets(1, &rtvRaw, nullptr);
        s_context->ClearRenderTargetView(s_rtv.Get(), clearColor);

        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
        const auto drawEnd = Clock::now();

        const auto presentStart = Clock::now();
        HRESULT presentResult = S_OK;
        if (vsyncEnabled) {
            presentResult = s_swapChain->Present(1, 0);
        } else {
            const UINT flags = s_tearingSupported ? DXGI_PRESENT_ALLOW_TEARING : 0u;
            presentResult = s_swapChain->Present(0, flags);
        }
        if (FAILED(presentResult))
            GraphicsFailed(presentResult);
        else if (presentResult == DXGI_STATUS_OCCLUDED)
            waitIdle();
        const auto presentEnd = Clock::now();
        const auto frameEnd = Clock::now();
        const uint64_t frameUs = static_cast<uint64_t>(
            std::chrono::duration_cast<std::chrono::microseconds>(frameEnd - frameStart).count());
        const uint64_t syncUs = static_cast<uint64_t>(
            std::chrono::duration_cast<std::chrono::microseconds>(syncEnd - syncStart).count());
        const uint64_t drawUs = static_cast<uint64_t>(
            std::chrono::duration_cast<std::chrono::microseconds>(drawEnd - drawStart).count());
        const uint64_t presentUs = static_cast<uint64_t>(
            std::chrono::duration_cast<std::chrono::microseconds>(presentEnd - presentStart).count());
        {
            const uint64_t frameEndUs = static_cast<uint64_t>(
                std::chrono::duration_cast<std::chrono::microseconds>(frameEnd.time_since_epoch()).count());
            std::lock_guard<std::mutex> lock(s_overlayHistoryMutex);
            if (!menuTab.empty())
                s_menuHistory.Record(menuTab, menuUs);
            else
                s_menuHistory.Close();
            s_overlayHistory.Record({
                frameEndUs,
                frameUs,
                static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(messagesDuration).count()),
                syncUs, drawUs, presentUs, pacingWaitUs, 0u, menuUs, menuOpen
            }, pacingTimedOut);
            const uint64_t recordedAtUs = static_cast<uint64_t>(
                std::chrono::duration_cast<std::chrono::microseconds>(Clock::now().time_since_epoch()).count());
            s_overlayFrameWindow.Record(recordedAtUs, frameUs);
            s_overlayDrawWindow.Record(recordedAtUs, drawUs);
        }
    }
