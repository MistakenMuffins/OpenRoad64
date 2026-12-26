#pragma once

#include "game/core/vec.hpp"

// Something that stands on the road or its edge, for the computer's riders to ride round.
struct Obstacle {
    Vec2f pos;
    float radius = 0;
    float dist = 0;  // along the path
};
