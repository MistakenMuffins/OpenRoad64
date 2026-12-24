// How it works: the thread that crashed does almost nothing. It wakes a thread that was made
// beforehand, which has a healthy stack, and waits. That thread first saves a short report that
// needs neither heap nor dbghelp, then the riskier parts: call stack and minidump. If one of those
// crashes too, the next goes on; if one hangs, the crashed thread ends the program after a while.
#include "crash.hpp"

#define NOMINMAX
#include <windows.h>
// After windows.h:
#include <crtdbg.h>
#include <dbghelp.h>

#include <atomic>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <typeinfo>

#include "callstack.hpp"
#include "platform.hpp"

namespace {

constexpr DWORD HEAP_CORRUPTION = 0xC0000374;
constexpr DWORD CPP_EXCEPTION = 0xE06D7363;
constexpr DWORD OWN_CRASH = 0xE0523634;  // for crashes that aren't exceptions, such as abort()
constexpr DWORD HEAP_TIMEOUT = 3'000;
constexpr DWORD SAVE_TIMEOUT = 30'000;
constexpr DWORD BOX_TIMEOUT = 5'000;
constexpr int LOG_LINES = 60;
constexpr ULONG CRASH_STACK_BYTES = 32 * 1024;

// What the crashed thread leaves for the crash thread.
struct Crash {
    EXCEPTION_POINTERS* exception = nullptr;
    DWORD thread_id = 0;
    const char* thread_name = "";
    std::uint64_t step = 0;
    char state[64] = "";
    char what[512] = "";  // empty: the exception's code tells
};
Crash s_crash;

// Everything is made when the handler is installed.
std::atomic<DWORD> s_crashed_thread = 0;
DWORD s_crash_thread = 0;
HANDLE s_crash_happened = nullptr;
HANDLE s_report_saved = nullptr;
HANDLE s_box_closed = nullptr;
wchar_t s_reports_folder[1024];
wchar_t s_crash_folder[1100];
wchar_t s_message_title[256];
wchar_t s_message_text[1024];
void (*s_show_message)(const wchar_t* title, const wchar_t* text) = nullptr;
char s_version[128];
char s_report_memory[256 * 1024];
char s_stack_memory[64 * 1024];
char s_log_memory[64 * 1024];
TextBuffer s_stack(s_stack_memory, sizeof(s_stack_memory));

// --- On the crash thread ---

const char* exceptionName(DWORD code) {
    switch (code) {
    case EXCEPTION_ACCESS_VIOLATION: return "access violation";
    case EXCEPTION_STACK_OVERFLOW: return "stack overflow";
    case EXCEPTION_INT_DIVIDE_BY_ZERO: return "integer division by zero";
    case EXCEPTION_INT_OVERFLOW: return "integer overflow in a division";
    case EXCEPTION_ILLEGAL_INSTRUCTION: return "illegal instruction";
    case EXCEPTION_PRIV_INSTRUCTION: return "privileged instruction";
    case EXCEPTION_DATATYPE_MISALIGNMENT: return "misaligned memory access";
    case EXCEPTION_IN_PAGE_ERROR: return "a file in memory could not be read";
    case EXCEPTION_BREAKPOINT: return "breakpoint without a debugger";
    case EXCEPTION_FLT_DIVIDE_BY_ZERO: return "float division by zero";
    case EXCEPTION_FLT_INVALID_OPERATION: return "invalid float operation";
    case EXCEPTION_FLT_OVERFLOW: return "float overflow";
    case HEAP_CORRUPTION: return "heap corruption (the damage was done earlier)";
    case CPP_EXCEPTION: return "uncaught C++ exception";
    default: return "exception";
    }
}

void addWhatHappened(TextBuffer& out) {
    if (s_crash.what[0] != '\0') {
        out.add("{}", static_cast<const char*>(s_crash.what));
        return;
    }
    const EXCEPTION_RECORD& record = *s_crash.exception->ExceptionRecord;
    out.add("{} ({:#x})", exceptionName(record.ExceptionCode), record.ExceptionCode);
    if (record.ExceptionCode == EXCEPTION_ACCESS_VIOLATION && record.NumberParameters >= 2) {
        const ULONG_PTR kind = record.ExceptionInformation[0];
        const char* const action = kind == 0 ? "reading" : kind == 1 ? "writing" : "running code at";
        out.add(", {} address {:#x}", action, record.ExceptionInformation[1]);
    }
}

// Writes the whole report again each time, so that whatever happens next, a good one is there.
void saveReport() {
    static TextBuffer report(s_report_memory, sizeof(s_report_memory));
    static const std::size_t log_length = copyRecentLog(s_log_memory, sizeof(s_log_memory), LOG_LINES);
    static const SYSTEMTIME time = [] {
        SYSTEMTIME now = {};
        GetLocalTime(&now);
        return now;
    }();
    report.clear();
    report.add("Crash report\n\nWhat:     ");
    addWhatHappened(report);
    report.add("\nThread:   {} ({})\n", s_crash.thread_name, s_crash.thread_id);
    report.add("Step:     {}\nState:    {}\n", s_crash.step, static_cast<const char*>(s_crash.state));
    report.add("Version:  {}\n", static_cast<const char*>(s_version));
    report.add("Time:     {:04}-{:02}-{:02} {:02}:{:02}:{:02}\n", time.wYear, time.wMonth, time.wDay, time.wHour,
               time.wMinute, time.wSecond);
    report.add("\nCall stack, innermost first:\n{}", s_stack.text());
    if (s_stack.text().empty()) {
        report.add("  could not be read; see crash.dmp. The crash was at {}\n",
                   s_crash.exception->ExceptionRecord->ExceptionAddress);
    }
    report.add("\nLast log lines:\n{}", std::string_view(s_log_memory, log_length));

    wchar_t path[1200];
    std::swprintf(path, std::size(path), L"%ls\\report.txt", s_crash_folder);
    const HANDLE file =
        CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file != INVALID_HANDLE_VALUE) {
        DWORD written = 0;
        WriteFile(file, report.text().data(), static_cast<DWORD>(report.text().size()), &written, nullptr);
        CloseHandle(file);
    }
}

