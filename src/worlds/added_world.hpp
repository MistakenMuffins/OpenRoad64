// The worlds of mods in the map: everything that their world.json files add. The original's data stays as it is on the disk,
// and removeWorlds() makes the map what it was.
#pragma once

#include <map>
#include <span>
#include <string>
#include <vector>

#include "assets/assets.hpp"
#include "mods/mod.hpp"
#include "road_maker.hpp"
#include "world_file.hpp"

struct ModWorld {
    std::string mod;  // its ID; a race over one of its roads is "mod:road_1", with the number of the road
    WorldFile world;
    std::uint32_t checksum = 0;  // of the file
};
// Those of the gameplay mods, in their order. One that is broken is left out, and the log says why.
std::vector<ModWorld> worldsOf(std::span<const Mod> mods);

// 0: there is nothing in them.
std::uint32_t checksumOf(std::span<const ModWorld> worlds);

struct AddedWorlds {
    std::uint32_t checksum = 0;  // of all that was added; 0: nothing
    std::vector<RoadMesh> roads;
    std::map<std::size_t, WorldCell> cells_before;  // those that were changed
    std::optional<ContentList<Track>> tracks_before;
};

// Everything goes in, in this order: first a mod's roads, then its props. `tracks` gets the races.
AddedWorlds addWorlds(WorldMap& map, ContentList<Track>& tracks, std::span<const ModWorld> worlds);
void removeWorlds(WorldMap& map, ContentList<Track>& tracks, AddedWorlds& added);

TextId trackIdOf(const std::string& mod, std::size_t road);
