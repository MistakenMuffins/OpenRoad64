// Which gang a rider is in. The numbers are the original's.
#pragma once

#include <cstdint>

enum class Gang : std::uint8_t {
    UNKNOWN,  // not yet: the race's start takes the bike's
    THRASHERS,
    THRASHERS_2,
    RUMBLERS,
    RUMBLERS_2,
    SOLO_THRASHER_BIKE,  // in none, but on a bike like theirs
    SOLO_RUMBLER_BIKE,
    COPS,
    NONE,
};
constexpr int GANG_COUNT = 9;
