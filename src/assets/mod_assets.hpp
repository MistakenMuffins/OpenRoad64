// Models and pictures that mods bring along.
#pragma once

#include <span>
#include <string>

#include "core/text_id.hpp"
#include "mods/mod.hpp"

struct ModAsset {
    const Mod* mod = nullptr;
    std::string path;  // in mod->files

    bool operator==(const ModAsset&) const = default;
};

// The file to use for an asset, or no mod if the ROM's own one is to be used. `mods` is in the order
// they are loaded: the last one that has the file wins. The file can have any ending that mods may
// have, such as models/model_blimp.glb.
//
// "my_mod:model_chopper" is my_mod's own file models/model_chopper.*; other mods can't replace it.
ModAsset findModAsset(std::span<const Mod> mods, const TextId& id);
