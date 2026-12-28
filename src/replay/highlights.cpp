#include "highlights.hpp"

#include <algorithm>
#include <cmath>

std::vector<Highlight> highlightsOf(const Replay& replay, std::size_t most) {
    constexpr float BEFORE = 2, AFTER = 3;                // seconds that are shown
    constexpr float SLOW_BEFORE = 0.2f, SLOW_AFTER = 1;   // and slowly
    constexpr float OWN_BONUS = 2;
    const auto isOwn = [&](const Crash& crash) { return std::ranges::find(replay.own_riders, crash.rider) != replay.own_riders.end(); };
    const auto rating = [&](const Crash& crash) { return crash.strength * (isOwn(crash) ? OWN_BONUS : 1); };
    const auto steps = [&](float seconds) { return static_cast<std::int64_t>(std::lround(seconds * static_cast<float>(replay.steps_per_second))); };

    std::vector<Crash> crashes = replay.crashes;
    std::ranges::stable_sort(crashes, std::greater(), rating);
    std::vector<Highlight> found;
    const auto end = static_cast<std::int64_t>(replay.steps.size()) - 1;
    for (const Crash& crash : crashes) {
        if (found.size() >= most) {
            break;
        }
        const auto at = [&](float seconds) { return static_cast<std::uint32_t>(std::clamp<std::int64_t>(crash.step + steps(seconds), 0, end)); };
        const Highlight highlight = {at(-BEFORE), at(AFTER), at(-SLOW_BEFORE), at(SLOW_AFTER), crash.rider};
        const bool is_seen = std::ranges::any_of(found, [&](const Highlight& other) { return highlight.first <= other.last && other.first <= highlight.last; });
        if (!is_seen && end >= 0) {
            found.push_back(highlight);
        }
    }
    std::ranges::sort(found, {}, &Highlight::first);
    return found;
}
