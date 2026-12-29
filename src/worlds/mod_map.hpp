// Whole maps that mods bring: maps/map_valley.json of the mod "my_mod" is "my_mod:map_valley". Each is a world of its own, with
// its own ground, roads and things, and takes the place of the original's for a race on it. The original's stays as it is.
//
//     {
//         "name": "Green valley",
//         "picture": "images/valley.png",               the overview in the menu; can be left out
//         "ground": ["models/valley_ground.glb"],       in metres, x and y from the map's middle
//         "solid": ["models/valley_solid.glb"],         can be left out: then "ground" is only seen, and one rides on this unseen one
//         "surfaces": { "Asphalt": "road", "Cliff": "wall" },    by the names of the materials
//         "races": [ { "name": "Valley run", "points": [[0, 0, 5], [300, 40, 6]], "width": 12 } ],
//         "roads": [...], "props": [...], "zones": [...], "objects": [...]      as in world.json
//     }
//
// A race follows a road that is part of the ground already. One of "roads" is laid on the ground, and with "race" it is one too.
#pragma once

#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "assets/glb.hpp"
#include "assets/world_map.hpp"
#include "world_file.hpp"

// How something of the ground behaves. Nothing: one goes through it, such as leaves.
struct GroundUse {
    std::optional<Surface> surface;
    bool is_wall = false;
};

struct MapFile {
    static constexpr std::size_t MOST_GROUNDS = 64, MOST_RACES = 100;

    std::string name;
    std::string picture;               // a file of the mod, or empty
    std::vector<std::string> grounds;  // files of the mod
    std::vector<std::string> solids;   // the same. If there are any, `grounds` are only seen, and these only ridden on
    std::map<std::string, GroundUse> surfaces;
    std::vector<WorldRoad> races;      // all of them, also those over `world.roads`
    WorldFile world;                   // what lies and stands on the ground. None of its roads is a race
};

// Safe with files from strangers. Null if it can't be a map: `problems` says why, and what else was left out.
std::optional<MapFile> readMap(std::string_view text, std::vector<std::string>& problems);

// What the ground's material is: what the file says, or else what its name sounds like, or grass.
GroundUse useOf(const MapFile& file, const std::string& material);

// The texture that the ground's parts have in `WorldMap`, by the number of the file and of the texture in it.
TextId groundTexture(const TextId& map, std::size_t ground, std::size_t texture);

// The world with only its ground. `kinds`: the original's things, which can stand here too. Null if there is no ground to ride
// on or it is too large; `problem` then says why. Gives the same on every PC.
// `grounds` are those of `file.grounds`, and then those of `file.solids`.
std::optional<WorldMap> buildGround(const TextId& map, const MapFile& file, std::span<const GlbModel> grounds, const std::vector<ObjectKind>& kinds, std::string& problem);
