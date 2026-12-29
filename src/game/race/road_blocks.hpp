// What stands on the roads and never moves: a wall between two lanes, a pillar, a building that reaches into the road. It is looked for
// once, when the RoadMap is made, so that whoever drives there knows of it from far away without searching the world in each step.
#pragma once

#include <vector>

#include "game/race/road_map.hpp"

// The blocks on one curve or its shoulders: first those on the road itself, both in the order of the curve. Nobody knows the height of the road there, as another one may
// cross above it: so whether one is in the way at all has to be found out on the way there.
std::vector<RoadBlock> blocksOn(const WorldMap& world, const RoadMap& roads, int curve);
