#include "watchdog.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <vector>

#include "callstack.hpp"

namespace {

using Seconds = std::chrono::duration<double>;

constexpr Seconds LOOK_EVERY(0.1);
constexpr std::size_t STACKS_BYTES = 512 * 1024;

std::atomic<unsigned> s_turns = 0;
std::mutex s_lock;
std::condition_variable s_wake;
bool s_stopping = false;
std::thread s_thread;

void watch(double limit) {
    nameThisThread("watchdog");
    std::vector<char> memory(STACKS_BYTES);
    unsigned last_turns = s_turns;
    double silent = 0.0;
    bool frozen = false;
    auto last_look = std::chrono::steady_clock::now();
    std::unique_lock lock(s_lock);
    while (!s_wake.wait_for(lock, LOOK_EVERY, [] { return s_stopping; })) {
        const auto now = std::chrono::steady_clock::now();
        const double passed = Seconds(now - last_look).count();
        last_look = now;
        const unsigned turns = s_turns;
        if (turns != last_turns) {
            if (frozen) {
                writeUrgentLog("watchdog", std::format("the main loop goes on after {:.1f} seconds", silent));
            }
            last_turns = turns;
            silent = 0.0;
            frozen = false;
            continue;
        }
        // While a debugger has the program paused, or the PC sleeps, this thread stands still too.
        // So a long gap here isn't the main loop's fault, and only counts as a short one.
        silent += std::min(passed, 2.0 * LOOK_EVERY.count());
        if (!frozen && silent >= limit) {
            frozen = true;
            TextBuffer stacks(memory.data(), memory.size());
            addOtherCallStacks(stacks);
            writeUrgentLog("watchdog",
                           std::format("the main loop has been frozen for {:.1f} seconds\n{}", silent, stacks.text()));
        }
    }
}

}  // namespace

void startWatchdog(double seconds) {
    stopWatchdog();
    s_stopping = false;
    s_thread = std::thread(watch, seconds);
}

void stopWatchdog() {
    if (!s_thread.joinable()) {
        return;
    }
    {
        const std::lock_guard guard(s_lock);
        s_stopping = true;
    }
    s_wake.notify_one();
    s_thread.join();
}

void reportAlive() {
    s_turns.fetch_add(1, std::memory_order_relaxed);
}
