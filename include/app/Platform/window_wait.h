#pragma once

#include <Windows.h>
#include <chrono>

namespace app::platform
{
    enum class WindowWait { Ready, Timeout, Stopped, Failed };

    constexpr std::chrono::steady_clock::time_point NextFrameDeadline(
        std::chrono::steady_clock::time_point scheduled,
        std::chrono::steady_clock::time_point started,
        std::chrono::steady_clock::duration interval) noexcept
    {
        const auto maxCorrection = interval / 20;
        return (started - scheduled > maxCorrection ? started : scheduled) + interval;
    }

    template<class Pump>
    WindowWait WaitWithMessages(HANDLE event, std::chrono::steady_clock::time_point deadline, Pump&& pump)
    {
        using namespace std::chrono;
        const DWORD count = event ? 1u : 0u;
        for (;;) {
            const auto now = steady_clock::now();
            const auto timeout = now < deadline
                ? static_cast<DWORD>(ceil<milliseconds>(deadline - now).count()) : 0u;
            const DWORD result = MsgWaitForMultipleObjectsEx(count, event ? &event : nullptr,
                timeout, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
            if (event && result == WAIT_OBJECT_0)
                return WindowWait::Ready;
            if (result == WAIT_TIMEOUT)
                return WindowWait::Timeout;
            if (result != WAIT_OBJECT_0 + count)
                return WindowWait::Failed;
            if (!pump())
                return WindowWait::Stopped;
            if (steady_clock::now() >= deadline)
                return WindowWait::Timeout;
        }
    }
}
