// From the launcher to pictures drawn with Vulkan: the player's assets on the graphics card, with the
// settings they chose. For the game and the tools; the launcher itself doesn't need it.
#pragma once

#include <map>
#include <memory>
#include <optional>
#include <string>

#include "assets/assets.hpp"
#include "render/asset_upload.hpp"
#include "render/renderer.hpp"
#include "settings/settings.hpp"

// One of art/hud. They are always there beside the original's, so that the player can switch during a race.
struct HudPicture {
    TextureId texture;
    float width = 0, height = 0;  // in its own pixels
};

struct Drawing {
    Assets assets;
    std::unique_ptr<Renderer> renderer;
    UploadedAssets uploaded;
    int graphics_style = 0;  // whose pictures were uploaded: Settings::graphics_style
    std::map<TextId, HudPicture> hud_pictures;
    std::shared_ptr<const WindowTable> windows;  // for Scene::windows
};

// Loads the ROM and starts Vulkan, which takes a moment. Null if that can't work here; `problem` then
// tells the player why, in their language.
std::unique_ptr<Drawing> startDrawing(const Settings& settings, std::string& problem);

// After a change of the assets' windows, or of the uploaded pictures.
void updateWindows(Drawing& drawing);

RenderSettings renderSettings(const Settings& settings);

// What of the world is drawn: one area, such as the island or the arena that a race is in (see
// WorldCell::area), or all of them if there is none. The others would be seen floating in the air.
using ShownArea = std::optional<int>;
inline bool isShown(const WorldCell& cell, ShownArea area) { return cell.exists && (!area || cell.area == *area); }

// The ground and everything that stands on it, for a scene.
std::vector<Instance> worldInstances(const Drawing& drawing, ShownArea area);
