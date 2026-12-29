#include "game/cars/car_tuning.hpp"

#include <cmath>

#include "game/core/angles.hpp"
#include "game/core/numbers.hpp"

namespace {

// Of the grip in turnRadius() and turnSpeed(): the rest is for the way into the bend.
constexpr float SAFE_PART = 0.92f;

// The middle of the rear axle drives in the smallest circle that the wheels can point to, and the car's own middle is half a wheelbase
// further out.
float smallestRadius(const Vehicle& car, const CarTuning& tuning) {
    constexpr float SHORTEST = 0.2f;  // metres: without any length there would be no circle to divide by
    const float wheelbase = RR_maxF(car.wheelbase, SHORTEST);
    const float rear = wheelbase / consoleTan(tuning.most_steer);
    return std::sqrt(rear * rear + wheelbase * wheelbase * 0.25f);
}

}  // namespace

CarTuning tuningOf(const Vehicle& car) {
    CarTuning tuning;
    switch (car.kind) {
        case VehicleKind::PICKUP_TRUCK: tuning = {.mass = 2200, .acceleration = 4.5f, .fastest = 52, .braking = 8.5f, .grip = 7}; break;
        case VehicleKind::TRUCK:
            tuning = {.mass = 9000, .acceleration = 2.5f, .fastest = 38, .fastest_back = 5, .braking = 7, .grip = 5.5f, .spring_rate = 1.8f};
            break;
        case VehicleKind::POLICE_CAR: tuning = {.mass = 1800, .acceleration = 6.5f, .fastest = 72, .fastest_back = 12, .braking = 10, .grip = 9}; break;
        case VehicleKind::AMBULANCE: tuning = {.mass = 3500, .acceleration = 3.5f, .fastest = 45, .braking = 8, .grip = 6, .spring_rate = 2}; break;
        case VehicleKind::CAR: break;
    }
    tuning.mass = car.mass > 0 ? car.mass : tuning.mass;
    tuning.weight_height = car.height * (car.height > 2.5f ? 0.3f : 0.36f);
    tuning.grip *= car.values.grip;
    tuning.most_steer *= car.values.steering;
    tuning.acceleration *= car.values.power;
    tuning.braking *= car.values.braking;
    tuning.fastest *= car.values.top_speed;
    tuning.fastest_back *= car.values.top_speed;
    return tuning;
}

float airDrag(const CarTuning& tuning) { return RR_maxF(tuning.acceleration - ROLLS_OUT, 0.1f) / RR_maxF(tuning.fastest * tuning.fastest, 1); }

float gripOn(const SurfaceTunings& surfaces, Surface surface) { return RR_clampF(surfaces[surface].friction.grip, 0.1f, 1); }

float turnRadius(const Vehicle& car, const CarTuning& tuning, float speed, float grip_part) {
    return RR_maxF(smallestRadius(car, tuning), speed * speed / (tuning.grip * grip_part * SAFE_PART));
}

float turnSpeed(const Vehicle& car, const CarTuning& tuning, float radius, float grip_part) {
    return radius < smallestRadius(car, tuning) ? 0 : std::sqrt(radius * tuning.grip * grip_part * SAFE_PART);
}

float brakeDistance(const CarTuning& tuning, float from_speed, float to_speed, float grip_part) {
    constexpr float REACTS = 0.02f;   // seconds: on the mean half of one of the race's steps goes by before it brakes
    if (!(from_speed > to_speed)) {
        return 0;
    }
    // The air helps, by the square of the speed: here its mean on the way.
    const float mean_square = (from_speed * from_speed + to_speed * to_speed) * 0.5f;
    const float air = airDrag(tuning) * mean_square;
    return from_speed * REACTS + (from_speed * from_speed - to_speed * to_speed) / (2 * (tuning.braking * grip_part + ROLLS_OUT + air));
}
