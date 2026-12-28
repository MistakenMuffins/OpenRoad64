// What a rider of the computer does in each step. From the decomp's src/ai/racer.c.
#pragma once

#include <optional>

#include "game/riders/cpu_rider.hpp"

// In the race: finds their place on the path, and then leans, steers, and works the throttle and the buttons.
void RR_cpuDrive(CpuRider& self);
// After the finish: the bike rolls on by itself.
void RR_racerRunControls(Ride& ride, Rider& rider);

// --- RR_cpuDrive in two halves, between which RR_cpuAttack presses its buttons ---

// Where they are and where and how fast they want to ride. Nothing in a step in which they don't touch the controls.
std::optional<RideControls> planRide(CpuRider& self);
void carryOut(CpuRider& self, RideControls controls);

// --- Parts of it ---

// Three times slow beside the road.
bool RR_cpuIsStuck(CpuRider& self);
// Where they will be after that many seconds.
// The longer both wheels are short of grip, the less they lean.
float easeOff(CpuRider& self, float lean);
Vec2f RR_racerPredictPos(const Rider& rider, float seconds);
float RR_racerForwardSpeed(const Rider& rider);
// CpuState::smooth_speed and smooth_accel.
void RR_racerSmoothReset(CpuState& cpu);
void RR_racerSmoothUpdate(const Ride& ride, Rider& rider);
