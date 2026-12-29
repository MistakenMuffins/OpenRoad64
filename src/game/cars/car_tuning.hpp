// What a free car can do, for its physics and for whoever drives it and has to brake and turn in time.
#pragma once

#include "game/traffic/vehicle.hpp"

struct CarTuning {
    float mass = 1500;         // kilograms
    float acceleration = 5;    // metres a second, more in each second, from standing
    float fastest = 60;        // metres a second
    float fastest_back = 8;
    float braking = 9;         // metres a second less in each second
    float grip = 8;            // metres a second squared to the side, before it slides
    float most_steer = 0.6f;   // radians, of the front wheels when it stands
};

// By its kind and size.
CarTuning tuningOf(const Vehicle& car);
// The circle that it can turn in at that speed without sliding: metres from its middle.
float turnRadius(const Vehicle& car, const CarTuning& tuning, float speed);
