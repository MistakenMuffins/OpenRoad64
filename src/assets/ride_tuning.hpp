// The numbers that make the bikes ride as they do. They stand among the original's own data in the ROM.
#pragma once

#include "core/text_id.hpp"
#include "game/physics/tuning.hpp"
#include "rom_data.hpp"

// The original's numbers for its kinds of bikes, 0 to 31.
constexpr int BIKE_KIND_COUNT = 32;

// "base:bike_dumoto_500", or nothing for the three that no race uses.
TextId bikeId(int kind);

// Both throw DamagedData.
BikeTuning convertBikeTuning(RomBytes rom, int kind);
RideTuning convertRideTuning(RomBytes rom);
