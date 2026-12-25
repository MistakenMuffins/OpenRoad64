#include "game/physics/body.hpp"

namespace {

constexpr float BODY_MAX_SPEED = 350;
constexpr float BODY_MAX_XY = 8700;
constexpr float BODY_MAX_Z = 4350;
constexpr float BODY_MAX_SPIN = 12;       // faster than this it is slowed down
constexpr float BODY_REST_SPEED = 0.375f;  // slower than both, it is stopped
constexpr float BODY_REST_SPIN = 0.75f;

// Keeps a coordinate from -limit to limit. False if it was outside.
bool keepInside(float& place, float limit) {
    bool is_inside = true;
    if (place > limit) {
        place = limit;
        is_inside = false;
    }
    if (place < -limit) {
        place = -limit;
        is_inside = false;
    }
    return is_inside;
}

bool limitSpeed(Vec3f& vel, float& speed) {
    if (speed > BODY_MAX_SPEED) {
        vel = RR_vec3Scale(vel, BODY_MAX_SPEED / speed);
        speed = BODY_MAX_SPEED;
        return false;
    }
    return true;
}

bool limitPlace(Vec3f& pos) {
    const bool is_x_inside = keepInside(pos.x, BODY_MAX_XY);
    const bool is_y_inside = keepInside(pos.y, BODY_MAX_XY);
    const bool is_z_inside = keepInside(pos.z, BODY_MAX_Z);
    return is_x_inside && is_y_inside && is_z_inside;
}

// `half_turn` is half the angle to turn by, along the axis.
Quat turned(const Quat& quat, const Vec3f& half_turn) {
    const Quat change = RR_quatMul({half_turn.x, half_turn.y, half_turn.z, 0}, quat);
    return RR_quatNormalize(RR_quatAdd(change, quat));
}

}  // namespace

Vec3f alongAxes(const Vec3f& v, const Axes& axes) {
    return {RR_vec3Dot(v, axes.x), RR_vec3Dot(v, axes.y), RR_vec3Dot(v, axes.z)};
}

Vec3f angularVelocity(const Body& body, const Vec3f& local_ang_mom) {
    const Vec3f& inv_inertia = body.params.inv_inertia;
    const Vec3f local = {local_ang_mom.x * inv_inertia.x, local_ang_mom.y * inv_inertia.y, local_ang_mom.z * inv_inertia.z};
    return RR_vec3Transform(local, body.axes.x, body.axes.y, body.axes.z);
}

void turnBySpin(Body& body, const StepLength& length) {
    body.quat = turned(body.quat, RR_vec3Scale(body.ang_vel, length.seconds * 0.5f));
    body.axes = RR_quatToAxes(body.quat);
    body.euler = RR_axesToEuler(body.axes);
}

void RR_bodyClearForces(Body& body) {
    body.force = {};
    body.torque = {};
}

void RR_bodyClearImpulses(Body& body) {
    body.impulse = {};
    body.ang_impulse = {};
}

// With the acceleration of the last step, without the forces and impulses of this one.
bool RR_bodyPredictLinear(Body& body, const StepLength& length) {
    const float dt = length.seconds;
    const float dt_sq = length.seconds_sq;
    body.pos_next.x = body.pos.x + body.vel.x * dt + body.accel.x * 0.5f * dt_sq;
    body.pos_next.y = body.pos.y + body.vel.y * dt + body.accel.y * 0.5f * dt_sq;
    body.pos_next.z = body.pos.z + body.vel.z * dt + body.accel.z * 0.5f * dt_sq;
    body.vel_next.x = body.vel.x + body.accel.x * dt;
    body.vel_next.y = body.vel.y + body.accel.y * dt;
    body.vel_next.z = body.vel.z + body.accel.z * dt;
    body.speed_next = RR_vec3Length(body.vel_next);
    const bool is_speed_right = limitSpeed(body.vel_next, body.speed_next);
    const bool is_place_right = limitPlace(body.pos_next);
    return is_speed_right && is_place_right;
}

