// The maps of all mods, and a race's world made from one of them. See mod_map.hpp for their files.
#pragma once

#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "added_world.hpp"
#include "mod_map.hpp"

struct ModMap {
    TextId id;  // "my_mod:map_valley"
    MapFile file;
    std::vector<std::shared_ptr<const std::string>> grounds;  // the .glb files: the seen ones, then the solid ones
    // What lies and stands on the ground, for addWorlds(). Its checksum is of all that the map consists of.
    ModWorld things;
};
// Those of the gameplay mods, in the mods' order. One with a mistake is left out, and the log says so.
std::vector<ModMap> mapsOf(std::span<const Mod> mods);
// Only the one that has this track, so none for the original's: the others needn't be read then.
std::vector<ModMap> mapsWith(std::span<const Mod> mods, const TextId& track);

// The mods with only what their worlds and the map of this track need: for a replay.
std::vector<Mod> onlyWorldsAndMap(std::span<const Mod> mods, const TextId& track);

// The race's track is "my_mod:map_valley_race_1".
TextId mapTrackId(const TextId& map, std::size_t race);
// Null for a race on the original's map.
const ModMap* mapOfTrack(std::span<const ModMap> maps, const TextId& track);

struct MapGround {
    WorldMap world;
    ContentList<Texture> textures;  // by groundTexture()
};
// Without `read_png` the textures stay white: for whoever only needs to ride there. Null if it can't be used; the log says why.
std::optional<MapGround> groundOf(const ModMap& map, const PngReader* read_png, const std::vector<ObjectKind>& kinds);
// After addWorlds() has put the map's things on it.
void addRaces(const WorldMap& world, ContentList<Track>& tracks, const ModMap& map);
