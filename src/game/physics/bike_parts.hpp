// Small things that the files about the bike share: where its parts are, and how deep in the ground.
#pragma once

#include "game/core/numbers.hpp"
#include "game/physics/bike.hpp"

constexpr float DEGREES_TO_RADIANS = 0.017453292f;
constexpr float METRES_TO_GROUND = 4;  // a GroundPoint counts in ground units
constexpr float GROUND_TO_METRES = 0.25f;
constexpr Vec3f STRAIGHT_UP = {0, 0, 1};

constexpr float IDLE_RPM = 1000;
constexpr float BIKE_MAX_ROLL = 1.4660766f;  // 84 degrees
constexpr float BIKE_REST_SPEED = 0.375f;    // slower than both, it is stopped dead
constexpr float BIKE_REST_SPIN = 0.75f;

// A place `along` the body's x axis and `up` its z axis.
inline Vec3f partArm(const Axes& axes, float along, float up) {
    return {along * axes.x.x + up * axes.z.x, along * axes.x.y + up * axes.z.y, along * axes.x.z + up * axes.z.z};
}

inline float waterSink(const Bike& bike) { return RR_clampF(bike.water_depth, 0, MAX_WATER_DEPTH); }

inline float depthBelow(float ground_z, const Vec3f& middle, float radius) { return ground_z - (middle.z - radius); }

// An end that points up isn't looked for.
inline bool pointsDown(const Vec3f& normal, const Vec3f& arm, float reach) { return RR_vec3Dot(normal, arm) < reach * 0.25f; }
