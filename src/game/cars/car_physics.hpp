// How a free car moves: what its controls, the ground and whatever it hits do to it. Not from the original, whose vehicles only follow
// their lane. The body is that of the traffic (Vehicle::body): `pos` is the middle of the car on the ground, and pos_next is where it
// will be at the end of the next step, as the collisions of that step need it.
#pragma once

#include "game/cars/car_state.hpp"
#include "game/physics/ride.hpp"

void moveCar(Ride& ride, Vehicle& car, const CarControls& controls);
