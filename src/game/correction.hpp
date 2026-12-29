// How far a rider is shown from where he is in the World. Online the host may say that somebody rode another way than we
// thought. His place in the World is right at once; in the picture he glides there, so that nobody sees him jump.
#pragma once

#include "game/core/quat.hpp"
#include "game/world.hpp"

// Of somebody in a vehicle the bike is the vehicle, and that is corrected with them.
struct RiderCorrection {
    RiderId id;
    Vec3f bike_place = {};  // to add to the World's
    Vec3f rider_place = {};
    Quat bike_turn = {};  // to turn by after the World's rotation
    Quat rider_turn = {};
};
