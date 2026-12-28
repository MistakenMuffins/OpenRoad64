// Whether a bike can ride straight from one place to another, also beside the roads.
#pragma once

#include "game/physics/ride.hpp"

// No wall, building or tree in between, no water, and no step or slope that is too steep. Only of what never moves.
bool isClearLine(const Ride& ride, const Vec3f& from, const Vec2f& to);