void makeFolder() {
    SYSTEMTIME time = {};
    GetLocalTime(&time);
    CreateDirectoryW(s_reports_folder, nullptr);
    std::swprintf(s_crash_folder, std::size(s_crash_folder), L"%ls\\crash_%04d-%02d-%02d_%02d-%02d-%02d_%lu",
                  s_reports_folder, time.wYear, time.wMonth, time.wDay, time.wHour, time.wMinute, time.wSecond,
                  GetCurrentProcessId());
    CreateDirectoryW(s_crash_folder, nullptr);
}

// Calls throw_again, which throws the exception that ended the program, to find out what it was.
template <typename ThrowAgain>
void describeCppException(char* out, std::size_t size, const char* start, ThrowAgain throw_again) {
    try {
        throw_again();
        std::snprintf(out, size, "%s", start);
    } catch (const std::exception& exception) {
        std::snprintf(out, size, "%s, %s", start, typeid(exception).name());
        // Last, because what() may crash.
        const std::size_t used = std::strlen(out);
        std::snprintf(out + used, size - used, ": %s", exception.what());
    } catch (...) {
        std::snprintf(out, size, "%s, not a std::exception", start);
    }
}

void describeUncaughtException() {
    const EXCEPTION_RECORD& record = *s_crash.exception->ExceptionRecord;
    if (record.ExceptionCode != CPP_EXCEPTION) {
        return;
    }
    // Through a pointer, as the compiler takes it that Windows' own functions never throw.
    static const auto volatile raise_exception = &RaiseException;
    describeCppException(s_crash.what, sizeof(s_crash.what), "uncaught C++ exception", [&record] {
        raise_exception(record.ExceptionCode, record.ExceptionFlags, record.NumberParameters,
                        record.ExceptionInformation);
    });
}

void readCallStack() {
    addCrashedCallStack(s_stack, s_crash.exception->ContextRecord);
}

