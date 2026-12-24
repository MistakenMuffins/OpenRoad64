// Crashes a copy of itself in every way we know, and checks the report of each crash.
//     crash_test             all of them
//     crash_test <kind>...   only these; the reports stay in crash_test_out beside the program
#include "quiet.hpp"
// After windows.h:
#include <dbghelp.h>
#include <intrin.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "debug/check.hpp"
#include "debug/crash.hpp"
#include "debug/log.hpp"

#define NOINLINE __declspec(noinline)

namespace {

// Logged just before each crash; the parent looks for this line and this number in the report.
#define ABOUT_TO_CRASH() LOG_INFO("test", "last words, the crash is on line {}", __LINE__ + 1)

int* volatile s_null = nullptr;
volatile int s_zero = 0;
volatile int s_sink = 0;

NOINLINE void crashNullWrite() {
    ABOUT_TO_CRASH();
    *s_null = 1;
}

NOINLINE void crashNullCall() {
    void (*volatile function)() = nullptr;
    ABOUT_TO_CRASH();
    function();
    s_sink = 1;  // so that the call above isn't turned into a jump
}

NOINLINE void crashDivideByZero() {
    ABOUT_TO_CRASH();
    s_sink = 1234 / s_zero;
}

NOINLINE void crashIllegalInstruction() {
    ABOUT_TO_CRASH();
    __ud2();
}

NOINLINE void crashBreakpoint() {
    ABOUT_TO_CRASH();
    __debugbreak();
}

NOINLINE int crashStackOverflow(int depth) {
    volatile char room[1000];
    room[0] = static_cast<char>(depth);
    if (depth == 0) {
        ABOUT_TO_CRASH();
    }
    return s_zero == 0 ? crashStackOverflow(depth + 1) + room[0] : 0;
}

NOINLINE void crashHeapCorruption() {
    char* const memory = static_cast<char*>(HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, 5000));
    ABOUT_TO_CRASH();
    HeapFree(GetProcessHeap(), 0, memory + 64);  // not where the piece starts
    s_sink = 1;
}

NOINLINE void crashThrow() {
    ABOUT_TO_CRASH();
    throw std::runtime_error("the bike has no wheels");
}

NOINLINE void crashThrowInNoexcept() noexcept {
    crashThrow();
}

class NastyException : public std::exception {
public:
    const char* what() const noexcept override {
        *s_null = 1;
        return "";
    }
};

NOINLINE void crashNastyException() {
    ABOUT_TO_CRASH();
    throw NastyException();
}

NOINLINE void crashTerminate() {
    ABOUT_TO_CRASH();
    std::terminate();
}

NOINLINE void crashAbort() {
    ABOUT_TO_CRASH();
    std::abort();
}

struct Base {
    Base() { callFunction(); }
    virtual ~Base() = default;
    NOINLINE void callFunction() { function(); }
    virtual void function() = 0;
};
struct Derived : Base {
    void function() override {}
};

NOINLINE void crashPureCall() {
    ABOUT_TO_CRASH();
    Derived derived;
    s_sink = 1;
}

NOINLINE void crashInvalidParameter() {
    ABOUT_TO_CRASH();
    s_sink = std::strtol("1", nullptr, 99);  // there is no base 99
}

NOINLINE void crashFailedCheck() {
    const int rider = 12;
    ABOUT_TO_CRASH();
    CHECK(rider < s_zero, "no such rider", rider);
}

LRESULT CALLBACK crashInWindow(HWND window, UINT message, WPARAM w, LPARAM l) {
    if (message == WM_CREATE) {
        ABOUT_TO_CRASH();
        *s_null = 1;
    }
    return DefWindowProcW(window, message, w, l);
}

// Windows itself calls the window's function here, and has been known to swallow crashes in it.
void crashWindowCallback() {
    WNDCLASSW window_class = {};
    window_class.lpfnWndProc = crashInWindow;
    window_class.lpszClassName = L"crash_test";
    RegisterClassW(&window_class);
    CreateWindowExW(0, L"crash_test", L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, nullptr, nullptr);
}

NOINLINE void crashInListener(const LogRecord&) {
    *s_null = 1;
}

