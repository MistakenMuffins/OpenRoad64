// One step of a bike: how its forces move and turn it, its wheels and its engine. From the decomp's
// src/physics/bike.c.
#pragma once

#include "game/physics/ride.hpp"

// Moves the bike by one step, after RR_bikeForces and RR_bikeApplyControls. Then it works out where the bike will
// be after the next one, for its forces.
void RR_bikeUpdate(Ride& ride, Bike& bike);

// --- Parts of it. Others use some of them too. ---

// Turn the bike by one step, each for other states: the first when it slides, flies, stands or lies, the others
// when it rides below 2 metres a second, with tires at their limit, and with full grip or in a wheelie.
void RR_bikeIntegrateAngular(Bike& bike, const StepLength& length);
void RR_bikeIntegrateAngularSlow(Bike& bike, const StepLength& length);
void RR_bikeIntegrateAngularSkid(Bike& bike, const StepLength& length);
void RR_bikeIntegrateAngularGrip(Bike& bike, const StepLength& length);

// How fast a wheel turns after this step's forces.
void RR_bikeWheelSpinUpdate(Bike& bike, BikeWheel& wheel, const StepLength& length);
// The wheel slides from the next step on.
void RR_bikeWheelStartSlide(BikeWheel& wheel);
// What a tire holds in this step, after the contact forces.
void RR_bikeWheelUpdateGrip(Ride& ride, Bike& bike, BikeWheel& wheel);

// The engine, the states of the wheels and that of the bike, after it has moved and when it crashes.
void RR_bikeUpdateState(Ride& ride, Bike& bike);
// How far the bike may lean, for the controls.
void RR_bikeUpdateLeanLimits(const Ride& ride, Bike& bike);

// These turn the body's angles a part of the way: its pitch to the ground's or to a wheelie's, its heading to
// where the bike is going.
void RR_bikePitchToGround(Bike& bike);
void RR_bikeAlignToTravel(Bike& bike, const HandlingRates& handling = {});
void RR_bikeWheelieAlign(Bike& bike, const HandlingRates& handling = {});
void RR_bikeYawToVelocity(Bike& bike, float strength, const HandlingRates& handling = {});
