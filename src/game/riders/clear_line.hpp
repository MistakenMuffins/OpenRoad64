// Whether a bike or a car can go straight from one place to another, also beside the roads.
#pragma once

#include "game/physics/ride.hpp"

constexpr float LINE_HALF_WIDTH = 0.9f;  // of a bike, with some room

// No wall, building or tree in between, no water, and no step or slope that is too steep. Only of what never moves.
bool isClearLine(const Ride& ride, const Vec3f& from, const Vec2f& to, float half_width = LINE_HALF_WIDTH);