// The log is locked while a listener runs, and stays so.
void crashLogLocked() {
    ABOUT_TO_CRASH();
    addLogListener(crashInListener);
    LOG_INFO("test", "goes to the listener");
}

void crashHeapLocked() {
    HeapLock(GetProcessHeap());
    crashNullWrite();
}

// As in a DLL that crashes while it is loaded.
void crashLoaderLocked() {
    using LockLoader = LONG(NTAPI*)(ULONG, ULONG*, ULONG_PTR*);
    const auto lock = reinterpret_cast<LockLoader>(
        reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "LdrLockLoaderLock")));
    ULONG_PTR cookie = 0;
    lock(0, nullptr, &cookie);
    crashNullWrite();
}

void crashManyThreads() {
    std::vector<std::thread> threads;
    for (int i = 0; i < 8; i++) {
        threads.emplace_back(crashNullWrite);
    }
    for (std::thread& thread : threads) {
        thread.join();
    }
}

// Ends the program at once by design; no handler in the program itself is asked.
NOINLINE void crashFastFail() {
    ABOUT_TO_CRASH();
    __fastfail(FAST_FAIL_FATAL_APP_EXIT);
}

struct Kind {
    const char* name;
    void (*run)();
    bool on_thread;
    const char* what;      // in the report; null: no report is expected
    const char* function;  // in the call stack, on the line that was logged; null: any line
    const char* caller = nullptr;
    bool has_dump = true;
};

void overflowStack() {
    s_sink = crashStackOverflow(0);
}

// The debug C library ends a thread's uncaught exception in std::terminate and doesn't pass on
// which exception it was. The call stack still shows the throw.
#ifdef _DEBUG
constexpr const char* THREAD_THROW = "std::terminate";
#else
constexpr const char* THREAD_THROW = "class std::runtime_error: the bike has no wheels";
#endif

const Kind KINDS[] = {
    {"null_write", crashNullWrite, false, "access violation (0xc0000005), writing address 0x0", "crashNullWrite"},
    {"null_write_thread", crashNullWrite, true, "access violation (0xc0000005), writing address 0x0", "crashNullWrite"},
    {"null_call", crashNullCall, false, "running code at address 0x0", "crashNullCall"},
    {"divide_by_zero", crashDivideByZero, false, "integer division by zero", "crashDivideByZero"},
    {"illegal_instruction", crashIllegalInstruction, false, "illegal instruction", "crashIllegalInstruction"},
    {"breakpoint", crashBreakpoint, false, "breakpoint without a debugger", "crashBreakpoint"},
    {"stack_overflow", overflowStack, false, "stack overflow", nullptr, "crashStackOverflow"},
    {"stack_overflow_thread", overflowStack, true, "stack overflow", nullptr, "crashStackOverflow"},
    {"heap_corruption", crashHeapCorruption, false, "heap corruption", "crashHeapCorruption"},
    {"throw", crashThrow, false, "uncaught C++ exception, class std::runtime_error: the bike has no wheels", "crashThrow"},
    {"throw_thread", crashThrow, true, THREAD_THROW, "crashThrow"},
    {"throw_noexcept", crashThrowInNoexcept, false, "class std::runtime_error: the bike", "crashThrow"},
    {"throw_nasty", crashNastyException, false, "NastyException", "crashNastyException"},
    {"terminate", crashTerminate, false, "std::terminate", "crashTerminate"},
    {"terminate_thread", crashTerminate, true, "std::terminate", "crashTerminate"},
    {"abort", crashAbort, false, "abort() was called", "crashAbort"},
    {"abort_thread", crashAbort, true, "abort() was called", "crashAbort"},
    {"pure_call", crashPureCall, false, "pure virtual function call", "crashPureCall"},
    {"pure_call_thread", crashPureCall, true, "pure virtual function call", "crashPureCall"},
    {"invalid_parameter", crashInvalidParameter, false, "invalid parameter", "crashInvalidParameter"},
    {"invalid_parameter_thread", crashInvalidParameter, true, "invalid parameter", "crashInvalidParameter"},
    {"failed_check", crashFailedCheck, false, "CHECK(rider < s_zero) failed: no such rider; rider = 12", "crashFailedCheck"},
    {"window_callback", crashWindowCallback, false, "access violation", "crashInWindow"},
    {"log_locked", crashLogLocked, false, "access violation", nullptr, "crashInListener"},
    {"heap_locked", crashHeapLocked, false, "access violation", "crashNullWrite"},
    // Windows' own function for minidumps waits for the loader, so only the report can be made.
    {"loader_locked", crashLoaderLocked, false, "access violation", "crashNullWrite", nullptr, false},
    {"many_threads", crashManyThreads, false, "access violation", "crashNullWrite"},
    {"message", crashNullWrite, false, "access violation", "crashNullWrite"},
    {"fast_fail", crashFastFail, false, nullptr, nullptr},
};

