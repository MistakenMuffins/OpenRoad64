// The best crashes of a race, to show them after it.
#pragma once

#include <vector>

#include "replay.hpp"

// Steps count from 0, as in Replay::steps.
struct Highlight {
    std::uint32_t first = 0, last = 0;            // what is shown
    std::uint32_t slow_first = 0, slow_last = 0;  // of that in slow motion
    RiderId rider;
};

constexpr std::size_t HIGHLIGHT_COUNT = 3;

// In the order of the race. No two show the same moment. What the players here did comes before what is just as good.
std::vector<Highlight> highlightsOf(const Replay& replay, std::size_t most = HIGHLIGHT_COUNT);
