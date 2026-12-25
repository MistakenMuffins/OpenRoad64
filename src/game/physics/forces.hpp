// What the ground, gravity and the air do to a bike in a step. From the decomp's src/physics/contact.c.
// The engine, the brake and the tires are in wheel_forces.hpp.
#pragma once

#include "game/physics/bike.hpp"
#include "game/physics/wheel_forces.hpp"

struct Ride;

// All forces on a bike for this step, before the controls and RR_bikeUpdate. They are added to the body's
// force and torque.
void RR_bikeForces(Ride& ride, Bike& bike);

// The part of it for each BikeState: the forces that hold the wheels on the ground (BikeWheel::force).
void RR_bikeForcesStopped(const Ride& ride, Bike& bike);
void RR_bikeForcesRiding(Ride& ride, Bike& bike);  // the bike crashes if it finds no good answer
void RR_bikeForcesRearSlide(Ride& ride, Bike& bike);
void RR_bikeForcesFrontSlide(Ride& ride, Bike& bike);
void RR_bikeForcesSliding(Ride& ride, Bike& bike);
void RR_bikeForcesBurnout(const Ride& ride, Bike& bike);
void RR_bikeForcesWheelie(const Ride& ride, Bike& bike);
void RR_bikeForcesStoppie(const Ride& ride, Bike& bike);
void RR_bikeForcesWheelieSlide(const Ride& ride, Bike& bike);
void RR_bikeForcesStoppieSlide(const Ride& ride, Bike& bike);
void RR_bikeForcesDown(Ride& ride, Bike& bike);

// The force along the ground's normal that brings a mass back to the ground's height: up when it is `depth`
// in the ground, down when it is above it (depth < 0). Bikes, riders and props use it.
float RR_groundSpringForce(const Ride& ride, float depth, const Vec3f& normal, float mass);

// --- For riders too ---

// A force on the body at `arm` from its middle, which also turns it.
void addForceAt(Body& body, const Vec3f& arm, const Vec3f& force);
// Which way the place at `arm` slides over the ground in the next step. 1 long.
Vec3f slideDirection(const Body& body, const Vec3f& arm, const Vec3f& normal);
// What slows it down: `factor` is only for moving, not for turning.
void addDrag(const Ride& ride, Body& body, float factor);
