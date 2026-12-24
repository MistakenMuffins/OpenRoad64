// The log. Every line goes to the file at once, so the last ones survive a crash of the program.
//
//     LOG_INFO("physics", "rider {} left the road at {}", rider, distance);
//
// The text is a std::format string. The category is any short word; mods can use their own.
#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
#include <functional>
#include <string_view>

#if !defined(OR64_DEV_TOOLS) || !defined(OR64_CRASH_HANDLER)
#error "Link with the CMake target debug_tools: it sets these switches."
#endif

enum LogLevel : int {
    LOG_LEVEL_DEBUG,  // only in builds with developer tools
    LOG_LEVEL_INFO,
    LOG_LEVEL_WARNING,
    LOG_LEVEL_ERROR,
};

struct LogSettings {
    std::filesystem::path folder;
    int files_kept = 10;  // including the one being written
    std::size_t max_file_bytes = 20 * 1024 * 1024;  // then it goes on in a new file
};

// One line, as listeners get it. The texts are only valid during the call.
struct LogRecord {
    LogLevel level;
    std::string_view category;
    std::string_view message;
    std::string_view file;
    int line;
    std::string_view text;  // the whole line, as in the file
};

using LogListener = std::function<void(const LogRecord&)>;

// Opens a new file in the folder and deletes the oldest ones. Lines logged earlier are kept in
// memory and written now. Returns false if the file can't be made; logging then still works, but
// only for listeners and crash reports.
bool startLog(const LogSettings& settings);
void stopLog();

// Lines below this level are skipped. Starts at the lowest.
void setLogLevel(LogLevel level);
bool logWants(LogLevel level);

// Shown on every following line, and in crash reports.
void setLogStep(std::uint64_t step);
void setLogState(std::string_view state);
void nameThisThread(std::string_view name);

// Calls the listener for every line, such as for a console. It runs on the thread that logs, while
// other threads wait for the log: only copy the line and return. What a listener logs goes to the
// file but not to listeners. Don't add or remove listeners inside one.
int addLogListener(LogListener listener);
void removeLogListener(int id);

// Behind the macros. Call it directly for a line from elsewhere, such as a Lua file.
// The same message again within a second is only counted; the count follows as a line of its own.
void writeLog(LogLevel level, std::string_view category, std::string_view file, int line, std::string_view message);

// For the watchdog and the crash handler: if a stuck thread holds the log, writes anyway.
void writeUrgentLog(std::string_view category, std::string_view message);

// The newest lines, oldest first. Returns the number of characters. Uses no heap and never waits
// long, so the crash handler can call it.
std::size_t copyRecentLog(char* out, std::size_t size, int max_lines);
std::uint64_t logStep();
const char* logState();

template <typename... Args>
void formatLog(LogLevel level, std::string_view category, const char* file, int line,
               std::format_string<Args...> format, Args&&... args) {
    writeLog(level, category, file, line, std::format(format, std::forward<Args>(args)...));
}

// Never defined. Inside sizeof it lets a switched-off macro name its arguments without running them.
template <typename... Args>
char unevaluated(const Args&...);

// The file name without its folder, so no folders of the build PC end up in the program.
#ifdef __FILE_NAME__
#define SOURCE_FILE __FILE_NAME__
#else
#define SOURCE_FILE __FILE__
#endif

#define LOG_AT(level, category, ...)                                             \
    do {                                                                         \
        if (logWants(level)) {                                                   \
            formatLog(level, category, SOURCE_FILE, __LINE__, __VA_ARGS__);      \
        }                                                                        \
    } while (false)

#define LOG_INFO(category, ...) LOG_AT(LOG_LEVEL_INFO, category, __VA_ARGS__)
#define LOG_WARNING(category, ...) LOG_AT(LOG_LEVEL_WARNING, category, __VA_ARGS__)
#define LOG_ERROR(category, ...) LOG_AT(LOG_LEVEL_ERROR, category, __VA_ARGS__)
#if OR64_DEV_TOOLS
#define LOG_DEBUG(category, ...) LOG_AT(LOG_LEVEL_DEBUG, category, __VA_ARGS__)
#else
#define LOG_DEBUG(category, ...) ((void)sizeof(unevaluated(category, __VA_ARGS__)))
#endif
