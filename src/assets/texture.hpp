// Pictures for models, the ground, text and the screen, as the PC wants them.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "rom_data.hpp"

// How a picture is put over what is behind it. Everything in the world also gets the fog's colour
// with the distance.
enum class DrawMode : std::uint8_t {
    SOLID,        // all alphas are 255
    CUT_OUT,      // holes with hard edges: each alpha is 0 or 255
    SEE_THROUGH,  // mixed by alpha. Hidden by what is nearer, but hides nothing itself: draw it last
};

struct Texture {
    std::string original_name;  // from the ROM, cut off after 20 characters: "blimp01.bmp"; sprites have none
    int width = 0;
    int height = 0;
    DrawMode draw_mode = DrawMode::SOLID;
    bool repeats = true;     // beyond its edges it goes on with the other side, else with its last pixels
    int frame_count = 1;     // more if it is animated
    float frame_seconds = 0;  // how long each is shown
    // Red, green, blue and alpha of each pixel, row by row from the top, all frames one after the
    // other. Pictures without colours of their own, which the game tints, have the same value in all four.
    std::vector<std::uint8_t> pixels;

    std::size_t frameBytes() const { return std::size_t(4) * width * height; }
    bool operator==(const Texture&) const = default;
};

// In the ROM all pictures but those of the letters are stored upside down.
enum class RowOrder { BOTTOM_UP, TOP_DOWN };

// The texture that starts at `offset` in `file`. Throws DamagedData.
Texture convertTexture(RomBytes file, std::int64_t offset, RowOrder order = RowOrder::BOTTOM_UP);

// Sprite number `number` of a sprite bank: `bank` has the lists, `data` the pixels and palettes.
// The bank's empty places give a texture without pixels. Throws DamagedData.
Texture convertSprite(RomBytes bank, RomBytes data, std::uint32_t number);
std::uint32_t countSprites(RomBytes bank);
