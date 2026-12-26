#include "app/Bootstrap/crash_handler.h"
#include "app/Platform/win_handle.h"
#include "app/Core/build_info.h"

#include <Windows.h>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <csignal>
#include <string>
#include <string_view>

namespace {

using bootstrap::CrashKind;
constexpr size_t kCrashPathCapacity = 32768;
wchar_t g_crashFiles[2][kCrashPathCapacity] = {};
char g_buildStamp[128] = __DATE__ " " __TIME__;
std::atomic<bool> g_installed{false};
std::atomic_flag g_crashHandling = ATOMIC_FLAG_INIT;

bool PrepareCrashDirectory(size_t index, const wchar_t* base)
{
    if (!base || !base[0] || index >= std::size(g_crashFiles))
        return false;
    try {
        auto directory = std::filesystem::path(base) / L"KevqDMA" / L"Crashes";
        if (!directory.is_absolute())
            return false;
        std::wstring path = directory.lexically_normal().wstring();
        if (path.size() + 24 >= MAX_PATH && !path.starts_with(L"\\\\?\\")) {
            path = path.starts_with(L"\\\\") ? L"\\\\?\\UNC\\" + path.substr(2) : L"\\\\?\\" + path;
            directory = path;
        }
        std::error_code ec;
        std::filesystem::create_directories(directory, ec);
        if (ec)
            return false;
        path += L"\\KevqDMA-crash.log";
        if (path.size() >= kCrashPathCapacity)
            return false;
        return wcscpy_s(g_crashFiles[index], path.c_str()) == 0;
    } catch (...) {
        return false;
    }
}

void PrepareCrashDirectories()
{
    wchar_t base[kCrashPathCapacity] = {};
    const DWORD length = GetEnvironmentVariableW(L"LOCALAPPDATA", base,
        static_cast<DWORD>(kCrashPathCapacity));
    if (length > 0 && length < kCrashPathCapacity)
        PrepareCrashDirectory(0, base);
    const DWORD tempLength = GetTempPathW(static_cast<DWORD>(kCrashPathCapacity), base);
    if (tempLength > 0 && tempLength < kCrashPathCapacity)
        PrepareCrashDirectory(1, base);
    try {
        std::snprintf(g_buildStamp, sizeof(g_buildStamp), "%s", app::build_info::DisplayStamp().c_str());
    } catch (...) {}
}

const char* CrashLabel(CrashKind kind) noexcept
{
    switch (kind) {
    case CrashKind::StructuredException: return "STRUCTURED_EXCEPTION";
    case CrashKind::Terminate: return "TERMINATE";
    case CrashKind::PureCall: return "PURECALL";
    case CrashKind::InvalidParameter: return "INVALID_PARAMETER";
    case CrashKind::Abort: return "ABORT_SIGNAL";
    case CrashKind::Main: return "FATAL_MAIN_EXCEPTION";
    case CrashKind::Startup: return "FATAL_STARTUP_EXCEPTION";
    }
    return "UNKNOWN";
}

void ReportToErrorHandle(std::string_view message) noexcept
{
    const HANDLE handle = GetStdHandle(STD_ERROR_HANDLE);
    if (handle && handle != INVALID_HANDLE_VALUE) {
        DWORD written = 0;
        WriteFile(handle, message.data(), static_cast<DWORD>(message.size()), &written, nullptr);
    }
}

LONG WINAPI UnhandledFilter(EXCEPTION_POINTERS* info)
{
    bootstrap::WriteCrashLog(CrashKind::StructuredException, info);
    return EXCEPTION_EXECUTE_HANDLER;
}

[[noreturn]] void TerminateWithReport(CrashKind kind) noexcept
{
    bootstrap::WriteCrashLog(kind);
    std::_Exit(3);
}

void TerminateHandler() { TerminateWithReport(CrashKind::Terminate); }
void PureCallHandler() { TerminateWithReport(CrashKind::PureCall); }
void InvalidParameterHandler(const wchar_t*, const wchar_t*, const wchar_t*, unsigned int, uintptr_t)
{
    TerminateWithReport(CrashKind::InvalidParameter);
}
void AbortHandler(int) { TerminateWithReport(CrashKind::Abort); }

}

void bootstrap::InstallCrashHandler()
{
    bool expected = false;
    if (!g_installed.compare_exchange_strong(expected, true))
        return;
    PrepareCrashDirectories();
    SetUnhandledExceptionFilter(&UnhandledFilter);
    std::set_terminate(&TerminateHandler);
    _set_purecall_handler(&PureCallHandler);
    _set_invalid_parameter_handler(&InvalidParameterHandler);
    std::signal(SIGABRT, &AbortHandler);
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
}

bool bootstrap::WriteCrashLog(CrashKind kind, EXCEPTION_POINTERS* info) noexcept
{
    if (g_crashHandling.test_and_set(std::memory_order_acq_rel))
        return false;
    SYSTEMTIME time{};
    GetSystemTime(&time);
    const DWORD code = info && info->ExceptionRecord ? info->ExceptionRecord->ExceptionCode : 0;
    char report[512] = {};
    const int size = std::snprintf(report, sizeof(report),
        "%04u-%02u-%02uT%02u:%02u:%02uZ KevqDMA %s build=%s kind=%s code=0x%08lX pid=%lu tid=%lu\r\n",
        time.wYear, time.wMonth, time.wDay, time.wHour, time.wMinute, time.wSecond,
        KEVQDMA_VERSION_TAG, g_buildStamp, CrashLabel(kind), code,
        GetCurrentProcessId(), GetCurrentThreadId());
    if (size > 0 && size < static_cast<int>(sizeof(report))) {
        for (const auto& path : g_crashFiles) {
            if (!path[0])
                continue;
            app::platform::UniqueWinHandle file(CreateFileW(path, GENERIC_WRITE,
                FILE_SHARE_READ, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr));
            DWORD written = 0;
            if (file && WriteFile(file.Get(), report, static_cast<DWORD>(size), &written, nullptr) &&
                written == static_cast<DWORD>(size) && CloseHandle(file.Release())) {
                return true;
            }
        }
    }
    ReportToErrorHandle("[KevqDMA] Crash report could not be written.\r\n");
    return false;
}
