// How a free car moves: what its controls, the ground and whatever it hits do to it. Not from the original, whose vehicles only follow
// their lane. The body is that of the traffic (Vehicle::body): `pos` is the middle of the car on the ground, and pos_next is where it
// will be at the end of the next step, as the collisions of that step need it.
//
// A step is cut into parts of about 1/120 of a second, whatever the race's own steps are, so it drives the same with any of them:
//   car_body       the car as a solid body
//   car_wheels     springs, tires, brakes, and its body on the ground
//   car_solids     walls, things and other vehicles
//   car_upright    back onto its wheels
//   car_tuning     what a kind of car can do
//
// Bikes, riders and people hit it as they hit the traffic (collisions.hpp), and feel nothing else than there. It feels them
// through pushCar(). A car that has come to rest costs next to nothing until something moves it.
#pragma once

#include "game/cars/car_state.hpp"
#include "game/physics/ride.hpp"

void moveCar(Ride& ride, Vehicle& car, const CarControls& controls);

// Whether another PC may send such a car.
bool isWholeBody(const Vehicle& car);
bool isWhole(const CarMotion& motion);
