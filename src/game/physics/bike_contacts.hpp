// What happens when a bike touches the ground, and when it crashes. From the decomp's src/physics/bike.c.
#pragma once

#include "game/physics/ride.hpp"

// --- For everything that hits something ---

// The impulse along `normal`, at `arm` from the body's middle, that stops the body there; never below 0.
// Times `bounce`: 1 just stops it, more throws it back. `use_next`: with the speeds and axes of the next step.
float RR_bodyContactImpulse(const Body& body, const Vec3f& normal, const Vec3f& arm, float bounce, bool use_next);
// The impulse, made smaller if the spin from it would have more energy than the body's motion has now.
// `arm_x_dir` is the arm crossed with the impulse's direction.
Vec3f RR_bodyLimitImpulse(const Body& body, const Vec3f& impulse, const Vec3f& arm_x_dir, bool use_next);
// Two pulls on a number in one step: to `low` by at most `low_step`, and to `high` by at most `high_step`. If
// `high` is the lower one, the two change places. Outside of the two both pull the same way, each doing half of
// the distance if it can. What is left of them then pulls against each other.
float RR_moveIntoRange(float number, float low, float low_step, float high, float high_step);
// The quarter of the circle that an angle from -PI to PI is in: 0 to 3, but 4 for PI itself. The original
// never uses it.
int RR_angleQuadrant(float angle);

// --- Crashes ---

// Finds out who is to blame for a crash, notes it for the bikes that he then knocks over, and tells it. The
// original calls it right before every RR_bikeCrash.
void RR_racerCrashCount(Ride& ride, Bike& bike);
// The bike goes down, and the rider comes off in this step.
void RR_bikeCrash(Ride& ride, Bike& bike);

// --- The ground ---

// Once a step, after the bike has moved: finds the ground below all its points, lets it hit the ground, lifts it
// out, and decides which wheels are on the ground, whether it is in the air and whether it crashes.
void RR_bikeGroundContacts(Ride& ride, Bike& bike);
// Moves the bike out of the ground, by how deep its wheels are, or its body if that is deepest.
void RR_bikeLiftOutOfGround(Bike& bike, float front_depth, float rear_depth, float body_depth, const HandlingRates& handling = {});
// Keeps the roll of a riding bike below 84 degrees in the next step.
void RR_bikeClampRoll(Bike& bike);
// Takes back half of the sideways push that a riding bike got in this step, so that it doesn't fall over so
// easily.
void RR_bikeDampSideImpulse(Bike& bike);
