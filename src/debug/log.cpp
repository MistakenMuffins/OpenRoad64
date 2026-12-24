#include "log.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstring>
#include <fstream>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "platform.hpp"

namespace {

using Clock = std::chrono::system_clock;

constexpr std::size_t RECENT_BYTES = 64 * 1024;
constexpr std::size_t REPEAT_SLOTS = 64;
constexpr auto REPEAT_TIME = std::chrono::seconds(1);
constexpr const char* LEVEL_NAMES[] = {"DEBUG", "INFO ", "WARN ", "ERROR"};

// A message written less than REPEAT_TIME ago, and how often it came again since.
struct Repeat {
    LogLevel level;
    std::string category;
    std::string file;
    int line;
    std::string message;
    Clock::time_point since;
    unsigned count;
};

struct Listener {
    int id;
    LogListener call;
};

struct Log {
    std::recursive_mutex lock;  // recursive: a listener may log
    LogSettings settings;
    std::string file_prefix;
    std::ofstream file;
    std::size_t file_bytes = 0;
    int file_part = 0;
    std::vector<Repeat> repeats;
    std::vector<Listener> listeners;
    int next_listener = 1;
    bool in_listener = false;
    // The newest text, going round: recent_end counts every character ever written.
    std::array<char, RECENT_BYTES> recent;
    std::size_t recent_end = 0;
    // The clock text of the last line; working out local time for every line is slow.
    std::time_t clock_second = -1;
    std::string clock_text;
};

// Never deleted, so threads and destructors that still run while the program ends can log.
Log& theLog() {
    static Log& log = *new Log;
    return log;
}

std::atomic<int> s_level = LOG_LEVEL_DEBUG;
std::atomic<std::uint64_t> s_step = 0;
char s_state[64] = "-";  // written with the log locked

// For threads that can't wait forever. False if some thread kept the log for a second.
bool lockWithin1Second(std::recursive_mutex& lock) {
    for (int tries = 0; tries < 100; tries++) {
        if (lock.try_lock()) {
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return false;
}

void deleteOldFiles(const LogSettings& settings) {
    std::error_code error;
    std::vector<std::filesystem::path> files;
    for (std::filesystem::directory_iterator it(settings.folder, error), end; !error && it != end; it.increment(error)) {
        const std::filesystem::path name = it->path().filename();
        if (name.native().starts_with(std::filesystem::path("log_").native()) && name.extension() == ".txt") {
            files.push_back(it->path());
        }
    }
    // The names start with the date, so this is oldest first.
    std::sort(files.begin(), files.end());
    const std::size_t kept = static_cast<std::size_t>(std::max(settings.files_kept, 1));
    for (std::size_t i = 0; i + kept < files.size(); i++) {
        // Fails for a file another running game still writes to, which is right.
        std::filesystem::remove(files[i], error);
    }
}

bool openNextFile(Log& log) {
    log.file.close();
    log.file.clear();
    log.file_bytes = 0;
    log.file_part++;
    log.file.open(log.settings.folder / std::format("{}_{:03}.txt", log.file_prefix, log.file_part), std::ios::binary);
    deleteOldFiles(log.settings);
    return log.file.is_open();
}

void writeToFile(Log& log, std::string_view text) {
    if (!log.file.is_open()) {
        return;
    }
    if (log.file_bytes > 0 && log.file_bytes + text.size() > log.settings.max_file_bytes && !openNextFile(log)) {
        return;
    }
    // After the flush Windows has the text, and writes it to disk even if the program is gone.
    log.file.write(text.data(), static_cast<std::streamsize>(text.size()));
    log.file.flush();
    log.file_bytes += text.size();
}

void remember(Log& log, std::string_view text) {
    if (text.size() > RECENT_BYTES) {
        text.remove_prefix(text.size() - RECENT_BYTES);
    }
    const std::size_t start = log.recent_end % RECENT_BYTES;
    const std::size_t first = std::min(text.size(), RECENT_BYTES - start);
    std::memcpy(log.recent.data() + start, text.data(), first);
    std::memcpy(log.recent.data(), text.data() + first, text.size() - first);
    log.recent_end += text.size();
}

void callListeners(Log& log, const LogRecord& record) {
    if (log.in_listener) {
        return;
    }
    log.in_listener = true;
    for (const Listener& listener : log.listeners) {
        try {
            listener.call(record);
        } catch (...) {
            // Logging must not make its caller fail.
        }
    }
    log.in_listener = false;
}

// Builds the line and sends it everywhere.
void emitLine(Log& log, LogRecord record, Clock::time_point now, bool with_listeners = true) {
    const auto second = std::chrono::floor<std::chrono::seconds>(now);
    const std::time_t time = Clock::to_time_t(second);
    if (time != log.clock_second) {
        const std::tm local = localTime(time);
        log.clock_second = time;
        log.clock_text = std::format("{:02}:{:02}:{:02}", local.tm_hour, local.tm_min, local.tm_sec);
    }
    const auto milliseconds = std::chrono::duration_cast<std::chrono::milliseconds>(now - second).count();
    const std::string text =
        std::format("{}.{:03} {} step {} {} [{}] {}: {}  ({}:{})\n", log.clock_text, milliseconds,
                    LEVEL_NAMES[record.level], s_step.load(std::memory_order_relaxed), s_state, threadName(),
                    record.category, record.message, record.file, record.line);
    remember(log, text);
    writeToFile(log, text);
    if (with_listeners) {
        record.text = std::string_view(text).substr(0, text.size() - 1);
        callListeners(log, record);
    }
}

void emitCount(Log& log, const Repeat& repeat, Clock::time_point now) {
    const std::string message = std::format("({} more times) {}", repeat.count, repeat.message);
    emitLine(log, {repeat.level, repeat.category, message, repeat.file, repeat.line, {}}, now);
}

// Writes the counts that have waited long enough, or all of them.
void flushRepeats(Log& log, Clock::time_point now, bool all) {
    for (std::size_t i = 0; i < log.repeats.size();) {
        if (!all && now - log.repeats[i].since < REPEAT_TIME && now >= log.repeats[i].since) {
            i++;
            continue;
        }
        // Taken out first: a listener may log, which changes the list.
        Repeat repeat = std::move(log.repeats[i]);
        log.repeats.erase(log.repeats.begin() + static_cast<std::ptrdiff_t>(i));
        if (repeat.count > 0) {
            emitCount(log, repeat, now);
            if (!all) {
                // It may well go on, so keep counting.
                repeat.count = 0;
                repeat.since = now;
                log.repeats.push_back(std::move(repeat));
            }
        }
    }
}

// True if the message was just written, so counting it is enough.
bool countRepeat(Log& log, const LogRecord& record, Clock::time_point now) {
    for (Repeat& repeat : log.repeats) {
        if (repeat.line == record.line && repeat.level == record.level && repeat.message == record.message &&
            repeat.category == record.category && repeat.file == record.file) {
            repeat.count++;
            return true;
        }
    }
    if (log.repeats.size() == REPEAT_SLOTS) {
        const Repeat oldest = std::move(log.repeats.front());
        log.repeats.erase(log.repeats.begin());
        if (oldest.count > 0) {
            emitCount(log, oldest, now);
        }
    }
    log.repeats.push_back({record.level, std::string(record.category), std::string(record.file), record.line,
                           std::string(record.message), now, 0});
    return false;
}

}  // namespace

bool startLog(const LogSettings& settings) {
    Log& log = theLog();
    const std::lock_guard guard(log.lock);
    std::error_code error;
    std::filesystem::create_directories(settings.folder, error);
    const std::tm now = localTime(Clock::to_time_t(Clock::now()));
    log.settings = settings;
    // The process number keeps several games on one PC in files of their own.
    log.file_prefix = std::format("log_{:04}-{:02}-{:02}_{:02}-{:02}-{:02}_{}", now.tm_year + 1900, now.tm_mon + 1,
                                  now.tm_mday, now.tm_hour, now.tm_min, now.tm_sec, processId());
    log.file_part = 0;
    if (!openNextFile(log)) {
        return false;
    }
    std::string earlier(RECENT_BYTES, '\0');
    earlier.resize(copyRecentLog(earlier.data(), earlier.size(), static_cast<int>(RECENT_BYTES)));
    writeToFile(log, earlier);
    return true;
}

void stopLog() {
    Log& log = theLog();
    const std::lock_guard guard(log.lock);
    flushRepeats(log, Clock::now(), true);
    log.file.close();
}

void setLogLevel(LogLevel level) {
    s_level.store(level, std::memory_order_relaxed);
}

bool logWants(LogLevel level) {
    return level >= s_level.load(std::memory_order_relaxed);
}

void setLogStep(std::uint64_t step) {
    s_step.store(step, std::memory_order_relaxed);
}

void setLogState(std::string_view state) {
    const std::lock_guard guard(theLog().lock);
    const std::size_t length = std::min(state.size(), sizeof(s_state) - 1);
    std::memcpy(s_state, state.data(), length);
    s_state[length] = '\0';
}

std::uint64_t logStep() {
    return s_step.load(std::memory_order_relaxed);
}

const char* logState() {
    return s_state;
}

int addLogListener(LogListener listener) {
    Log& log = theLog();
    const std::lock_guard guard(log.lock);
    log.listeners.push_back({log.next_listener, std::move(listener)});
    return log.next_listener++;
}

void removeLogListener(int id) {
    Log& log = theLog();
    const std::lock_guard guard(log.lock);
    std::erase_if(log.listeners, [id](const Listener& listener) { return listener.id == id; });
}

void writeLog(LogLevel level, std::string_view category, std::string_view file, int line, std::string_view message) {
    Log& log = theLog();
    const std::lock_guard guard(log.lock);
    const Clock::time_point now = Clock::now();
    const LogRecord record = {level, category, message, file, line, {}};
    flushRepeats(log, now, false);
    if (!countRepeat(log, record, now)) {
        emitLine(log, record, now);
    }
}

void writeUrgentLog(std::string_view category, std::string_view message) {
    Log& log = theLog();
    const bool locked = lockWithin1Second(log.lock);
    const Clock::time_point now = Clock::now();
    if (locked) {
        flushRepeats(log, now, true);
    }
    emitLine(log, {LOG_LEVEL_ERROR, category, message, SOURCE_FILE, __LINE__, {}}, now, locked);
    if (locked) {
        log.lock.unlock();
    }
}

std::size_t copyRecentLog(char* out, std::size_t size, int max_lines) {
    Log& log = theLog();
    const bool locked = lockWithin1Second(log.lock);
    const std::size_t end = log.recent_end;
    std::size_t start = end - std::min({end, size, RECENT_BYTES});
    const auto at = [&log](std::size_t position) { return log.recent[position % RECENT_BYTES]; };
    if (start > 0) {
        // The oldest line is cut off, so leave it out.
        while (start < end && at(start) != '\n') {
            start++;
        }
        start = std::min(start + 1, end);
    }
    int lines = 0;
    for (std::size_t position = end; position > start; position--) {
        if (at(position - 1) == '\n' && lines++ == max_lines) {
            start = position;
            break;
        }
    }
    for (std::size_t position = start; position < end; position++) {
        out[position - start] = at(position);
    }
    if (locked) {
        log.lock.unlock();
    }
    return end - start;
}