// The force divided by the mass is an acceleration for the whole step. The impulse changes the speed at
// once; it is overwritten with the acceleration that would do that in one step. A body at rest feels only
// the impulse, and wakes up if that is enough. The caller clears force and impulse.
bool RR_bodyIntegrateLinear(Body& body, const StepLength& length) {
    const float dt = length.seconds;
    const float dt_sq = length.seconds_sq;
    const float inv_mass = 1 / body.params.mass;
    body.impulse = RR_vec3Scale(body.impulse, inv_mass * length.rate);
    const Vec3f accel = RR_vec3Scale(body.force, inv_mass);
    if (body.at_rest) {
        body.pos.x += body.impulse.x * 0.5f * dt_sq;
        body.pos.y += body.impulse.y * 0.5f * dt_sq;
        body.pos.z += body.impulse.z * 0.5f * dt_sq;
        body.vel = RR_vec3Scale(body.impulse, dt);
    } else {
        body.pos.x = body.pos.x + body.vel.x * dt + (accel.x * 0.5f + body.impulse.x) * dt_sq;
        body.pos.y = body.pos.y + body.vel.y * dt + (accel.y * 0.5f + body.impulse.y) * dt_sq;
        body.pos.z = body.pos.z + body.vel.z * dt + (accel.z * 0.5f + body.impulse.z) * dt_sq;
        body.vel.x += (accel.x + body.impulse.x) * dt;
        body.vel.y += (accel.y + body.impulse.y) * dt;
        body.vel.z += (accel.z + body.impulse.z) * dt;
    }
    body.speed = RR_vec3Length(body.vel);
    if (body.speed > BODY_REST_SPEED) {
        body.at_rest = false;
    }
    const bool is_speed_right = limitSpeed(body.vel, body.speed);
    const bool is_place_right = limitPlace(body.pos);
    body.accel = accel;
    return is_speed_right && is_place_right;
}

// Torque and angular impulse are added to the angular momentum, which gives the spin. A body that is
// almost still is put to rest, unless it is in the air.
void RR_bodyIntegrateAngular(Body& body, const StepLength& length) {
    const float dt = length.seconds;
    Vec3f ang_mom_step = body.ang_impulse;
    if (!body.at_rest) {
        ang_mom_step.x = dt * (body.torque.x + body.ang_impulse.x * length.rate);
        ang_mom_step.y = dt * (body.torque.y + body.ang_impulse.y * length.rate);
        ang_mom_step.z = dt * (body.torque.z + body.ang_impulse.z * length.rate);
    }
    body.ang_mom = RR_vec3Add(body.ang_mom, ang_mom_step);
    body.ang_vel = angularVelocity(body, alongAxes(body.ang_mom, body.axes));
    const float spin = RR_vec3Length(body.ang_vel);
    if (spin > BODY_MAX_SPIN) {
        body.ang_vel = RR_vec3Scale(body.ang_vel, 0.9f);
        body.ang_mom = RR_vec3Scale(body.ang_mom, 0.9f);
    }
    if (body.speed < BODY_REST_SPEED && spin < BODY_REST_SPIN && !body.no_rest) {
        body.vel = {};
        body.speed = 0;
        body.ang_vel = {};
        body.ang_mom = {};
        body.at_rest = true;
    } else if (spin > BODY_REST_SPIN) {
        body.at_rest = false;
    }
    turnBySpin(body, length);
}

// As above, but with the torque only, without any limit or rest, and turning by the mean of the old and
// the new spin.
void RR_bodyPredictAngular(Body& body, const StepLength& length) {
    const Vec3f ang_mom_step = RR_vec3Scale(body.torque, length.seconds);
    const Vec3f local_ang_mom = RR_vec3Add(alongAxes(body.ang_mom, body.axes), alongAxes(ang_mom_step, body.axes));
    body.ang_vel_next = angularVelocity(body, local_ang_mom);
    const float quarter_dt = length.seconds * 0.5f * 0.5f;
    body.quat_next = turned(body.quat, RR_vec3Scale(RR_vec3Add(body.ang_vel, body.ang_vel_next), quarter_dt));
    body.axes_next = RR_quatToAxes(body.quat_next);
    body.euler_next = RR_axesToEuler(body.axes_next);
}

void RR_bodyStepDelta(Body& body) {
    body.step = RR_vec3Sub(body.pos_next, body.pos);
    body.spheres_ready = false;
}

Vec3f RR_vec3AddMaxLength(const Vec3f& a, const Vec3f& b) {
    const float a_length = RR_vec3Length(a);
    const float b_length = RR_vec3Length(b);
    Vec3f sum = RR_vec3Add(a, b);
    RR_vec3Normalize(sum);
    return RR_vec3Scale(sum, b_length < a_length ? a_length : b_length);
}
