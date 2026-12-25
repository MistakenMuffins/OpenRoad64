// The computer's riders and how they ride. They stand among the original's own data in the ROM.
#pragma once

#include "game/riders/styles.hpp"
#include "rom_data.hpp"

// "base:rider_level_1_thrashers_1", "base:rider_insanity_police_2", "base:rider_player_1" and so on. Throws DamagedData.
RiderTables convertRiderTables(RomBytes rom);

// The names of the styles with these numbers: "base:drive_level_1_1", "base:fight_16", "base:pace_police".
TextId driveStyleId(int number);
TextId fightStyleId(int number);
TextId paceStyleId(int number);
