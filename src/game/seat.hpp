// A rider who sits in something else than on the bike, by a mod's word: a vehicle, or an object that the mod moves. Plain data in
// Rider: things/seats.hpp has what comes of it.
#pragma once

#include "game/object_id.hpp"
#include "game/race/standing.hpp"
#include "game/vehicle_id.hpp"

constexpr float FITS_SIZE = -1;

struct Seat {
    // One of the two. Neither: on the bike, as always.
    VehicleId vehicle;
    ObjectId object;
    bool drives = false;      // the vehicle does what they steer
    bool is_players = false;  // a player got in. If the computer takes over, it goes on by bike

    // Of the usual view, in metres, or as it fits the size of the thing.
    float camera_distance = FITS_SIZE;
    float camera_height = FITS_SIZE;  // of the middle of the picture, above the thing's foot

    // --- For the next step ---
    bool leaves = false;
    JoinPlace way_out;  // not set: beside the thing, as fast as it is
};
constexpr float FARTHEST_CAMERA = 500;
