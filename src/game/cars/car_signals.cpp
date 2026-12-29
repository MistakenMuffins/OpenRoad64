#include "game/cars/car_signals.hpp"

#include <algorithm>
#include <cmath>

#include "game/world.hpp"

bool canHaveSiren(const Vehicle& car) { return car.kind == VehicleKind::POLICE_CAR || car.kind == VehicleKind::AMBULANCE; }

bool wantsSiren(const Vehicle& car) {
    if (!canHaveSiren(car)) {
        return false;
    }
    if (car.signals.siren != SirenChoice::USUAL) {
        return car.signals.siren == SirenChoice::ON;
    }
    if (car.kind == VehicleKind::AMBULANCE) {
        return car.number % 8 == 0;
    }
    // How it drives in the traffic says nothing about a free one. One that a mod sends after somebody behind it stays in its lane at first.
    return car.is_free ? car.orders.task == CarTask::CHASE && !car.orders.has_controls : car.mode == DriveMode::OVERTAKE || car.chase == CarChase::CHOSEN;
}

bool isHonking(const World& world, const Vehicle& car) { return world.step < car.signals.honk_until; }

void honk(const World& world, Vehicle& car, float seconds) {
    const long steps = std::lround(seconds * static_cast<float>(world.rules.steps_per_second));
    car.signals.honk_until = seconds > 0 ? world.step + static_cast<std::uint32_t>(std::max(steps, 1L)) : 0;  // however short, it is heard
}
