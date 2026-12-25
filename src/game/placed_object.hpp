// What a race itself puts into the world: the start and finish signs and the markers of side roads.
#pragma once

#include "game/core/quat.hpp"
#include "game/core/vec.hpp"

struct PlacedObject {
    int kind = 0;  // in WorldMap::object_kinds
    Vec3f position;
    Quat rotation;
};
