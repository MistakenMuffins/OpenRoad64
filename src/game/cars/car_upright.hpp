// Cars that can't go on by themselves: on their side or their roof, on top of something, or jammed. After some seconds they are
// turned back onto their wheels where they are, and if that doesn't help they are put next to it.
#pragma once

#include "game/cars/car_body.hpp"
#include "game/cars/car_solids.hpp"
#include "game/cars/car_state.hpp"
#include "game/physics/ride.hpp"

// Counts how long it has been like that. `depth` is how deep it is in something in this step.
void watchHelpless(const Ride& ride, CarMotion& motion, const CarBody& car, float depth);
// Whether it is turned now: then it doesn't move by itself.
bool isRighted(const CarMotion& motion);
// A step of that.
void rightCar(const Ride& ride, const NearSolids& solids, CarBody& car, CarMotion& motion);