// Stands in for the message box, which would pop up and play a sound: writes the text to a file.
std::filesystem::path s_message_file;
void saveMessage(const wchar_t* title, const wchar_t* text) {
    std::ofstream(s_message_file, std::ios::binary)
        << std::filesystem::path(title).string() << '\n' << std::filesystem::path(text).string();
}

int runChild(const Kind& kind, const std::filesystem::path& folder) {
    CrashSettings settings;
    settings.folder = folder;
    settings.program_version = "crash_test 1.0";
    settings.show_message = saveMessage;
    if (std::strcmp(kind.name, "message") == 0) {
        s_message_file = folder / "message.txt";
        settings.message_title = "Open Road 64 test";
        settings.message_text = "The game crashed. The report is here:";
    }
    installCrashHandler(settings);
    startLog({folder});
    setLogStep(1234);
    setLogState("race");
    nameThisThread("main");
    if (kind.on_thread) {
        std::thread([&kind] {
            nameThisThread("helper");
            kind.run();
        }).join();
    } else {
        kind.run();
    }
    return 0;  // it should have crashed
}

// --- The parent ---

std::string readFile(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), {}};
}

// Whether a debugger would find an exception and the thread it happened in.
bool isGoodDump(std::string dump) {
    MINIDUMP_DIRECTORY* directory = nullptr;
    void* stream = nullptr;
    ULONG size = 0;
    if (!dump.starts_with("MDMP") ||
        !MiniDumpReadDumpStream(dump.data(), ExceptionStream, &directory, &stream, &size)) {
        return false;
    }
    const auto& exception = *static_cast<const MINIDUMP_EXCEPTION_STREAM*>(stream);
    if (exception.ExceptionRecord.ExceptionCode == 0 ||
        !MiniDumpReadDumpStream(dump.data(), ThreadListStream, &directory, &stream, &size)) {
        return false;
    }
    const auto& threads = *static_cast<const MINIDUMP_THREAD_LIST*>(stream);
    for (ULONG i = 0; i < threads.NumberOfThreads; i++) {
        if (threads.Threads[i].ThreadId == exception.ThreadId) {
            return true;
        }
    }
    return false;
}

// Returns what is wrong, or nothing.
std::string checkReport(const Kind& kind, const std::filesystem::path& folder) {
    std::vector<std::filesystem::path> crashes;
    for (const auto& entry : std::filesystem::directory_iterator(folder)) {
        if (entry.is_directory()) {
            crashes.push_back(entry.path());
        }
    }
    if (kind.what == nullptr) {
        return crashes.empty() ? "" : "there is a report, which wasn't expected";
    }
    if (crashes.size() != 1) {
        return std::format("{} crash folders", crashes.size());
    }
    const std::string report = readFile(crashes[0] / "report.txt");
    const std::string dump = readFile(crashes[0] / "crash.dmp");
    const auto has = [&report](const std::string& text) { return report.find(text) != std::string::npos; };

    const std::string marker = "last words, the crash is on line ";
    const std::size_t last_words = report.find(marker);
    if (last_words == std::string::npos) {
        return "the last log line is missing";
    }
    const int line = std::atoi(report.c_str() + last_words + marker.size());
    const std::size_t stack = report.find("Call stack");
    const std::string top = report.substr(0, stack);
    if (top.find(kind.what) == std::string::npos) {
        return "wrong kind: " + top;
    }
    if (kind.function != nullptr && !has(std::format("{} (crash_test.cpp:{})", kind.function, line))) {
        return std::format("{} on line {} isn't in the call stack", kind.function, line);
    }
    if (kind.caller != nullptr && !has(std::format("{} (crash_test.cpp:", kind.caller))) {
        return std::format("{} isn't in the call stack", kind.caller);
    }
    if (!has("Step:     1234\n") || !has("State:    race\n") || !has("Version:  crash_test 1.0\n")) {
        return "step, state or version is wrong";
    }
    if (std::strcmp(kind.name, "many_threads") != 0 && !has(kind.on_thread ? "Thread:   helper (" : "Thread:   main (")) {
        return "wrong thread";
    }
    if (isGoodDump(dump) != kind.has_dump) {
        return kind.has_dump ? "no good minidump" : "there is a minidump, which wasn't expected";
    }
    return "";
}

