// What a free car can do, for its physics and for whoever drives it and has to brake and turn in time. Plain numbers with one meaning
// each, so that they can come from a file later.
//
// They are what the car really does on a dry, level road, as car_physics_test measures it. Other ground holds the tires less:
// gripOn().
#pragma once

#include "game/physics/tuning.hpp"
#include "game/traffic/vehicle.hpp"

struct CarTuning {
    float mass = 1500;          // kilograms
    float acceleration = 5;     // metres a second, more in each second, from standing. It gets less towards `fastest`
    float fastest = 60;         // metres a second
    float fastest_back = 8;
    float braking = 9;          // metres a second less in each second
    float grip = 8;             // metres a second squared to the side, before it slides
    float most_steer = 0.6f;    // radians, of the front wheels when it stands
    float weight_height = 0.55f;  // metres: how high the middle of its weight is. The higher, the sooner it rolls over
    float spring_rate = 2.2f;   // how many times a second it swings up and down on its springs
};

// By its kind and size, and what mods have changed about it.
CarTuning tuningOf(const Vehicle& car);

// What a car loses in each second by itself, in metres a second: as it rolls ...
constexpr float ROLLS_OUT = 0.4f;
// ... and, times the square of its speed, by the air. So much that at its highest speed the engine just holds against it.
float airDrag(const CarTuning& tuning);

// The part of the grip and the braking that is left on such ground: 1 on a road.
float gripOn(const SurfaceTunings& surfaces, Surface surface);

// The circle that its middle can drive in at that speed without sliding, in metres: to be on the safe side a little more than it needs.
float turnRadius(const Vehicle& car, const CarTuning& tuning, float speed, float grip_part = 1);
// And the other way round: how fast it can drive in such a circle. 0 if it can't turn that tightly at all.
float turnSpeed(const Vehicle& car, const CarTuning& tuning, float radius, float grip_part = 1);
// How many metres it needs to get down from one speed to another with the brake all down, also a little more than it really does.
// Not for a slope.
float brakeDistance(const CarTuning& tuning, float from_speed, float to_speed, float grip_part = 1);
