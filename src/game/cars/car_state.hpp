// What a free vehicle has besides that of the traffic. Plain data in Vehicle.
#pragma once

#include "game/cars/car_orders.hpp"

// Of its physics: only car_physics.cpp changes it. Where and how fast the car is, is in Vehicle::body.
struct CarMotion {
    CarControls controls;  // that it was moved with in the last step: its brake lights and its engine's sound go by them
    float steer_angle = 0;  // of the front wheels in radians, above 0 to the left
    // Taken over from the traffic before it ever had ground below it: its first step puts it on the ground, wherever that is.
    bool needs_ground = false;
    int wheels_down = 0;     // how many of the four are on the ground
    float slide = 0;         // how fast its tires slip over the ground, in metres a second; 0 while they hold
    float air_seconds = 0;   // since a wheel was last on the ground
    float still_seconds = 0;   // for so long it has stood still. Then it rests, until something moves it
    float helpless_seconds = 0;  // for so long it has lain on its side or its roof, or hung on something, and can't go on by itself
    float righting = 0;      // above 0 to 1: how far it is turned back onto its wheels
    bool was_righted = false;  // and that didn't help so far
};

// Of its driver: only the files of car_driver.hpp change it.
struct CarWay {
    bool is_done = false;  // the task's aim is reached
};

struct CarState {
    CarMotion motion;
    CarWay way;
};
