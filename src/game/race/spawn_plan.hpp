// What comes along the track during a race: vehicles, people, the police, things to pick up. From the decomp's
// src/race/event.c and RR_raceStart in race_setup.c.
#pragma once

#include "game/core/random.hpp"
#include "game/race/standing.hpp"

// Spreads that many evenly over the track. Takes a random number, unless there are none.
inline SpawnPlan spreadOver(float path_length, unsigned count, float first, float spread, Random& random) {
    if (count == 0) {
        return {};
    }
    return {.step = path_length / static_cast<float>(count + 1), .next = RR_randF(random, spread) + first};
}

// Calls `spawn` for each that is due. If three are due at once, those between are left out.
template <class Spawn>
void RR_eventRepeat(SpawnPlan& plan, float now, Spawn spawn) {
    constexpr int MOST_AT_ONCE = 3;
    for (int calls = 1; plan.next < now; calls++) {
        spawn();
        plan.next = calls == MOST_AT_ONCE ? now + plan.step : plan.next + plan.step;
    }
}
