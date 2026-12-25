// How much of the way the controls and the heading go in one step, towards where the player or the ride wants them.
#pragma once

#include "game/world.hpp"

struct HandlingRates {
    // The original's, however long a step is.
    float throttle = 0.25f;
    float steer = 0.15f;
    float heading = 0.25f;       // towards where the bike moves
    float heading_level = 0.2f;  // the same where there is no ground, and in a wheelie
};

// For Handling::QUICK the same part of the way in a second as with 60 steps.
HandlingRates handlingRates(const RaceRules& rules);