void saveMinidump() {
    wchar_t path[1200];
    std::swprintf(path, std::size(path), L"%ls\\crash.dmp", s_crash_folder);
    const HANDLE file = CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        return;
    }
    MINIDUMP_EXCEPTION_INFORMATION exception = {s_crash.thread_id, s_crash.exception, FALSE};
    const auto type = static_cast<MINIDUMP_TYPE>(MiniDumpWithThreadInfo | MiniDumpWithIndirectlyReferencedMemory |
                                                 MiniDumpWithUnloadedModules);
    MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), file, type, &exception, nullptr, nullptr);
    CloseHandle(file);
}

void logCrash() {
    char memory[1024];
    TextBuffer text(memory, sizeof(memory));
    text.add("the program crashed: ");
    addWhatHappened(text);
    writeUrgentLog("crash", text.text());
}

void showMessage() {
    if (s_message_text[0] == L'\0') {
        return;
    }
    static wchar_t text[2200];
    std::swprintf(text, std::size(text), L"%ls\n\n%ls", s_message_text, s_crash_folder);
    if (s_show_message != nullptr) {
        s_show_message(s_message_title, text);
        return;
    }
    MessageBoxW(nullptr, text, s_message_title, MB_OK | MB_ICONERROR | MB_SETFOREGROUND | MB_TOPMOST);
}

