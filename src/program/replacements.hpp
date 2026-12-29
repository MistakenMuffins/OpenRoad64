// Mods' models and animations in the place of the game's own: "replaces" in a mod.json. They only look different. Whatever the
// game does with the original it does with them: bikes turn their wheels, riders sit on them, and what one crashes into stays.
#pragma once

#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "assets/assets.hpp"
#include "mod_models.hpp"
#include "mods/mod.hpp"
#include "render/asset_upload.hpp"
#include "worlds/world_file.hpp"

struct Replacement {
    TextId original, own;
    std::string name;  // for the log: "my_mod/models/model_taxi.glb", which also tells what kind of file it is
    std::shared_ptr<const std::string> file;  // what is in it
    std::optional<WorldModel> object;  // what the mod's world.json says about it: lights, and parts that turn
};
// Each of the game's things once, as the last mod wants it.
std::vector<Replacement> replacementsOf(std::span<const Mod> mods);

// What the originals were, while others are in their place.
class Replacements {
public:
    // From now on the game looks as these mods want it, and as nobody else did. It takes a moment if that isn't so already.
    void use(std::span<const Mod> mods, Assets& assets, UploadedAssets& uploaded, Renderer& renderer);

private:
    void restore(Assets& assets, UploadedAssets& uploaded);
    void replaceModels(Assets& assets, UploadedAssets& uploaded, Renderer& renderer);

    struct Original {
        Model model;
        ModelId uploaded;
    };
    std::vector<Replacement> m_all;
    std::map<TextId, Original> m_models;
    std::map<TextId, Animation> m_animations;
    std::map<TextId, std::vector<ObjectLight>> m_lights;
    std::vector<TextId> m_ignoring;  // that didn't ignore the light before
    std::unique_ptr<ModModels> m_own;
};

// The same for the menus, which draw their few models without the graphics card. For good: `assets` are read again for other mods.
void replaceForMenus(std::span<const Mod> mods, Assets& assets);
