// Cars that are taken over from the traffic and given back to it, and those that mods put into the world.
#pragma once

#include "game/physics/ride.hpp"

// From now on it is free and drives on along the road; nothing else changes in this moment. It stays in the race however far from the
// players it is, until it is given back or removed. A chase ends with it. Nothing happens to one that is free already, but for one on its
// way back to the traffic, and one that is only free because it chases (startChase): that is the mod's from now on.
void takeOver(const World& world, Vehicle& car);
// It is one of the traffic again, with all that the traffic knows of it: at once if it is where one of the traffic would be, and looks
// along the road. Else it is on its way there (CarTask::REJOIN) and stays free until then. If no player is near it leaves the race
// meanwhile, as the others do. Its controls are over with it; the single decisions in CarOrders stay. In a free roam the traffic is free too,
// so there it just drives on (Vehicle::is_roaming).
void giveBack(const World& world, Vehicle& car);
// Whether it is on its way back. Not while somebody else has its controls: then it is theirs until they let go of them.
bool comesBack(const Vehicle& car);
// A new free one that stands anywhere in the world. `model` is a number as for addVehicle(), `heading` in radians. None if there is no
// such model.
VehicleId addFreeCar(World& world, int model, const Vec3f& pos, float heading);
// After it was put somewhere else. This looks through the whole path; from then on each step only looks around there.
void findPlaceOnPath(const World& world, Vehicle& car);

// --- Every step, from RR_trafficUpdate ---

void stepFreeCar(Ride& ride, Vehicle& car);
// At the end of a step, for all vehicles: who or what has left the race is no aim any more. From tidyOrders().
void tidyCarOrders(World& world);

// Whether another PC may send this.
bool isWhole(const CarOrders& orders);
bool isWhole(const CarValues& values);
bool isWhole(const CarState& state);
