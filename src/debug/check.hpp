// Checks that fire where it goes wrong: they log the place, the values and the call stack.
//
//     CHECK(rider < rider_count, "no such rider", rider, rider_count);
//     CHECK_FINITE(bike.speed, bike.lean);
//
// The condition and the values must have no side effects: with developer tools off, none of it is
// run or even compiled in.
#pragma once

#include "log.hpp"

#if OR64_DEV_TOOLS

#include <atomic>
#include <bit>
#include <string>

// With a debugger attached, a failed check always breaks into it. Without one, it ends the program
// with a crash report (true, the default), or only logs and goes on (false).
void setStopOnFailedCheck(bool stop);

// One per CHECK in the source.
struct CheckPlace {
    const char* file;
    int line;
    const char* condition;
    const char* value_names;  // "rider, rider_count"
    std::atomic<unsigned> failures = 0;
};

// Adds "name = value", taking the name from the front of names.
void addCheckValue(std::string& text, const char*& names, const std::string& value);

// Logs it. Returns whether to break into the debugger.
bool reportFailedCheck(const CheckPlace& place, unsigned failures, const std::string& text);

template <typename... Values>
bool checkFailed(CheckPlace& place, const char* message, const Values&... values) {
    // A check that fails every step would fill the log, so only the 1st, 2nd, 4th, 8th... count.
    const unsigned failures = ++place.failures;
    if (!std::has_single_bit(failures)) {
        return false;
    }
    std::string text = message;
    [[maybe_unused]] const char* names = place.value_names;
    (addCheckValue(text, names, std::format("{}", values)), ...);
    return reportFailedCheck(place, failures, text);
}

// Looks at the bits, as fast-math compilers may assume that NaN and infinity never happen.
constexpr bool isFinite(float value) {
    return (std::bit_cast<std::uint32_t>(value) & 0x7F800000u) != 0x7F800000u;
}
constexpr bool isFinite(double value) {
    return (std::bit_cast<std::uint64_t>(value) & 0x7FF0000000000000u) != 0x7FF0000000000000u;
}
template <typename... Values>
constexpr bool allFinite(const Values&... values) {
    return (isFinite(values) && ...);
}

#ifdef _MSC_VER
#define BREAK_HERE() __debugbreak()
#else
#include <csignal>
#define BREAK_HERE() raise(SIGTRAP)
#endif

// The break is here in the macro, so the debugger stops on the CHECK itself.
#define CHECK_WITH_TEXT(condition, condition_text, message, ...)                                               \
    do {                                                                                                       \
        if (!(condition)) [[unlikely]] {                                                                       \
            static constinit CheckPlace check_place = {SOURCE_FILE, __LINE__, condition_text, #__VA_ARGS__};   \
            if (checkFailed(check_place, message __VA_OPT__(, ) __VA_ARGS__)) {                                \
                BREAK_HERE();                                                                                  \
            }                                                                                                  \
        }                                                                                                      \
    } while (false)

#define CHECK(condition, message, ...) \
    CHECK_WITH_TEXT(condition, #condition, message __VA_OPT__(, ) __VA_ARGS__)
#define CHECK_FINITE(...) \
    CHECK_WITH_TEXT(allFinite(__VA_ARGS__), "finite", "NaN or infinity", __VA_ARGS__)

#else

inline void setStopOnFailedCheck(bool) {}
#define CHECK(condition, ...) ((void)sizeof(unevaluated((condition), __VA_ARGS__)))
#define CHECK_FINITE(...) ((void)sizeof(unevaluated(__VA_ARGS__)))

#endif
