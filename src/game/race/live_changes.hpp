// Changes to a race that is already running, where a new rule alone isn't enough: what comes along the road is planned at
// its start. For whoever runs the race, between two steps. They take random numbers of the race.
#pragma once

#include "game/physics/ride.hpp"

// How many come along the road from now on, for each kilometre. Those who are there already stay.
void setTraffic(World& world, float per_km);
void setPeople(World& world, float per_km);
void setPolice(World& world, float per_km);

// One comes to the road now, `ahead` metres before the leading player. Nothing happens where there is no place for it.
void sendVehicle(Ride& ride, float ahead);
void sendPerson(Ride& ride, float ahead);
void sendPolice(Ride& ride, float ahead);

void clearVehicles(World& world);
void clearPeople(World& world);
