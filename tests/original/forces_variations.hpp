// Changes to a bike before its forces are compared: other speeds, loads, surfaces and states than those that
// come up in a race.
#pragma once

#include "calls.hpp"

constexpr int BIKE_STATES = 14;

inline bool oneIn(Random& random, int number) { return RR_randI(random, number) == 0; }
inline float between(Random& random, float low, float high) { return low + RR_randF(random, high - low); }

inline void changeWheel(Random& random, BikeWheel& wheel) {
    vary(random, wheel.vel_next, 4);
    vary(random, wheel.omega, 30);
    wheel.speed_next = RR_vec3Length(wheel.vel_next);
    if (oneIn(random, 3)) {
        wheel.state = static_cast<WheelState>(RR_randI(random, 4));
    }
    wheel.new_state = wheel.state;
    if (oneIn(random, 4)) {
        vary(random, wheel.normal_axis, 0.3f);
    }
    wheel.sliding_fract = oneIn(random, 2) ? RR_rand01(random) : 0;
    wheel.slide_timer = oneIn(random, 2) ? RR_randF(random, 1.5f) : 0;
    wheel.jammed = oneIn(random, 10);
    wheel.jam_timer = RR_randF(random, 6);
}

inline void changeBike(Call& call, Bike& bike) {
    Random& random = call.world().random;
    Body& body = bike.body;
    // Large forces now and then, so that the tires don't hold them.
    const float most = oneIn(random, 4) ? 20000.0f : 1500.0f;
    vary(random, body.force, most);
    vary(random, body.torque, most);
    vary(random, body.vel_next, 5);
    vary(random, body.vel, 5);
    if (oneIn(random, 4)) {
        body.vel_next = RR_vec3Scale(body.vel_next, 0.02f);
        body.vel = RR_vec3Scale(body.vel, 0.02f);
    }
    body.speed = RR_vec3Length(body.vel);
    body.speed_next = RR_vec3Length(body.vel_next);
    vary(random, body.ang_vel, 1);
    vary(random, body.ang_vel_next, 1);
    vary(random, body.euler.x, 0.5f);
    vary(random, body.euler_next.y, 0.8f);
    if (oneIn(random, 3)) {
        vary(random, bike.normal_axis, 0.3f);
        vary(random, bike.level_side, 0.2f);
    }
    if (oneIn(random, 3)) {
        vary(random, bike.turn_angle, 0.4f);
    }
    for (int i = 0; i < static_cast<int>(BIKE_POINT_COUNT); i++) {
        bike.depth.values[i] = between(random, -0.5f, 0.3f);
        bike.obj.values[i].now.surface = static_cast<Surface>(RR_randI(random, SURFACE_COUNT));
        if (oneIn(random, 2)) {
            bike.prev_surface.values[i] = bike.obj.values[i].now.surface;
        }
    }
    bike.brake_timer = oneIn(random, 2) ? RR_randF(random, 1) : 0;
    bike.wheelie_timer = oneIn(random, 3) ? RR_randF(random, 2) : 0;
    bike.airborne_timer = RR_randF(random, 1.5f);
    bike.rpm = RR_randF(random, 14000);
    bike.desired_rpm = RR_randF(random, 14000);
    vary(random, bike.safe_center, 0.2f);
    if (oneIn(random, 50)) {
        // Then the equations have no answer.
        bike.wheel[WheelPlace::FRONT].arm_next = bike.wheel[WheelPlace::REAR].arm_next = {};
    }
    for (BikeWheel& wheel : bike.wheel) {
        changeWheel(random, wheel);
        if (oneIn(random, 4)) {
            wheel.slide_timer = bike.params.max_slide_time;
        }
    }
}

// The race's own random numbers change along with it, so that the same call goes on differently each time.
inline void inAnyState(Call& call, Random& random) {
    call.world().random.seed = random.seed;
    RR_randI(random, 2);
    changeBike(call, call.bike(0));
    call.bike(0).state = static_cast<BikeState>(RR_randI(call.world().random, BIKE_STATES));
    call.bike(0).new_state = call.bike(0).state;
}

inline void inThisState(Call& call, Random& random) {
    call.world().random.seed = random.seed;
    RR_randI(random, 2);
    changeBike(call, call.bike(0));
}

inline void anyWheelForce(Call& call, Random& random) {
    inAnyState(call, random);
    BikeWheel& wheel = call.wheel(1);
    vary(random, wheel.force, 3000);
    wheel.force.z = RR_randF(random, 5000) - 500;
    vary(random, wheel.torque, 500);
}
