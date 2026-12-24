// Tests the log, the checks and the watchdog, and measures what a log line and a CHECK cost.
//     debug_test             everything
//     debug_test --child x   what a debugger test runs in a second process
#include "quiet.hpp"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <limits>
#include <string>
#include <thread>
#include <vector>

#include "debug/check.hpp"
#include "debug/log.hpp"
#include "debug/watchdog.hpp"

namespace {

int s_failures = 0;

void expect(bool good, const char* what) {
    std::printf("%-4s  %s\n", good ? "ok" : "FAIL", what);
    s_failures += good ? 0 : 1;
}

void waitSeconds(double seconds) {
    std::this_thread::sleep_for(std::chrono::duration<double>(seconds));
}

std::vector<std::filesystem::path> filesIn(const std::filesystem::path& folder) {
    std::vector<std::filesystem::path> files;
    for (const auto& entry : std::filesystem::directory_iterator(folder)) {
        files.push_back(entry.path());
    }
    return files;
}

// All log files in the folder, one after the other.
std::string readLogs(const std::filesystem::path& folder) {
    std::string text;
    for (const std::filesystem::path& path : filesIn(folder)) {
        std::ifstream file(path, std::ios::binary);
        text.append(std::istreambuf_iterator<char>(file), {});
    }
    return text;
}

int count(const std::string& text, const std::string& part) {
    int found = 0;
    for (std::size_t at = text.find(part); at != std::string::npos; at = text.find(part, at + part.size())) {
        found++;
    }
    return found;
}

std::filesystem::path emptyFolder(const char* name) {
    const std::filesystem::path folder = std::filesystem::path("debug_test_out") / name;
    std::filesystem::remove_all(folder);
    std::filesystem::create_directories(folder);
    return folder;
}

void testLines() {
    const std::filesystem::path folder = emptyFolder("lines");
    LOG_INFO("test", "logged before the file was open");
    startLog({folder});
    setLogStep(77);
    setLogState("menu");
    nameThisThread("main");
    std::string heard;
    const int listener = addLogListener([&heard](const LogRecord& record) {
        heard += record.message;
        LOG_INFO("console", "logged by a listener");
    });
    LOG_WARNING("gfx", "texture {} is {} pixels", 5, 640);
    removeLogListener(listener);
    setLogLevel(LOG_LEVEL_WARNING);
    LOG_INFO("gfx", "below the level");
    setLogLevel(LOG_LEVEL_DEBUG);
    // Read while the log is still open: every line must already be in the file.
    const std::string text = readLogs(folder);
    expect(count(text, "logged before the file was open") == 1, "lines from before startLog() are kept");
    expect(count(text, " WARN  step 77 menu [main] gfx: texture 5 is 640 pixels  (debug_test.cpp:") == 1,
           "a line has level, step, state, thread, category and place, and is in the file at once");
    expect(heard == "texture 5 is 640 pixels" && count(text, "logged by a listener") == 1,
           "a listener gets the line, and may log without being called for that");
    expect(count(text, "below the level") == 0, "lines below the level are skipped");
    stopLog();
}

void testThreads() {
    constexpr int THREADS = 8;
    constexpr int LINES = 5000;
    const std::filesystem::path folder = emptyFolder("threads");
    startLog({folder});
    std::vector<std::thread> threads;
    for (int thread = 0; thread < THREADS; thread++) {
        threads.emplace_back([thread] {
            for (int line = 0; line < LINES; line++) {
                LOG_INFO("net", "<thread {} line {}>", thread, line);
            }
        });
    }
    for (std::thread& thread : threads) {
        thread.join();
    }
    stopLog();
    // Every line must be whole, and each thread's lines must be there in order.
    const std::string text = readLogs(folder);
    int next_line[THREADS] = {};
    int lines = 0;
    bool good = true;
    for (std::size_t start = 0; start < text.size();) {
        const std::size_t end = text.find('\n', start);
        const std::string line = text.substr(start, end - start);
        start = end + 1;
        if (line.find("] net: ") == std::string::npos) {
            continue;  // from before startLog()
        }
        lines++;
        int thread = -1;
        int number = -1;
        const std::size_t message = line.find('<');
        good = good && message != std::string::npos && line.ends_with(")") && count(line, "<") == 1 &&
               sscanf_s(line.c_str() + message, "<thread %d line %d>", &thread, &number) == 2 && thread >= 0 &&
               thread < THREADS && number == next_line[thread]++;
    }
    std::printf("      %d lines from %d threads\n", lines, THREADS);
    expect(good && lines == THREADS * LINES, "threads logging at once: no lost or mixed lines");
}

void testFiles() {
    const std::filesystem::path folder = emptyFolder("files");
    for (int day = 1; day <= 6; day++) {
        std::ofstream(folder / std::format("log_2020-01-0{}_00-00-00_1_001.txt", day)) << "old";
    }
    std::ofstream(folder / "notes.txt") << "not a log";
    LogSettings settings;
    settings.folder = folder;
    settings.files_kept = 4;
    startLog(settings);
    expect(filesIn(folder).size() == 5 && std::filesystem::exists(folder / "log_2020-01-04_00-00-00_1_001.txt") &&
               !std::filesystem::exists(folder / "log_2020-01-03_00-00-00_1_001.txt") &&
               std::filesystem::exists(folder / "notes.txt"),
           "only the newest files are kept, and other files are left alone");
    stopLog();
    settings.max_file_bytes = 100'000;
    startLog(settings);
    for (int i = 0; i < 10'000; i++) {
        LOG_INFO("test", "a line to fill files with, number {}", i);
    }
    stopLog();
    bool fits = true;
    for (const std::filesystem::path& path : filesIn(folder)) {
        fits = fits && std::filesystem::file_size(path) <= settings.max_file_bytes;
    }
    expect(fits && filesIn(folder).size() == 5 && count(readLogs(folder), "number 9999") == 1,
           "a full file goes on in a new one, and old ones are deleted then too");
}

void testRepeats() {
    const std::filesystem::path folder = emptyFolder("repeats");
    startLog({folder});
    const auto start = std::chrono::steady_clock::now();
    int sent = 0;
    while (std::chrono::steady_clock::now() - start < std::chrono::milliseconds(2500)) {
        LOG_WARNING("lua", "same message");  // two that take turns, as in a loop that fails
        LOG_WARNING("lua", "other message");
        sent++;
        waitSeconds(0.001);
    }
    stopLog();
    const std::string text = readLogs(folder);
    int counted = 0;
    const std::string end = " more times) same message";
    for (std::size_t at = text.find(end); at != std::string::npos; at = text.find(end, at + 1)) {
        counted += std::atoi(text.c_str() + text.rfind('(', at) + 1);
    }
    const int lines = count(text, "same message");
    std::printf("      sent %d times, %d lines, %d counted\n", sent, lines, counted);
    expect(lines <= 4 && counted + 1 == sent, "a repeated message is counted, and none is missing");
}

void testChecks() {
    const std::filesystem::path folder = emptyFolder("checks");
    startLog({folder});
    setStopOnFailedCheck(false);
    const float speed = std::numeric_limits<float>::quiet_NaN();
    const float lean = 0.5f;
    const int rider = 12;
    for (int i = 0; i < 100; i++) {
        CHECK(rider < 4, "no such rider", rider, std::max(rider, 3));
    }
    CHECK(rider == 12, "must not fire");
    CHECK_FINITE(speed, lean);
    CHECK_FINITE(lean);
    CHECK_FINITE(1.0 / static_cast<double>(lean - 0.5f));
    const std::string text = readLogs(folder);
    expect(count(text, "check: CHECK(rider < 4) failed: no such rider; rider = 12; std::max(rider, 3) = 12") == 7,
           "a CHECK that fails 100 times is logged 7 times, with its values");
    expect(count(text, "] check: ") == 9, "passing checks log nothing");
    expect(count(text, "   0  `anonymous namespace'::testChecks (debug_test.cpp:") +
                   count(text, "   0  testChecks (debug_test.cpp:") == 9,
           "the call stack starts at the CHECK");
    expect(count(text, "CHECK(finite) failed: NaN or infinity; speed = nan; lean = 0.5") == 1 &&
               count(text, " = inf") == 1,
           "CHECK_FINITE finds NaN and infinity, and names the values");
    stopLog();
}

__declspec(noinline) void hangHere(double seconds) {
    waitSeconds(seconds);
}

void testWatchdog() {
    const std::filesystem::path folder = emptyFolder("watchdog");
    startLog({folder});
    std::atomic<bool> done = false;
    std::thread other([&done] {
        nameThisThread("physics");
        while (!done) {
            waitSeconds(0.01);
        }
    });
    startWatchdog(1.0);
    for (int i = 0; i < 20; i++) {
        reportAlive();
        waitSeconds(0.1);
    }
    expect(count(readLogs(folder), "watchdog: ") == 0, "the watchdog is silent while the loop runs");
    hangHere(2.5);
    const std::string frozen = readLogs(folder);
    reportAlive();
    waitSeconds(0.3);
    const std::string after = readLogs(folder);
    stopWatchdog();
    done = true;
    other.join();
    stopLog();
    expect(count(frozen, "the main loop has been frozen for") == 1, "a freeze is logged once, while it lasts");
    expect(count(frozen, "hangHere (debug_test.cpp:") == 1 && count(frozen, " main\n") == 1 &&
               count(frozen, " physics\n") == 1,
           "with the call stacks of all threads");
    expect(count(after, "the main loop goes on after") == 1, "and it is logged when the loop goes on");
}

// --- With a debugger ---

int runChild(const char* what) {
    startLog({std::filesystem::path("debug_test_out") / what});
    if (std::strcmp(what, "debugger_break") == 0) {
        const int rider = 12;
        CHECK(rider < 4, "no such rider", rider);
        LOG_INFO("test", "went on");
    } else {
        startWatchdog(1.0);
        for (int i = 0; i < 20; i++) {
            reportAlive();
            if (i == 10) {
                OutputDebugStringA("pause here");
            }
            waitSeconds(0.05);
        }
        LOG_INFO("test", "went on");
        stopWatchdog();
    }
    stopLog();
    return 0;
}

// Starts a child with this process as its debugger. Returns how many breakpoints it hit, without
// the one every program has at the start. Where the child asks for it, leaves it paused.
int debugChild(const std::string& what, double pause) {
    char program[1024];
    GetModuleFileNameA(nullptr, program, sizeof(program));
    std::string command = "\"" + std::string(program) + "\" --child " + what;
    STARTUPINFOA startup = {};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process = {};
    if (!CreateProcessA(nullptr, command.data(), nullptr, nullptr, FALSE, DEBUG_ONLY_THIS_PROCESS | CREATE_NO_WINDOW,
                        nullptr, nullptr, &startup, &process)) {
        return -1;
    }
    int breakpoints = -1;
    DEBUG_EVENT event = {};
    while (WaitForDebugEvent(&event, 20'000)) {
        DWORD answer = DBG_CONTINUE;
        if (event.dwDebugEventCode == CREATE_PROCESS_DEBUG_EVENT) {
            CloseHandle(event.u.CreateProcessInfo.hFile);
        } else if (event.dwDebugEventCode == LOAD_DLL_DEBUG_EVENT) {
            CloseHandle(event.u.LoadDll.hFile);
        } else if (event.dwDebugEventCode == OUTPUT_DEBUG_STRING_EVENT) {
            waitSeconds(pause);
        } else if (event.dwDebugEventCode == EXCEPTION_DEBUG_EVENT) {
            if (event.u.Exception.ExceptionRecord.ExceptionCode == EXCEPTION_BREAKPOINT) {
                breakpoints++;
            } else {
                answer = DBG_EXCEPTION_NOT_HANDLED;
            }
        }
        ContinueDebugEvent(event.dwProcessId, event.dwThreadId, answer);
        if (event.dwDebugEventCode == EXIT_PROCESS_DEBUG_EVENT) {
            break;
        }
    }
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return breakpoints;
}

void testDebugger() {
    const std::filesystem::path break_folder = emptyFolder("debugger_break");
    expect(debugChild("debugger_break", 0.0) == 1 && count(readLogs(break_folder), "went on") == 1,
           "a failed CHECK breaks into a debugger, and can go on after that");
    const std::filesystem::path pause_folder = emptyFolder("debugger_pause");
    const int breakpoints = debugChild("debugger_pause", 3.0);
    const std::string text = readLogs(pause_folder);
    expect(breakpoints == 0 && count(text, "went on") == 1 && count(text, "watchdog: ") == 0,
           "the watchdog is silent when a debugger paused the program");
}

// --- Costs ---

template <typename Work>
double nanosecondsPerCall(int calls, Work work) {
    // The best of five, as other programs only ever make it slower.
    double best = 1e30;
    for (int round = 0; round < 5; round++) {
        const auto start = std::chrono::steady_clock::now();
        for (int i = 0; i < calls; i++) {
            work(i);
        }
        const std::chrono::duration<double, std::nano> passed = std::chrono::steady_clock::now() - start;
        best = std::min(best, passed.count() / calls);
    }
    return best;
}

volatile int s_value = 1;
volatile float s_float = 1.0f;

void measureCosts() {
    startLog({emptyFolder("costs")});
    const double line = nanosecondsPerCall(
        20'000, [](int i) { LOG_INFO("physics", "rider {} at {} {}", i, 0.5f * static_cast<float>(i), "road"); });
    const double repeat = nanosecondsPerCall(20'000, [](int) { LOG_INFO("physics", "always the same"); });
    setLogLevel(LOG_LEVEL_INFO);
    const double skipped = nanosecondsPerCall(10'000'000, [](int i) { LOG_DEBUG("physics", "rider {}", i); });
    setLogLevel(LOG_LEVEL_DEBUG);
    stopLog();
    const double loop = nanosecondsPerCall(100'000'000, [](int) { (void)s_value; });
    const double check = nanosecondsPerCall(100'000'000, [](int) { CHECK(s_value > 0, "never", int(s_value)); });
    const double float_loop = nanosecondsPerCall(100'000'000, [](int) { (void)s_float; });
    const double finite = nanosecondsPerCall(100'000'000, [](int) {
        const float value = s_float;
        CHECK_FINITE(value);
    });
    const double alive = nanosecondsPerCall(10'000'000, [](int) { reportAlive(); });
    std::printf("\ncosts, in nanoseconds:\n");
    std::printf("  log line, written to the file  %8.0f\n", line);
    std::printf("  log line, only counted         %8.0f\n", repeat);
    std::printf("  log line below the level       %8.2f\n", skipped);
    std::printf("  passing CHECK                  %8.2f  (and %.2f to read the value)\n", check - loop, loop);
    std::printf("  passing CHECK_FINITE           %8.2f  (and %.2f to read the value)\n", finite - float_loop, float_loop);
    std::printf("  reportAlive()                  %8.2f\n", alive);
}

}  // namespace

int main(int argc, char** argv) {
    keepErrorsQuiet();
    if (argc == 3 && std::strcmp(argv[1], "--child") == 0) {
        return runChild(argv[2]);
    }
    testLines();
    testThreads();
    testFiles();
    testRepeats();
    testChecks();
    testWatchdog();
    testDebugger();
    measureCosts();
    std::printf("\n%d failed\n", s_failures);
    return s_failures == 0 ? 0 : 1;
}
