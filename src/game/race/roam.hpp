// Free roam (ModeRules::roams): no race, everybody rides where they like on all roads of the world. The original has nothing like it.
//
// What the race does along its track happens here around each player instead: cars, people and pickups come out of sight on the roads near
// them and leave when nobody is near any more, and whoever crashes goes on at the nearest road. The cars are free ones
// (game/cars/free_cars.hpp), as only those find their way on all roads. Everything needs Content::road_map; without it nobody comes, and
// riders are put back as in a race.
#pragma once

#include <optional>

#include "game/physics/ride.hpp"

// When the riders stand at the start: the first people and cars, some of them nearer than later.
void fillRoads(Ride& ride);
// In each step of the ride: whoever is missing comes.
void spawnRoaming(Ride& ride);
// Takes the cars and people out that are far from every player, and cars that stand somewhere unseen. Who was put there by a mod stays.
void leaveFarRoaming(Ride& ride);

// PathPos::normal and road_offset beside the nearest road, whichever that is. Fights go by them.
void followNearestRoad(const Ride& ride, Rider& rider);
// On the nearest road to where they are, in the lane that leads where they rode. False if somebody else was put back in this step.
bool putBackOnNearestRoad(Ride& ride, Rider& rider);

// Where a rider can go on.
struct RoamPlace {
    Vec3f pos;  // on the ground
    float heading = 0;
};
// In a free lane of a road, as near to `pos` as there is room. `way` is where they want to go, 1 long.
std::optional<RoamPlace> freeLaneNear(const Ride& ride, RiderId rider, const Vec3f& pos, const Vec2f& way);
