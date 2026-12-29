// What scripts read and set of the motion of a rider, a person, a vehicle and an object: the same for all four, so the same functions
// here. See game/things/motion.hpp.
// Only for the .cpp files in this folder, as sol2 compiles slowly.
#pragma once

#include <cmath>

#include "game/core/angles.hpp"
#include "game/things/motion.hpp"
#include "mods/lua_api.hpp"

int giveVector(const Args& args, const Vec3f& vec);
// The three values x, y and z, each from -most to most, and for z -most_z to most_z.
Vec3f readVector(const Args& args, float most, float most_z);
// The only value, an angle in degrees, in radians.
float readHeading(const Args& args);

template <typename Thing>
int givePosition(const World&, const Thing& thing, const Args& args) {
    args.expectCount(0);
    return giveVector(args, positionOf(thing));
}
template <typename Thing>
int giveVelocity(const World&, const Thing& thing, const Args& args) {
    args.expectCount(0);
    return giveVector(args, velocityOf(thing));
}
// Degrees a second.
template <typename Thing>
int giveSpin(const World&, const Thing& thing, const Args& args) {
    args.expectCount(0);
    return giveVector(args, RR_vec3Scale(spinOf(thing), 180 / PI));
}
// Degrees from 0 to 360, as race.things gives them.
template <typename Thing>
int giveHeading(const World&, const Thing& thing, const Args& args) {
    args.expectCount(0);
    const float heading = headingOf(thing) * 180 / PI;
    return giveBack(args, heading < 0 ? heading + 360 : heading);
}

template <typename Thing>
int changePosition(World& world, Thing& thing, const Args& args) {
    setPosition(world, thing, readVector(args, FARTHEST_PLACE, HIGHEST_PLACE));
    return 0;
}
template <typename Thing>
int changeVelocity(World& world, Thing& thing, const Args& args) {
    setVelocity(world, thing, readVector(args, FASTEST_MOTION, FASTEST_MOTION));
    return 0;
}
template <typename Thing>
int changeSpin(World& world, Thing& thing, const Args& args) {
    setSpin(world, thing, RR_vec3Scale(readVector(args, FASTEST_SPIN_DEGREES, FASTEST_SPIN_DEGREES), PI / 180));
    return 0;
}
template <typename Thing>
int changeHeading(World& world, Thing& thing, const Args& args) {
    setHeading(world, thing, readHeading(args));
    return 0;
}

// Heading, pitch and roll in degrees.
template <typename Thing>
int giveRotation(const World&, const Thing& thing, const Args& args) {
    args.expectCount(0);
    const Rotation rotation = rotationOf(thing);
    const float heading = rotation.heading * 180 / PI;
    return giveVector(args, {heading < 0 ? heading + 360 : heading, rotation.pitch * 180 / PI, rotation.roll * 180 / PI});
}
template <typename Thing>
int changeRotation(World& world, Thing& thing, const Args& args) {
    constexpr float MOST_DEGREES = 3600;
    const Vec3f degrees = readVector(args, MOST_DEGREES, MOST_DEGREES);
    setRotation(world, thing, {RR_angleWrap(degrees.x * PI / 180), RR_angleWrap(degrees.y * PI / 180), RR_angleWrap(degrees.z * PI / 180)});
    return 0;
}

// Two that call the above for a thing with a table of its own. `find` gives it, or fails if it is gone.
template <auto find, auto read>
int readMotion(ScriptState& state, std::uint64_t key, const Args& args) {
    const auto& thing = find(state, key, args);
    return read(*state.world, thing, args);
}
template <auto find, auto change>
int changeMotion(ScriptState& state, std::uint64_t key, const Args& args) {
    auto& thing = find(state, key, args);
    return change(*state.changeable, thing, args);
}
