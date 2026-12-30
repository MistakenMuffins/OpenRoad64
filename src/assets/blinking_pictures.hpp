// Lamps that go on and off in an animated picture, such as those on the roofs of the police.
#pragma once

#include <cstdint>
#include <optional>
#include <vector>

#include "assets/texture.hpp"
#include "game/object_lights.hpp"

// A lamp in a picture: pixels next to each other that go on and off together.
struct BlinkingSpot {
    float u = 0, v = 0;  // its middle
    float part = 0;      // of the picture
    LightColor color;    // while it shines
    std::uint32_t on_frames = 0;
};
std::vector<BlinkingSpot> blinkingSpots(const Texture& texture);

// The picture with one frame more, its last one, in which all of these lamps are off. Nothing if it has none.
std::optional<Texture> withDarkFrame(const Texture& texture);
