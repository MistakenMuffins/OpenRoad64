// Who gets the points for a crash.
#pragma once

#include "game/physics/step_length.hpp"
#include "game/rider_id.hpp"

// Who is to blame for what happens to a bike or a rider, for a while.
struct Blame {
    RiderId last_hitter;  // who hit last with a weapon, fist or foot
    RiderId racer;        // who is to blame for a crash: himself, or whoever pushed him
    float time = 0;       // seconds left; 0 doesn't run out
    int chain = 0;        // how many racers were in between
};

inline void RR_hitInfoClear(Blame& blame) { blame = {}; }

// Counts its time down. Blame without a time stays.
inline void RR_hitInfoTick(Blame& blame, const StepLength& length) {
    if (blame.time > 0) {
        blame.time -= length.seconds;
        if (blame.time < 0) {
            RR_hitInfoClear(blame);
        }
    }
}
