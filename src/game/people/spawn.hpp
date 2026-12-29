// Where the people at the road come from and where they go. From the decomp's src/race/race_setup.c and
// src/world/spawn.c.
//
// The race spreads them evenly over the track; each comes about 350 metres ahead of the leading player.
#pragma once

#include "game/physics/ride.hpp"

// --- Whoever comes along the track ---

// At the start of a race: how many come and where. Takes a random number if any do.
void planPeople(Ride& ride);
// Those who stand there when the race begins, in modes that have some (ModeRules::people_at_start).
void placeFirstPeople(Ride& ride);
// Those who come once somebody is near the finish (ModeRules::people_at_finish). front_dist: how far the first who isn't
// the police is; leader_dist: how far the leading player is.
void spawnPeopleAtFinish(Ride& ride, float front_dist, float leader_dist);
// Those that are due, by how far the leading player is.
void spawnPeople(Ride& ride, float leader_dist);
// Takes those out of the race who are too far from every player, as leaveFarTraffic().
void leaveFarPeople(Ride& ride);

// --- Anybody else ---

// One more with their feet at that place, turned to `heading`. They stay there (Person::is_kept) until they fall off the
// world or are removed. Nobody, if there is no such skin. Takes no random numbers. May be called before the race begins.
PersonId addPerson(World& world, const Vec3f& place, float heading, int skin);
// The same for somebody whom a free roam brings (race/roam.hpp): they leave again. Takes a random number.
PersonId addRoamingPerson(World& world, const Vec3f& place, float heading);
// Puts them on the ground in the next step, however far above or below it they are. Without ground there they leave the race.
void putOnGround(Person& person);
// Nothing happens if they are gone already.
void removePerson(World& world, PersonId id);

// --- Parts of it ---

// One more, that far along the track.
void RR_propSpawn(Ride& ride, float dist);
// Puts them at the right or the left side of the road or in its middle, by chance.
void RR_propPlace(Ride& ride, Person& person, float dist);
