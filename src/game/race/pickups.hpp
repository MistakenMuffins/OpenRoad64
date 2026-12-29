// What lies on the road for the riders to take: weapons, repairs and more power. From the decomp's src/ai/route.c and
// src/race/race_setup.c. What it does to a rider is in physics/weapons.hpp.
#pragma once

#include "game/physics/ride.hpp"

// Everything that lies near the track, at the start of a race.
void RR_pickupsPlace(Ride& ride);
// False for one that would change nothing under this race's rules, or that they don't want.
bool isPickupUseful(const World& world, PickupKind kind);
// Plans more of them for the race: in the original only for several players and for the mode COP.
void planPickups(Ride& ride);
// Puts out those that are due, by how far the leading player is.
void spawnPickups(Ride& ride, float leader_dist);

// A place on the road that far along the track, by chance to one side.
Vec3f RR_pickupSpot(Ride& ride, float dist);
// One more there, if there are fewer than there may be.
void RR_pickupSpawn(Ride& ride, float dist);
