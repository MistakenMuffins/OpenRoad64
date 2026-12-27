// What lies on the ground on its feet and its head: riders who fell off, and people who were knocked over. Both ends are
// looked at 0.6 metres from the middle.
#pragma once

#include "game/physics/body_end.hpp"
#include "game/physics/ride.hpp"

// Where the end is, for a body with its middle at `pos`.
Vec3f endPlace(const Vec3f& pos, const Axes& axes, BodyEnd end);
// Looks for the ground there. False if there is none.
bool findGroundBelow(const Ride& ride, const Body& body, GroundPoint& obj, const Vec3f& place);
// How deep the end is in the ground; below 0: above it. Without ground, height 0 counts as the ground.
float endDepth(const GroundPoint& obj, bool is_found, const Vec3f& place);

// Which forces the ground has on it.
struct LyingBody {
    const Ride& ride;
    Body& body;
    const BodyEnds<float>& depth;
    const BodyEnds<GroundPoint>& obj;

    Vec3f groundArm(BodyEnd end) const;  // from the middle to the ground below
    float bodyFriction() const;
    float frictionAt(BodyEnd end) const;  // with that of the ground's surface
    BodyEnd deeperEnd() const { return depth[BodyEnd::FEET] > depth[BodyEnd::HEAD] ? BodyEnd::FEET : BodyEnd::HEAD; }

    // The spring that brings an end to the ground's height, with its friction.
    void addEndSpring(BodyEnd end);
    // At the deeper end comes the force that, with its friction and the turning it causes, just cancels what pushes that end
    // down; it never pulls. `load_friction` is for that. Then both springs.
    void addForcesOfOneEnd(float load_friction);
};
