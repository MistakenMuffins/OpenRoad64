// The bikes and tracks of the player's ROM, ready to be ridden.
#pragma once

#include "assets/assets.hpp"
#include "game/world.hpp"

// All bikes and all tracks with the path through each: once, after loadAssets(). It takes a moment. A track whose roads
// don't lead to its finish is left out. The names for players are langText(kind.name_key).
Content raceContent(const Assets& assets);
// Only what depends on the world, again after it has changed: the tracks and all that stands beside the roads.
void takeWorld(Content& content, const WorldMap& world, const ContentList<Track>& tracks);
// The 44 vehicles that the original picks from, in its order: from RR_instAddTraffic in the decomp's src/world/spawn.c.
std::vector<VehicleModel> vehicleModels(const WorldMap& map);
