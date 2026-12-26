#pragma once

struct _EXCEPTION_POINTERS;

namespace bootstrap {

enum class CrashKind { StructuredException, Terminate, PureCall, InvalidParameter, Abort, Main, Startup };

void InstallCrashHandler();
bool WriteCrashLog(CrashKind kind, struct _EXCEPTION_POINTERS* info = nullptr) noexcept;

}
