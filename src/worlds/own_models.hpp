// Models that mods bring for the world: models/model_statue.glb of the mod "park" is "park:model_statue" in a world.json. What
// one crashes into is worked out here from the file, so that a host without a picture has it too.
#pragma once

#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "assets/glb.hpp"
#include "assets/world_map.hpp"
#include "mods/mod.hpp"
#include "world_file.hpp"

struct OwnModel {
    TextId id;
    ObjectKind kind;
    std::string mod, path;                  // whose file it is
    std::shared_ptr<const std::string> glb;
    std::optional<WorldModel> object;      // what its mod's world.json says about it
};

// How a thing with this model collides. Without a word about it: as the box that the file
// has for that, or else as one around the model. Nothing if the file is no good;
// `problem` then says why.
std::optional<ObjectKind> kindOf(const TextId& id, std::string_view glb, const WorldModel* object, std::string& problem);
// The names of the parts that turn, which readGlb() has to keep apart.
std::vector<std::string> partsOf(std::span<const ModelTurn> turns);
// Lets them turn. Returns the names that aren't in the model.
std::vector<std::string> setTurns(GlbModel& model, std::span<const ModelTurn> turns);
// What its mod's world.json says about a model; nothing if it isn't in there.
std::optional<WorldModel> objectOf(const Mod& mod, const TextId& model);
// Those that a mod has files of, sorted.
std::vector<TextId> modelsIn(const Mod& mod);
