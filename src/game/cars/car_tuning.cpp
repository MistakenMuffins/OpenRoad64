#include "game/cars/car_tuning.hpp"

#include "game/core/angles.hpp"
#include "game/core/numbers.hpp"

CarTuning tuningOf(const Vehicle& car) {
    switch (car.kind) {
        case VehicleKind::PICKUP_TRUCK: return {.mass = 2200, .acceleration = 4.5f, .fastest = 52, .grip = 7};
        case VehicleKind::TRUCK: return {.mass = 9000, .acceleration = 2.5f, .fastest = 38, .fastest_back = 5, .braking = 7, .grip = 5.5f};
        case VehicleKind::POLICE_CAR: return {.mass = 1800, .acceleration = 6.5f, .fastest = 72, .braking = 10, .grip = 9};
        case VehicleKind::AMBULANCE: return {.mass = 3500, .acceleration = 3.5f, .fastest = 45, .braking = 8, .grip = 6};
        case VehicleKind::CAR: break;
    }
    return {};
}

float turnRadius(const Vehicle& car, const CarTuning& tuning, float speed) {
    return RR_maxF(car.wheelbase / consoleTan(tuning.most_steer), speed * speed / tuning.grip);
}
