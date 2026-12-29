// What a free vehicle has besides that of the traffic. Plain data in Vehicle.
#pragma once

#include "game/cars/car_orders.hpp"

// Of its physics: only car_physics.cpp changes it.
struct CarMotion {
    CarControls controls;  // that it was moved with in the last step: its brake lights and its engine's sound go by them
    float steer_angle = 0;  // of the front wheels in radians, above 0 to the left
};

// Of its driver: only the files of car_driver.hpp change it.
struct CarWay {
    bool is_done = false;  // the task's aim is reached
};

struct CarState {
    CarMotion motion;
    CarWay way;
};
