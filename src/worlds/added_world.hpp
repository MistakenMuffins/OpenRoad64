// The worlds of mods in the map: everything that their world.json files add. The original's data stays as it is on the disk,
// and removeWorlds() makes the map what it was.
#pragma once

#include <map>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "assets/assets.hpp"
#include "mods/mod.hpp"
#include "joined_roads.hpp"
#include "own_models.hpp"
#include "race_route.hpp"
#include "road_maker.hpp"
#include "world_file.hpp"

struct ModWorld {
    std::string mod;  // its ID; a race over one of its roads is "mod:road_1", with the number of the road, and one of its own "mod:race_1"
    WorldFile world;
    std::uint32_t checksum = 0;     // of the file, and of the models here
    std::vector<OwnModel> models;   // that no world before it has
};
// Each gameplay mod can have one, and all of them together are the world, in the mods' order. What is broken in one is left
// out, and the log says so; the rest and the other mods go on.
std::vector<ModWorld> worldsOf(std::span<const Mod> mods);
// For the editor: also the models that no world uses yet, of all gameplay mods.
std::vector<ModWorld> worldsWithAllModels(std::span<const Mod> mods);
// The mods with only what worldsOf() needs of them: for a replay.
std::vector<Mod> onlyWorlds(std::span<const Mod> mods);

// For a world that doesn't come from a world.json: finds the models that it uses, and adds them to its checksum.
ModWorld withModels(ModWorld world, std::span<const Mod> mods);
std::uint32_t checksumOf(std::string_view bytes);

// 0: there is nothing in them.
std::uint32_t checksumOf(std::span<const ModWorld> worlds);

// To tell whose thing in the map this is.
struct PlacedProp {
    std::string mod;
    TextId model;
    Vec3f position;
};

struct AddedWorlds {
    std::uint32_t checksum = 0;  // of all that was added; 0: nothing
    std::vector<RoadMesh> roads;
    std::vector<LaidRoad> laid;  // the same roads
    std::vector<PlacedProp> props;
    std::optional<std::size_t> kinds_before;  // so many the map had
    std::map<std::size_t, WorldCell> cells_before;  // those that were changed
    std::optional<ContentList<Track>> tracks_before;
    JoinedRoads joined;  // only if there are drawn roads
};

// Everything goes in, in this order: first a mod's roads, then its props, and at last the races over the roads of all mods. `tracks` gets
// these.
AddedWorlds addWorlds(WorldMap& map, ContentList<Track>& tracks, std::span<const ModWorld> worlds);
void removeWorlds(WorldMap& map, ContentList<Track>& tracks, AddedWorlds& added);

TextId trackIdOf(const std::string& mod, std::size_t road);
TextId raceIdOf(const std::string& mod, std::size_t race);

// A mod's race, with the ID of its track. The track may be missing, if no way leads there.
struct CustomRace {
    TextId id;
    WorldRace race;
};
std::vector<CustomRace> racesOf(std::span<const ModWorld> worlds);
