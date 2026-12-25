// Which models the riders have. From the decomp's src/world/spawn.c.
#pragma once

#include "core/text_id.hpp"
#include "game/world.hpp"

TextId riderModel(SeatKind seat, const RiderFigure& figure);
// "base:model_bike_dumoto_500" for "base:bike_dumoto_500".
TextId bikeModel(const TextId& bike);
