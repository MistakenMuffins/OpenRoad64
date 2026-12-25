// Rigid bodies: bikes, and riders who fell off. From the decomp's src/physics/body.c.
//
// Members that end in _next are where the body will be after this step if nothing gets in the way: the
// step works out its collisions and forces for that.
#pragma once

#include <array>

#include "game/core/quat.hpp"
#include "game/core/vec.hpp"
#include "game/physics/step_length.hpp"
#include "game/physics/tuning.hpp"

struct Body {
    BodyParams params;
    bool at_rest = false;  // so slow that it was stopped
    bool no_rest = false;  // must not be stopped: it is in the air

    Vec3f pos;
    Vec3f vel;
    float speed = 0;
    Vec3f accel;  // force / mass of the last step
    Vec3f euler;  // roll, pitch and heading, see RR_axesToEuler
    Axes axes;
    Quat quat;
    Vec3f ang_vel;  // radians a second, along the axis it turns about
    Vec3f ang_mom;

    Vec3f pos_next;
    Vec3f vel_next;
    float speed_next = 0;
    Vec3f ang_vel_next;
    Vec3f euler_next;
    Axes axes_next;
    Quat quat_next;

    // What pushes and turns it. Forces act for a whole step, impulses at once.
    Vec3f force;
    Vec3f torque;
    Vec3f impulse;
    Vec3f ang_impulse;

    Vec3f step;  // pos_next - pos
    // Where its spheres are in the world at pos and at pos_next; right only while spheres_ready is set.
    bool spheres_ready = false;
    std::array<Vec3f, BodyParams::MAX_SPHERES> spheres_now;
    std::array<Vec3f, BodyParams::MAX_SPHERES> spheres_next;
};

void RR_bodyClearForces(Body& body);
void RR_bodyClearImpulses(Body& body);
// The Predict functions work out the _next members, the Integrate functions really move the body.
// The Linear ones return false if speed or place had to be limited.
bool RR_bodyPredictLinear(Body& body, const StepLength& length);
void RR_bodyPredictAngular(Body& body, const StepLength& length);
bool RR_bodyIntegrateLinear(Body& body, const StepLength& length);
void RR_bodyIntegrateAngular(Body& body, const StepLength& length);
void RR_bodyStepDelta(Body& body);
// a + b, but only as long as the longer one: so several touches of the same thing in one step don't
// push several times as hard.
Vec3f RR_vec3AddMaxLength(const Vec3f& a, const Vec3f& b);

// Parts of the Angular ones, which a bike has several of its own.
// A vector in the world, as seen along the axes.
Vec3f alongAxes(const Vec3f& v, const Axes& axes);
// The spin that goes with an angular momentum, which is given along the body's axes.
Vec3f angularVelocity(const Body& body, const Vec3f& local_ang_mom);
// Turns the body by its spin for one step.
void turnBySpin(Body& body, const StepLength& length);
