// How the vehicles drive. From the decomp's src/world/traffic.c.
//
// A vehicle follows the path's nodes: it steers by itself and never swerves for a bike. It only minds the other vehicles
// and junctions. Nothing that hits it moves it. What mods can change of that is in cars/car_orders.hpp.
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
// as it is no police car. If it comes the other way, or that one is behind it and doesn't come nearer, it is taken over
// (cars/free_cars.hpp), turns round, and goes back to the traffic when the chase is over. One that a mod had taken over before stays free.
bool startChase(const World& world, Vehicle& car, RiderId rider);
// It only drives along from now on, whoever passes.
void endChase(Vehicle& car, ChaseEnd how = ChaseEnd::CALLED_OFF);
// Whom it is after now. Nobody, if it only drives.
RiderId chasedBy(const World& world, const Vehicle& car);

// Whether its siren is on: a police car's as it chases, and that of some ambulances. A mod can switch it, for any vehicle.
bool hasSiren(const Vehicle& car);

// --- Parts of it ---

// Of the original's: all lanes of a road are as wide.
float laneWidth(const PathNode& node);
// Where across the road it wants to be, seen as the race goes. Not for OVERTAKE, unless it has an order for it.
float usualOffset(const PathNode& node, const Vehicle& car, DriveMode mode);
// Each step, for one of the traffic that chases by a mod's word: it is taken over if it has to turn round for that.
void turnToChased(const World& world, const TrackPath& path, Vehicle& car, float seconds);
// Each step, for a free one: whether its chase is over, and what it does then.
void stepFreeChase(const World& world, Vehicle& car, float seconds);
void RR_trafficUpdate(Ride& ride, Vehicle& car);
// Puts its next place on the ground, tilted as the ground is.
void RR_trafficFollowGround(const Ride& ride, Vehicle& car);
// Orders RaceState::traffic by distance, the first in front, without those that are gone.
void RR_trafficSort(World& world);
