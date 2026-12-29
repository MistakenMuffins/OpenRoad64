// One step of a rider: on his bike, thrown off it, on the ground; and getting on and off. From the decomp's
// src/physics/rider.c. His blows are in attack.hpp, what he picks up in weapons.hpp.
#pragma once

#include "game/physics/ride.hpp"

// Gives a rider full health for a race and sets him up. RiderBody::seat has to be right by then, as for
// RR_riderReset, and RR_bikeRiderGetOn comes after both.
void RR_riderInit(RiderBody& rider);
// Makes him ready for the start, or to be put back on the road: healthy, still and off the bike.
void RR_riderReset(RiderBody& rider);
// Sits him on his bike: the two become one body with the mass of both.
void RR_bikeRiderGetOn(Ride& ride, Rider& rider);

// The forces on him for this step, if he is off the bike; on it, RR_bikeForces does that.
void RR_riderGravityDrag(const Ride& ride, RiderBody& rider, float gravity_by_mods = 1);
// What pushed him on his bike also pushes the bike.
void RR_riderImpulsesToBike(const RiderBody& rider, Bike& bike);
// Moves him by one step, after his bike. He comes off it if both move too differently, if his health is 0,
// or if RiderBody::launch_me is set.
void RR_riderUpdate(Ride& ride, Rider& rider);

// --- Parts of it ---

void RR_riderBodyParams(Body& body, SeatKind seat);  // mass, spheres and so on of a rider off the bike
void RR_riderBodyReset(Body& body, SeatKind seat);
void RR_riderSpheresLying(Body& body);
void RR_bikeRiderGetOff(Ride& ride, Rider& rider);
void RR_bikeRiderMergeMass(Bike& bike, RiderBody& rider);
void RR_bikeRiderSplitMass(const Ride& ride, Rider& rider);
// Off the bike: lets him hit the ground, lifts him out of it, and decides whether he is in the air.
void RR_riderGroundContacts(Ride& ride, RiderBody& rider);
// How deep his feet and head will be in the ground, for the forces of the next step.
void RR_riderGroundHeights(const Ride& ride, RiderBody& rider);
void RR_riderGroundForces(const Ride& ride, RiderBody& rider);
void RR_riderGroundForcesOneEnd(const Ride& ride, RiderBody& rider);
