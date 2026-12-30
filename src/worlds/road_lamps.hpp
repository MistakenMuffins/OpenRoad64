// The lamps that stand along a drawn road by themselves: where they go when the world is made.
#pragma once

#include <vector>

#include "road_maker.hpp"
#include "world_file.hpp"

// Once all roads are in `map`: none stands on another road, before a mouth or in the air. They look at the road.
std::vector<WorldProp> lampsAlong(const WorldMap& map, const RoadLamps& lamps, const RoadShape& shape);
