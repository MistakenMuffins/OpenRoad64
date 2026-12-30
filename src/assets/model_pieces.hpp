// The loose pieces of a model: triangles that hang together with each other, but not with the rest, such as a bike's wheels, its
// fork and its tail pipes. They are worked out from the model by one rule for all.
#pragma once

#include <cstdint>
#include <vector>

#include "game/things/thing_pieces.hpp"
#include "model.hpp"

struct ModelPieces {
    std::vector<ThingPiece> all;           // the largest first. Those beyond MOST_LOOSE_PIECES belong to the first one
    std::vector<std::uint8_t> of_corners;  // the number of the piece that each of DetailLevel::vertices belongs to
};
ModelPieces findPieces(const DetailLevel& level);
