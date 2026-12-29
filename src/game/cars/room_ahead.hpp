// How fast a car may drive with something in front of it, for the traffic as for free cars.
#pragma once

#include "game/cars/car_state.hpp"
#include "game/physics/ride.hpp"

// With `room` metres left to something that drives `other` metres a second the same way, below 0: towards it. `braking`: so many metres a
// second less in each second.
float speedWithRoom(float room, float other, float braking);

// Whether that one brakes for riders and people: by its own order, or by the rule of the race.
bool mindsRiders(const World& world, const Vehicle& car);
// So fast one of the traffic may drive because of them; a very high number if nobody is in its lane.
float speedForRiders(const World& world, const TrackPath& path, const Vehicle& car, float braking);
// The same for a free car, wherever it drives: it takes its foot off and brakes.
void brakeForRiders(const World& world, const Vehicle& car, CarControls& controls);