std::string testKind(const Kind& kind, const std::filesystem::path& out_folder, double& seconds, DWORD& exit_code) {
    const std::filesystem::path folder = out_folder / kind.name;
    std::filesystem::remove_all(folder);
    std::filesystem::create_directories(folder);

    wchar_t program[1024];
    GetModuleFileNameW(nullptr, program, static_cast<DWORD>(std::size(program)));
    std::wstring command = L"\"" + std::wstring(program) + L"\" --child " +
                           std::filesystem::path(kind.name).wstring() + L" \"" + folder.wstring() + L"\"";
    STARTUPINFOW startup = {};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process = {};
    const ULONGLONG start = GetTickCount64();
    if (!CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &startup,
                        &process)) {
        return "could not start";
    }
    const DWORD waited = WaitForSingleObject(process.hProcess, 50'000);
    seconds = static_cast<double>(GetTickCount64() - start) / 1000.0;
    GetExitCodeProcess(process.hProcess, &exit_code);
    if (waited != WAIT_OBJECT_0) {
        TerminateProcess(process.hProcess, 1);
    }
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    if (waited != WAIT_OBJECT_0) {
        return "hangs";
    }
    const std::string message = readFile(folder / "message.txt");
    const bool wants_message = std::strcmp(kind.name, "message") == 0;
    const std::string expected =
        "Open Road 64 test\nThe game crashed. The report is here:\n\n" + folder.string() + "\\crash_";
    if (wants_message ? !message.starts_with(expected) : !message.empty()) {
        return "wrong message: " + message;
    }
    return checkReport(kind, folder);
}

}  // namespace

int main(int argc, char** argv) {
    keepErrorsQuiet();
    if (argc == 4 && std::strcmp(argv[1], "--child") == 0) {
        for (const Kind& kind : KINDS) {
            if (std::strcmp(kind.name, argv[2]) == 0) {
                return runChild(kind, argv[3]);
            }
        }
        return 1;
    }
    std::vector<const Kind*> wanted;
    for (const Kind& kind : KINDS) {
        bool named = argc == 1;
        for (int i = 1; i < argc; i++) {
            named = named || std::strcmp(argv[i], kind.name) == 0;
        }
        if (named) {
            wanted.push_back(&kind);
        }
    }
    const std::filesystem::path out_folder =
        std::filesystem::absolute(argv[0]).parent_path() / "crash_test_out";
    std::mutex lock;
    std::size_t next = 0;
    int failures = 0;
    std::vector<std::thread> workers;
    for (int i = 0; i < 4; i++) {
        workers.emplace_back([&] {
            std::unique_lock guard(lock);
            while (next < wanted.size()) {
                const Kind& kind = *wanted[next++];
                guard.unlock();
                double seconds = 0.0;
                DWORD exit_code = 0;
                const std::string problem = testKind(kind, out_folder, seconds, exit_code);
                guard.lock();
                std::printf("%-4s  %-25s %5.1f s  exit code %08lx  %s\n", problem.empty() ? "ok" : "FAIL", kind.name,
                            seconds, exit_code, problem.c_str());
                failures += problem.empty() ? 0 : 1;
            }
        });
    }
    for (std::thread& worker : workers) {
        worker.join();
    }
    std::printf("%d of %zu failed\n", failures, wanted.size());
    return failures == 0 && !wanted.empty() ? 0 : 1;
}
