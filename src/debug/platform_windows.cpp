#include "platform.hpp"

#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "log.hpp"

namespace {

thread_local char s_thread_name[32];

}  // namespace

std::tm localTime(std::time_t time) {
    std::tm local = {};
    localtime_s(&local, &time);
    return local;
}

unsigned long processId() {
    return GetCurrentProcessId();
}

unsigned long threadId() {
    return GetCurrentThreadId();
}

const char* threadName() {
    if (s_thread_name[0] == '\0') {
        std::snprintf(s_thread_name, sizeof(s_thread_name), "%lu", GetCurrentThreadId());
    }
    return s_thread_name;
}

void nameThisThread(std::string_view name) {
    const std::size_t length = std::min(name.size(), sizeof(s_thread_name) - 1);
    std::memcpy(s_thread_name, name.data(), length);
    s_thread_name[length] = '\0';
    // Windows keeps it too, for debuggers, minidumps and the watchdog.
    wchar_t wide_name[sizeof(s_thread_name)] = {};
    MultiByteToWideChar(CP_UTF8, 0, s_thread_name, -1, wide_name, static_cast<int>(std::size(wide_name)));
    SetThreadDescription(GetCurrentThread(), wide_name);
}

bool debuggerAttached() {
    return IsDebuggerPresent() != FALSE;
}
