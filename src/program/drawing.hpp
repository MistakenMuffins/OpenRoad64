// From the launcher to pictures drawn with Vulkan: the player's assets on the graphics card, with the
// settings they chose. For the game and the tools; the launcher itself doesn't need it.
#pragma once

#include <map>
#include <memory>
#include <optional>
#include <string>

#include "animation/moving_parts.hpp"
#include "assets/assets.hpp"
#include "mod_models.hpp"
#include "render/asset_upload.hpp"
#include "render/renderer.hpp"
#include "replacements.hpp"
#include "settings/settings.hpp"
#include "worlds/added_world.hpp"

// One of art/hud. They are always there beside the original's, so that the player can switch during a race.
struct HudPicture {
    TextureId texture;
    float width = 0, height = 0;  // in its own pixels
};

// A road that a mod has added, on the graphics card.
struct DrawnRoad {
    ModelId model;
    std::vector<TextureId> pictures;  // those that aren't the game's
    Vec3f origin;
};

struct Drawing {
    Assets assets;
    std::unique_ptr<Renderer> renderer;
    UploadedAssets uploaded;
    int graphics_style = 0;  // whose pictures were uploaded: Settings::graphics_style
    std::map<TextId, HudPicture> hud_pictures;
    std::shared_ptr<const WindowTable> windows;  // for Scene::windows
    AddedWorlds worlds = {};       // what is in assets.world and assets.tracks beside the original's
    std::vector<DrawnRoad> roads = {};  // in the order of worlds.roads
    // The mods' own models, which are in `assets` and `uploaded` too, with their lights.
    std::unique_ptr<ModModels> own_models = {};
    std::vector<OwnModel> own_model_files = {};
    Replacements replacements = {};  // of the game's own things
};

std::string artFolder();  // art/, beside the program

// Loads the ROM and starts Vulkan, which takes a moment. Null if that can't work here; `problem` then
// tells the player why, in their language.
std::unique_ptr<Drawing> startDrawing(const Settings& settings, std::string& problem);

// After a change of the assets' windows, or of the uploaded pictures.
void updateWindows(Drawing& drawing);

// From now on the world has what these mods add to it, and nothing of others. It takes a moment if that isn't so already.
void useWorlds(Drawing& drawing, std::span<const ModWorld> worlds);

// The same for the game's own models and animations that they replace.
void useReplacements(Drawing& drawing, std::span<const Mod> mods);

RenderSettings renderSettings(const Settings& settings);

// What of the world is drawn: one area, such as the island or the arena that a race is in (see
// WorldCell::area), or all of them if there is none. The others would be seen floating in the air.
using ShownArea = std::optional<int>;
inline bool isShown(const WorldCell& cell, ShownArea area) { return cell.exists && (!area || cell.area == *area); }

// The ground and everything that stands on it, for a scene. `parts` gets what moves there; it needs drawing.assets as it is now.
// `standing` gets the number of the instance for each of RoadThings::standing, or SIZE_MAX if that isn't drawn.
std::vector<Instance> worldInstances(const Drawing& drawing, ShownArea area, StandingParts* parts = nullptr, std::vector<std::size_t>* standing = nullptr);
