// How much of the way the controls and the heading go in one step, towards where the player or the ride wants them.
#pragma once

#include "game/world.hpp"

struct HandlingRates {
    // The original's, however long a step is.
    float throttle = 0.25f;
    float steer = 0.15f;
    float heading = 0.25f;       // towards where the bike moves
    float heading_level = 0.2f;  // the same where there is no ground, and in a wheelie
    // A wheelie held for more than 1.25 seconds tips over backwards. The N64 made some 50 steps a second for somebody who
    // rode alone, and threw him off nearly always. With 25, two things save him (see RaceRules::wheelie_steps):
    float wheelie_tip = 1;   // it tips by the same angle in each step, so more slowly: times that angle
    // In the step in which the bike gets past upright, the spring that lifted its front pulls it forward again, for as long
    // as a step is: times that pull. This one matters most.
    float wheelie_kick = 1;
};

// For Handling::QUICK the same part of the way in a second as with 60 steps.
HandlingRates handlingRates(const RaceRules& rules);
