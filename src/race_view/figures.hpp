// Which models and clothes the riders have. From the decomp's src/world/spawn.c.
#pragma once

#include "core/text_id.hpp"
#include "game/world.hpp"

// The original's 45 characters: 10 men and 10 women for sports bikes, the same for cruisers, 5 of the
// police. Which rider has which number is in the decomp's src/ai/racer_profiles.c.
constexpr int ORIGINAL_SKIN_COUNT = 45;
RiderFigure originalFigure(int number);

TextId riderModel(SeatKind seat, const RiderFigure& figure);
// "base:model_bike_dumoto_500" for "base:bike_dumoto_500".
TextId bikeModel(const TextId& bike);
