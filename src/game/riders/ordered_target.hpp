// Whom a mod wants a rider of the computer to go for: RiderOrders::target. The original's riders only know each other. These also
// go for people at the road, and ride up to vehicles and places.
//
// Another rider is attacked as the original does it (cpu_attack.hpp), only that nobody asks for their own chances and gangs.
#pragma once

#include <optional>

#include "game/riders/cpu_rider.hpp"

// Null if they choose for themselves, or a player rides.
const Aim* orderedTarget(const Rider& rider);
// Null if it isn't a rider, or one who can't be reached now.
const Rider* orderedRider(const World& world, const Rider& rider);
const Person* orderedPerson(const World& world, const Rider& rider);

// Where on the road to be for a person, a vehicle or a place that comes near: metres to the right of the riders' line. It can be on
// the shoulder. Nothing if none of these is near, or ahead of them.
std::optional<float> offsetForOrder(const CpuRider& self);

// For what they do in this step, while they are after a person: the buttons for a blow that hits as they pass.
void strikeAtPerson(CpuRider& self, const Person& person, RideButtons& held);

// --- For the side of a blow, which goes to the nearest rider otherwise ---

// The one that they are to hit, if a blow could reach them soon.
Rider* orderedVictim(World& world, const Rider& rider);
// 1 left, -1 right. Nothing if there is no such person, or none that they pass soon.
std::optional<float> sideOfOrderedPerson(const World& world, const Rider& rider);
