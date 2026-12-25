// Faked: bikes fly and tires catch with 60 steps a second about as they do with 25. Nothing else changes.
//
// Close above the ground the original pulls a wheel down, up to a height of 0.3 m, and by the same change of speed in every
// step. So the more steps a second, the harder the pull: with 60, hardly any crest gets a bike beyond that height. What a
// wheel gets above the ground within one step is in proportion to the step's length, so here the height is too. The shape of
// the ground and the speed alone decide who flies: nothing here knows a hill or a track.
#pragma once

#include "game/physics/bike.hpp"
#include "game/world.hpp"

struct JumpRates {
    // The original's.
    float air_depth = GROUND_DEPTH_AIR;  // a wheel higher than this is in the air
    float catch_chance = 1;              // times the chance in each step that a sliding tire catches
    float catch_strength = 1;
};

inline JumpRates jumpRates(const RaceRules& rules) {
    constexpr float N64_STEPS = 25;
    if (!rules.has_n64_jumps) {
        return {};
    }
    const float share = N64_STEPS / static_cast<float>(rules.steps_per_second);
    // A tire catches as often in a second, and with the same push: the force of a step lasts shorter.
    return {.air_depth = GROUND_DEPTH_AIR * share, .catch_chance = share, .catch_strength = 1 / share};
}
