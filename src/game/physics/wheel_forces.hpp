// What the engine, the brake and the tires do to a bike's wheels. From the decomp's src/physics/bike.c.
#pragma once

#include "game/physics/bike.hpp"

struct Ride;

// The torque with which the brake holds the front wheel. It grows while the brake is held; a jammed wheel
// is held even harder. Also limits Bike::brake_timer.
float RR_bikeBrakeTorque(Bike& bike);
// The torque the engine gives now, before the gears. Below 0 it slows the bike.
float RR_bikeEngineTorque(const Bike& bike);
// The engine's force where the rear tire meets the ground.
float RR_bikeDriveForce(const Bike& bike);

// Sets all forces to 0, for the next step's sums.
void RR_bikeClearForces(Bike& bike);
// Add a wheel's force and the torque it makes to the bike's body.
void RR_bikeWheelAddForce(Bike& bike, const BikeWheel& wheel);
void RR_bikeWheelAddTorque(Bike& bike, const BikeWheel& wheel);

struct TireGrip {
    float friction;  // between the gripping and the sliding one
    float force;     // along the ground
    float limit;     // the most that the tire holds
};
// Checks a wheel's force against its grip, when riding or in a wheelie. Over the limit the tire slides in
// part (BikeWheel::sliding_fract). The force itself isn't changed.
TireGrip RR_bikeWheelGrip(const Ride& ride, const Bike& bike, BikeWheel& wheel);
// What the ground does to a wheel that rolls or stands, besides carrying the bike: drag, and the limit of
// what the tire holds.
void RR_bikeWheelRollForces(const Ride& ride, Bike& bike, BikeWheel& wheel);
// Decides whether a sliding wheel grips again.
void RR_bikeWheelSlideEnd(const Ride& ride, const Bike& bike, BikeWheel& wheel);

// How hard it is to turn a body about an axis, roughly: exact only along one of its own axes. `use_next`:
// with its axes after this step.
float RR_bodyInertiaAbout(const Body& body, const Vec3f& axis, bool use_next);
