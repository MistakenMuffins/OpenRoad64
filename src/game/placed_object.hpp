// Things that never move: what stands beside the roads from the start, and what a race itself puts there.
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
    Vec3f scale = {1, 1, 1};
    int kind = 0;  // in WorldMap::object_kinds
};
// The same on every PC. Each thing has a number: first come these, then the race's World::placed_objects.
struct RoadThings {
    std::vector<StandingThing> standing;
    std::vector<TextId> placed_models;  // by PlacedObject::kind
    std::vector<Vec3f> placed_sizes = {};  // the same: how long (ahead), wide and high it is, in metres
    std::vector<float> placed_floors = {};  // the same: ObjectKind::floor()
};

// Of the race: the start and finish signs, the markers of side roads.
struct PlacedObject {
    int kind = 0;  // in WorldMap::object_kinds
    Vec3f position;
    Quat rotation;
};
