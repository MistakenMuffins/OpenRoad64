// How fast the computer's riders ride. From the decomp's src/ai/pace.c.
#pragma once

#include "game/riders/cpu_rider.hpp"

// The throttle and the brake: for the bends ahead, and for the first player's pace.
void RR_cpuSetThrottle(CpuRider& self, RideButtons& held, float& throttle);
// What a mod has ordered instead: RiderOrders::speed, without a thought for the others, and never above most_speed. The first only
// if they ride as they like, and don't do a task.
void followSpeedOrders(CpuRider& self, RideButtons& held, float& throttle, bool rides_freely);
// The part of the throttle that they open at most.
float throttleShare(const CpuRider& self);

// --- Parts of it ---

// Whether the front tire has grip to spare for it.
bool canBrake(const CpuRider& self);
// The throttle to go slower with. They don't let go of it at once, which would brake the rear wheel too hard.
float easedThrottle(const Bike& bike);

// --- And for the tests ---

constexpr float NO_SPEED_LIMIT = 447.03f;  // 1000 mph

// How much of the throttle they use while far ahead of the first player.
float RR_cpuAheadThrottle(const CpuRider& self);
// The most speed so that that player can catch up, and so that they stay in their place in the pack.
float RR_cpuAheadSpeed(const CpuRider& self);
float RR_cpuPackSpeed(const CpuRider& self);
