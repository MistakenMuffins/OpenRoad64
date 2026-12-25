// The original's gangs. Its shops belong to THRASHERS and RUMBLERS; the _2 ones ride the other bikes of the same kind.
#pragma once

#include <cstdint>

enum class Gang : std::uint8_t {
    NOBODY,  // not known yet
    THRASHERS,
    THRASHERS_2,
    RUMBLERS,
    RUMBLERS_2,
    SOLO_THRASHER_BIKE,  // in no gang, on a bike like those of the Thrashers
    SOLO_RUMBLER_BIKE,
    POLICE,
    NONE,  // on any other bike
};
constexpr int GANG_COUNT = 9;
