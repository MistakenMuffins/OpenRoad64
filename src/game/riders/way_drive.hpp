// A driver of our own for the computer's riders, for whatever the original's (cpu_drive.hpp) can't do: ride against the race, to a
// place beside the road, slowly in their lane, or stand still. It looks at a point ahead of them and leans the bike there, by the same
// controls and physics as everybody.
#pragma once

#include "game/riders/cpu_rider.hpp"
#include "game/riders/orders.hpp"
#include "game/riders/way.hpp"

constexpr float TIGHTEST_CURVE = 8;  // metres: no bike turns in less, see turnWithCurve() in bike_step.cpp
constexpr float NO_SPEED = 1000;     // metres a second: no limit

// How somebody wants to ride along the road.
struct WayPlan {
    float offset = 0;  // to the right of its middle, as they see it
    float speed = 0;   // at most
    Aim goes_for;      // that they don't get out of the way of
    bool dodges = true;
    float curve_margin = 1;  // how much of the grip that they use in bends: DriveStyle::corner_grip and this
};

// So far ahead that they see all that matters at their speed.
RoadAhead lookAhead(const CpuRider& self, bool is_backward);

RideControls rideAlong(CpuRider& self, const RoadAhead& road, const WayPlan& plan);
// Straight to a place. If it is so close beside them that no bike could turn there, they first ride on a little.
RideControls rideStraight(CpuRider& self, const Vec2f& to, float speed);
// As tight as they can to one side: -1 left, 1 right.
RideControls rideCircle(CpuRider& self, float side, float speed);
// Brakes, and then stands there upright.
RideControls standStill(CpuRider& self);

// The speed from which they can still brake down to `then` in that distance.
float speedToBrake(const CpuRider& self, float then, float dist);
float headingAlong(const Rider& rider, const Vec2f& along);  // 1: he looks along that way, -1: back
