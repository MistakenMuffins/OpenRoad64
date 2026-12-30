// The game's roads and those that mods have drawn as one network, so that a race can go from one to the other. Where a drawn road ends at
// another road, that one gets junctions there, and short roads lead round the corners, as at the original's own junctions.
#pragma once

#include <memory>
#include <span>
#include <vector>

#include "assets/world_map.hpp"
#include "game/core/vec.hpp"
#include "road_edges.hpp"

struct JoinedRoads {
    std::shared_ptr<const RoadNetwork> network;
    std::vector<bool> is_added;    // by road: it isn't one of the game's, or a piece of one
    std::vector<Vec2f> free_ends;  // where a drawn road just stops
};

// It depends only on the roads and their order. The game's roads keep their places to the last bit.
JoinedRoads joinRoads(const RoadNetwork& game, std::span<const LaidRoad> laid);
