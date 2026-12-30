// Which lamps can reach which part of a picture, so that each pixel only works out those: with many lamps most of a picture's time went into
// lamps that were far away from the pixel. Only for the renderer's own files.
#pragma once

#include <array>
#include <cstdint>
#include <span>

#include "gpu_types.hpp"
#include "scene.hpp"

// One bit for each lamp, in the order of GpuView::lights.
using LampBits = std::array<std::uint32_t, LAMP_TILE_PART>;
struct LampTile {
    LampBits surfaces = {};  // those that may light something in this tile
    LampBits pools = {};     // those whose puddle may lie in it
};
static_assert(MOST_LIGHTS <= LAMP_TILE_PART * 32 && sizeof(LampTile) == LAMP_TILE_NUMBERS * sizeof(std::uint32_t));

// Row by row from the top left.
using LampTiles = std::array<LampTile, LAMP_TILES_ACROSS * LAMP_TILES_DOWN>;

// `view`: where its camera is and how it looks must be set.
void fillLampTiles(const GpuView& view, std::span<const GpuLight> lamps, LampTiles& tiles);
