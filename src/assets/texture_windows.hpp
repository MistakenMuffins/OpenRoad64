// The windows of buildings, which shine at night. The buildings are a part of the ground, so a window belongs to a texture: all
// walls with that picture have it. Bikes, vehicles and other things can have some too.
#pragma once

#include <map>
#include <vector>

#include "core/text_id.hpp"
#include "texture.hpp"

struct WorldMap;

// In the original picture's pixels, from its top left corner. `right` and `bottom` are the first ones outside.
struct TextureWindow {
    int left = 0, top = 0, right = 0, bottom = 0;
};
struct TextureWindows {
    std::vector<TextureWindow> windows;
    float glow = 1;  // how far the glow around them goes: 1 is usual, 0 none
};
using WindowsByTexture = std::map<TextId, TextureWindows>;
constexpr std::size_t MOST_WINDOWS = 64;  // on one texture

// For the walls of buildings that our Atmos mod for the recompiled game lights too: what is blue as glass, or darker than the
// wall around it. None for all others.
std::vector<TextureWindow> usualWindows(const Texture& texture);

// A picture that is on walls of the world, and the metres that it takes there.
struct WallTexture {
    TextId id;
    float width = 1, height = 1;
};
std::vector<WallTexture> wallTextures(const WorldMap& world);  // in the order of their names
