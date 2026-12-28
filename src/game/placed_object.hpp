// What a race itself puts into the world: the start and finish signs and the markers of side roads.
#pragma once

#include <cstdint>
#include <vector>

#include "core/text_id.hpp"
#include "game/core/quat.hpp"
#include "game/core/vec.hpp"

// What stands beside the roads of the whole world from the start: street lamps, traffic lights, buildings and so on.
struct StandingThing {
    TextId model;
    std::uint32_t cell = 0;  // in WorldMap::cells
    Vec3f position;
    Quat rotation;
};
// The same on every PC. Each thing has a number: first come these, then the race's World::placed_objects.
struct RoadThings {
    std::vector<StandingThing> standing;
    std::vector<TextId> placed_models;  // by PlacedObject::kind
};

struct PlacedObject {
    int kind = 0;  // in WorldMap::object_kinds
    Vec3f position;
    Quat rotation;
};
