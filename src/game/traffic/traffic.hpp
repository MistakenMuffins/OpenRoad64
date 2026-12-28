// How the vehicles drive. From the decomp's src/world/traffic.c.
//
// A vehicle follows the path's nodes: it steers by itself and never swerves for a bike. It only minds the other vehicles
// and junctions. Nothing that hits it moves it.
//
// By steps, as in the original, and not by time: how fast it moves across the road and how fast it turns to it. So with
// more steps a second they change lanes a little quicker.
#pragma once

#include <vector>

#include "game/physics/ride.hpp"

// All of them, at the end of a step. Those that had left the world before are gone then.
void moveTraffic(Ride& ride);

// --- Police cars by a mod's word ---

// From now on it is after that one: for PoliceRules::car_chase_seconds, or until they are out of the race. False if it can't be,
// as it is no police car or comes the other way.
bool startChase(const World& world, Vehicle& car, RiderId rider);
// It only drives along from now on, whoever passes.
void endChase(Vehicle& car, ChaseEnd how = ChaseEnd::CALLED_OFF);
// Whom it is after now. Nobody, if it only drives.
RiderId chasedBy(const World& world, const Vehicle& car);

// --- Parts of it ---

void RR_trafficUpdate(Ride& ride, Vehicle& car);
// Puts its next place on the ground, tilted as the ground is.
void RR_trafficFollowGround(const Ride& ride, Vehicle& car);
// Orders RaceState::traffic by distance, the first in front, without those that are gone.
void RR_trafficSort(World& world);
