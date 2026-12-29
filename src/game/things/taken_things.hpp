// What stands beside the roads from the start and a mod has taken for this race. Everybody shares the WorldMap, so nothing is taken out
// of that: whoever may hit it asks here whether it still stands there. While nothing is taken that is one look at an empty list.
#pragma once

#include <cstdint>

#include "game/world.hpp"

struct SceneryItem;

// `number` is one of RoadThings::standing. It is an object from now on that stands there just as it did. Nobody if it is taken already.
ObjectId takeThing(World& world, std::uint32_t number);
// The object is gone, and what it was stands in its old place again. False if it never stood there.
bool putThingBack(World& world, ObjectId id);

bool isTakenItem(const World& world, const SceneryItem& item);
inline bool isTaken(const World& world, const SceneryItem& item) { return !world.taken_things.empty() && isTakenItem(world, item); }
