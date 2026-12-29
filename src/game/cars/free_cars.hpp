// Cars that are taken over from the traffic and given back to it, and those that mods put into the world.
#pragma once

#include "game/physics/ride.hpp"

// From now on it is free and drives on along the road; nothing else changes in this moment. It stays in the race however far from the
// players it is, until it is given back or removed. Nothing happens to one that is free already.
void takeOver(const World& world, Vehicle& car);
// It is one of the traffic again, at once if it is in a lane of the race's road, else as soon as it got there (CarTask::REJOIN).
void giveBack(const World& world, Vehicle& car);
// A new free one that stands anywhere in the world. `model` is a number in Content::vehicles, `heading` in radians. None if there is no
// such model.
VehicleId addFreeCar(World& world, int model, const Vec3f& pos, float heading);

// --- Every step, from RR_trafficUpdate ---

void stepFreeCar(Ride& ride, Vehicle& car);
// At the end of a step, for all vehicles: who or what has left the race is no aim any more. From tidyOrders().
void tidyCarOrders(World& world);

// Whether another PC may send this.
bool isWhole(const CarOrders& orders);
bool isWhole(const CarState& state);
