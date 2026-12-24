// For test programs that crash on purpose: no boxes and no sounds from Windows or the C library.
#pragma once

#define NOMINMAX
#include <windows.h>
// After windows.h:
#include <crtdbg.h>

#include <cstdlib>

// Only changes this process and the ones it starts, not the system's settings.
inline void keepErrorsQuiet() {
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
    _set_error_mode(_OUT_TO_STDERR);
    _CrtSetReportMode(_CRT_WARN, _CRTDBG_MODE_DEBUG);
    _CrtSetReportMode(_CRT_ERROR, _CRTDBG_MODE_DEBUG);
    _CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_DEBUG);
}
