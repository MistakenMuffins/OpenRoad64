// What a straight line through the world meets first: for scripts that ask whether somebody sees somebody, or whether a helicopter can fly
// there. The race itself never asks.
#pragma once

#include <optional>

#include "game/world.hpp"

struct LineSearch {
    std::optional<Vec3f> met;  // the nearest place to `from`; nothing: the way is free
    int looked_at = 0;         // so many triangles, walls and things
};

// Of everything that stands still: the ground, walls and buildings, and whatever else is a box, such as parked cars and large signs.
// Posts and trees don't count, nor what mods have taken away.
LineSearch lookAlong(const World& world, const WorldMap& map, const Vec3f& from, const Vec3f& to);