// Runs one step. If it crashes too, the steps after it still happen.
void runGuarded(void (*step)()) {
    __try {
        step();
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

DWORD WINAPI crashThread(void*) {
    nameThisThread("crash handler");
    WaitForSingleObject(s_crash_happened, INFINITE);
    runGuarded(makeFolder);
    runGuarded(saveReport);
    runGuarded(describeUncaughtException);
    runGuarded(readCallStack);
    runGuarded(saveReport);
    runGuarded(saveMinidump);
    SetEvent(s_report_saved);
    runGuarded(logCrash);
    runGuarded(showMessage);
    SetEvent(s_box_closed);
    return 0;
}

// --- On the thread that crashed ---

BOOL CALLBACK foundWindow(HWND, LPARAM found) {
    *reinterpret_cast<bool*>(found) = true;
    return FALSE;
}

bool messageIsOpen() {
    bool found = false;
    EnumThreadWindows(s_crash_thread, foundWindow, reinterpret_cast<LPARAM>(&found));
    return found;
}

// True on the first call. Other threads that crash meanwhile stop here until the program ends.
bool claimCrash() {
    const DWORD this_thread = GetCurrentThreadId();
    if (this_thread == s_crash_thread) {
        // Nothing left that could handle this. What was saved so far stays.
        TerminateProcess(GetCurrentProcess(), OWN_CRASH);
    }
    DWORD crashed_thread = 0;
    if (s_crashed_thread.compare_exchange_strong(crashed_thread, this_thread)) {
        s_crash.thread_id = this_thread;
        s_crash.thread_name = threadName();
        s_crash.step = logStep();
        strncpy_s(s_crash.state, logState(), _TRUNCATE);
        return true;
    }
    if (crashed_thread != this_thread) {
        Sleep(INFINITE);
    }
    return false;  // crashed again while describing the first crash
}

[[noreturn]] void finishCrash(EXCEPTION_POINTERS* exception) {
    s_crash.exception = exception;
    SetEvent(s_crash_happened);
    if (WaitForSingleObject(s_report_saved, HEAP_TIMEOUT) == WAIT_TIMEOUT) {
        // Probably this thread crashed inside malloc() or free() and still has the heap locked, and
        // even opening a file needs the heap. If that wasn't it, the program is lost anyway.
        HeapUnlock(GetProcessHeap());
    }
    if (WaitForSingleObject(s_report_saved, SAVE_TIMEOUT) == WAIT_OBJECT_0) {
        // The player may leave the message open as long as they like, but if it never appeared
        // because something in it hangs, don't leave an invisible program behind.
        while (WaitForSingleObject(s_box_closed, BOX_TIMEOUT) == WAIT_TIMEOUT && messageIsOpen()) {
        }
    }
    TerminateProcess(GetCurrentProcess(), exception->ExceptionRecord->ExceptionCode);
    std::abort();  // never reached
}

// For crashes that aren't exceptions. Not inlined, so call stacks look the same in every build.
[[noreturn]] __declspec(noinline) void crashHere(const char* what) {
    if (claimCrash()) {
        strncpy_s(s_crash.what, what, _TRUNCATE);
    }
    // Static, as after a stack overflow there is little room.
    static CONTEXT context;
    static EXCEPTION_RECORD record;
    static EXCEPTION_POINTERS exception = {&record, &context};
    RtlCaptureContext(&context);
    record.ExceptionCode = OWN_CRASH;
    record.ExceptionAddress = reinterpret_cast<void*>(context.Rip);
    finishCrash(&exception);
}

LONG WINAPI onException(EXCEPTION_POINTERS* exception) {
    claimCrash();
    finishCrash(exception);
}

// Heap corruption ends the program without asking onException(), but this is called before.
LONG CALLBACK onFirstChance(EXCEPTION_POINTERS* exception) {
    if (exception->ExceptionRecord->ExceptionCode == HEAP_CORRUPTION) {
        onException(exception);
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

void onTerminate() {
    char what[sizeof(s_crash.what)];
    describeCppException(what, sizeof(what), "std::terminate", [] {
        if (const std::exception_ptr exception = std::current_exception()) {
            std::rethrow_exception(exception);
        }
    });
    crashHere(what);
}

void onAbort(int) {
    crashHere("abort() was called");
}

void onPureCall() {
    crashHere("pure virtual function call");
}

void onInvalidParameter(const wchar_t*, const wchar_t*, const wchar_t*, unsigned, std::uintptr_t) {
    crashHere("invalid parameter for a C library function");
}

// Some things are set per thread.
void prepareThread() {
    // Room for the handler to run in after a stack overflow.
    ULONG bytes = CRASH_STACK_BYTES;
    SetThreadStackGuarantee(&bytes);
    std::set_terminate(onTerminate);
}

void NTAPI onThreadEvent(void*, DWORD reason, void*) {
    if (reason == DLL_THREAD_ATTACH && s_crash_thread != 0) {
        prepareThread();
    }
}

void copyWide(wchar_t* out, std::size_t size, const std::string& text) {
    if (MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, out, static_cast<int>(size)) == 0) {
        out[size - 1] = L'\0';  // too long: cut off
    }
}

}  // namespace

// Windows calls every function in this section of the program when a thread starts, also for
// threads made by libraries. The two pragmas keep the linker from dropping it.
#pragma comment(linker, "/include:_tls_used")
#pragma comment(linker, "/include:g_crash_thread_event")
#pragma section(".CRT$XLC", long, read)
extern "C" __declspec(allocate(".CRT$XLC")) const PIMAGE_TLS_CALLBACK g_crash_thread_event = onThreadEvent;

void installCrashHandler(const CrashSettings& settings) {
    if (s_crash_thread != 0) {
        return;
    }
    std::error_code error;
    std::filesystem::create_directories(settings.folder, error);
    wcsncpy_s(s_reports_folder, std::filesystem::absolute(settings.folder, error).c_str(), _TRUNCATE);
    copyWide(s_message_title, std::size(s_message_title), settings.message_title);
    copyWide(s_message_text, std::size(s_message_text), settings.message_text);
    s_show_message = settings.show_message;
    strncpy_s(s_version, settings.program_version.c_str(), _TRUNCATE);
    prepareCallStacks();
    // MiniDumpWriteDump() loads this DLL, which must not have to happen after a crash.
    LoadLibraryExW(L"dbgcore.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);

    s_crash_happened = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    s_report_saved = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    s_box_closed = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    CloseHandle(CreateThread(nullptr, 0, crashThread, nullptr, 0, &s_crash_thread));

    prepareThread();
    SetUnhandledExceptionFilter(onException);
    AddVectoredExceptionHandler(1, onFirstChance);
    std::signal(SIGABRT, onAbort);
    _set_purecall_handler(onPureCall);
    _set_invalid_parameter_handler(onInvalidParameter);
    // Otherwise the C library shows boxes of its own first.
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
    _set_error_mode(_OUT_TO_STDERR);
    _CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_DEBUG);
    _CrtSetReportMode(_CRT_ERROR, _CRTDBG_MODE_DEBUG);
}

void crashNow(const char* what) {
    crashHere(what);
}
