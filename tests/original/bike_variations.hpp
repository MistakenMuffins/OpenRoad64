// Changes a bike before a call is tried again, so that it gets into what hardly ever happens in a race.
#pragma once

#include <initializer_list>

#include "calls.hpp"
#include "game/core/angles.hpp"

template <typename T>
T pick(Random& random, std::initializer_list<T> list) {
    return list.begin()[RR_randI(random, static_cast<int>(list.size()))];
}
inline bool chance(Random& random, int percent) { return RR_randI(random, 100) < percent; }
inline float between(Random& random, float low, float high) { return low + RR_randF(random, high - low); }

// Vehicles come later, with the traffic.
inline void skipOnVehicle(Call& call) {
    for (u32 i = 0; i < BIKE_POINT_COUNT; i++) {
        if (call.memory().console().cpu.read32(call.raw(0) + at::Bike::vehicle_under.offset + 4 * i) != 0) {
            call.skip("on a vehicle");
        }
    }
}

// Its states, timers and speeds, in any combination.
inline void varyRiding(Random& random, Bike& bike) {
    Body& body = bike.body;
    vary(random, body.vel, 6);
    vary(random, body.vel_next, 6);
    vary(random, body.ang_vel, 2);
    vary(random, body.ang_mom, 60);
    vary(random, body.torque, 800);
    vary(random, body.force, 2000);
    vary(random, body.impulse, 300);
    vary(random, body.ang_impulse, 150);
    if (chance(random, 20)) {
        const float slower = pick(random, {0.1f, 0.01f, 0.001f});
        body.vel = RR_vec3Scale(body.vel, slower);
        body.ang_vel = RR_vec3Scale(body.ang_vel, slower);
        body.ang_mom = RR_vec3Scale(body.ang_mom, slower);
    }
    if (chance(random, 40)) {
        body.impulse = {};
        body.ang_impulse = {};
        body.torque = {};
    }
    if (chance(random, 80)) {
        body.speed = RR_vec3Length(body.vel);
    }
    body.at_rest = chance(random, 20);
    body.no_rest = chance(random, 20);
    vary(random, bike.wheel_force, 1500);
    if (chance(random, 70)) {
        bike.state = static_cast<BikeState>(RR_randI(random, 14));
        bike.new_state = static_cast<BikeState>(RR_randI(random, 14));
    }
    for (BikeWheel& wheel : bike.wheel) {
        if (chance(random, 60)) {
            wheel.state = static_cast<WheelState>(RR_randI(random, 4));
            wheel.new_state = static_cast<WheelState>(RR_randI(random, 4));
        }
        wheel.omega = chance(random, 30) ? between(random, 0, 12) : wheel.omega + between(random, -20, 20);
        wheel.sliding_fract = pick(random, {0.0f, 0.0f, 0.3f, 1.0f});
        wheel.slide_timer = pick(random, {0.0f, 0.0f, 0.2f, 5.0f});
        wheel.speed_next = chance(random, 30) ? between(random, 0, 5) : wheel.speed_next;
        wheel.jammed = chance(random, 20);
        wheel.jam_timer = between(random, 0, 8);
        vary(random, wheel.force, 1000);
    }
    vary(random, bike.sin_slip_angle, 0.8f);
    vary(random, bike.cos_slip_angle, 0.5f);
    bike.tumbling = chance(random, 30);
    bike.rider_on = chance(random, 60);
    bike.on_side = chance(random, 30);
    bike.hit_hard = chance(random, 20);
    bike.brake_timer = pick(random, {0.0f, 0.0f, 0.1f, 2.0f});
    bike.wheelie_timer = pick(random, {0.0f, 0.0f, 0.1f, 0.5f, 1.8f, 3.0f});
    bike.airborne_timer = pick(random, {0.0f, 0.1f, 2.0f});
    bike.ground_timer = pick(random, {0.0f, 1.0f});
    bike.slide_timer = pick(random, {0.0f, 0.0f, 0.5f});
    bike.lean_spring_fract = between(random, 0, 1);
    vary(random, bike.spin_angles, 5);
    bike.engine_off = chance(random, 30);
    bike.start_timer = pick(random, {0.0f, 0.0f, 0.5f, 0.99f});
    bike.rpm = pick(random, {0.0f, 0.0f, 900.0f, bike.rpm, bike.params.max_rpm * 1.1f, bike.params.max_rpm * 1.5f});
    bike.desired_rpm = between(random, 0, bike.params.max_rpm * 1.5f);
    bike.auto_shift = chance(random, 90);
    bike.gear = bike.params.min_gear + RR_randI(random, bike.params.max_gear - bike.params.min_gear + 1);
}

// Somewhere near, at any angle, partly in the ground or above it.
inline void varyPlace(Random& random, Bike& bike) {
    Body& body = bike.body;
    const float distance = chance(random, 10) ? 300.0f : 3.0f;
    body.pos.x += between(random, -distance, distance);
    body.pos.y += between(random, -distance, distance);
    body.pos.z += pick(random, {0.0f, 0.0f, -0.1f, -0.3f, 0.2f, 1.0f}) + between(random, -0.15f, 0.15f);
    if (chance(random, 40)) {
        vary(random, body.euler, 0.6f);
    } else if (chance(random, 50)) {
        body.euler = {between(random, -PI, PI), between(random, -1.5f, 1.5f), between(random, -PI, PI)};
    }
    body.quat = RR_eulerToQuat(body.euler);
    body.axes = RR_quatToAxes(body.quat);
    vary(random, bike.terrain_pitch, 0.4f);
    vary(random, bike.rear_dx, 0.1f);
    for (BikeWheel& wheel : bike.wheel) {
        vary(random, wheel.arm, 0.2f);
    }
    if (chance(random, 15)) {
        body.vel.z = between(random, -40, -5);  // a hard landing, some of them in water
    }
    bike.off_world = chance(random, 10);
    bike.hop_step = chance(random, 15) ? RR_randI(random, 4) : 0;
    bike.water_depth = chance(random, 25) ? between(random, 0, 1.6f) : 0;
    for (std::size_t i = 0; i < BIKE_POINT_COUNT; i++) {
        bike.on_top.values[i] = chance(random, 10);
        bike.top.values[i] = body.pos.z + between(random, -1.5f, 0.5f);
        if (chance(random, 50)) {
            bike.obj.values[i].now.surface = static_cast<Surface>(RR_randI(random, 8));
        }
    }
}
