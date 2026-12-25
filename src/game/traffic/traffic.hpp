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

// Oldest first: the order in which they move and collide. The numbers of the slots say nothing about that.
std::vector<VehicleId> vehiclesByAge(const World& world);

// --- Parts of it ---

void RR_trafficUpdate(Ride& ride, Vehicle& car);
// Puts its next place on the ground, tilted as the ground is.
void RR_trafficFollowGround(const Ride& ride, Vehicle& car);
// Orders RaceState::traffic by distance, the first in front, without those that are gone.
void RR_trafficSort(World& world);
