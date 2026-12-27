// Where the people at the road come from and where they go. From the decomp's src/race/race_setup.c and
// src/world/spawn.c.
//
// The race spreads them evenly over the track; each comes about 350 metres ahead of the leading player.
#pragma once

#include "game/physics/ride.hpp"

// At the start of a race: how many come and where. Takes a random number if any do.
void planPeople(Ride& ride);
// Those that are due, by how far the leading player is.
void spawnPeople(Ride& ride, float leader_dist);
// Takes those out of the race who are too far from every player, as leaveFarTraffic().
void leaveFarPeople(Ride& ride);

// --- Parts of it ---

// One more, that far along the track.
void RR_propSpawn(Ride& ride, float dist);
// Puts them at the right or the left side of the road or in its middle, by chance.
void RR_propPlace(Ride& ride, Person& person, float dist);
