#include "game/physics/wheel_forces.hpp"

#include <cmath>

#include "game/core/angles.hpp"
#include "game/core/numbers.hpp"
#include "game/physics/bike_parts.hpp"
#include "game/physics/bike_step.hpp"
#include "game/physics/ride.hpp"

namespace {

constexpr float JAMMED_BRAKE = 12;       // a jammed wheel is held so many times as hard as by the brake
constexpr float ENGINE_BRAKE = -0.28f;
constexpr float WHEELIE_POWER = 1.15f;

constexpr float JAM_SECONDS = 3;         // a jammed wheel that stands is free after this
// Over the limit by this part of it, a tire slides as much as it can while it still rolls.
constexpr float FULL_SLIDE_EXCESS = 0.55f;
constexpr float MAX_FRONT_SLIDING = 0.9f;
constexpr float MAX_REAR_SLIDING = 0.99f;

const SurfaceTuning& surfaceBelow(const Ride& ride, const Bike& bike, const BikeWheel& wheel) {
    return ride.ground.surfaces[bike.obj[wheel.is_front ? BikePoint::FRONT_WHEEL : BikePoint::REAR_WHEEL].now.surface];
}

// However little weight is on a wheel, its tire holds this much.
float gripLimit(const Body& body, float grip_friction, float load) {
    const float limit = grip_friction * load;
    return limit < body.params.mass ? body.params.mass : limit;
}

float forceAlongGround(const BikeWheel& wheel) {
    return std::sqrt(wheel.force.y * wheel.force.y + wheel.force.x * wheel.force.x);
}

void runSlideTimer(const Ride& ride, const Bike& bike, BikeWheel& wheel) {
    wheel.slide_timer += wheel.sliding_fract * ride.length.seconds;
    if (bike.params.max_slide_time < wheel.slide_timer) {
        wheel.slide_timer = bike.params.max_slide_time;
    }
}

void gripFully(const Ride& ride, BikeWheel& wheel) {
    wheel.slide_timer -= ride.length.seconds;
    if (wheel.slide_timer < 0) {
        wheel.slide_timer = 0;
    }
    wheel.sliding_fract = 0;
}

// So far over the limit that the tire should let go, once it has slid in part for long enough.
bool isOverloaded(const BikeWheel& wheel, float limit) {
    const float side_force = std::abs(wheel.force.y);
    const float forward_force = std::abs(wheel.force.x);
    const float slide_limit = limit * 1.55f;
    return slide_limit < side_force || slide_limit < forward_force || slide_limit * 1.5f - side_force < forward_force;
}

bool hasSlidLongEnough(const Ride& ride, const Bike& bike, const BikeWheel& wheel) {
    if (ride.has(OriginalBug::OVERLOADED_TIRES_HOLD)) {
        // ORIGINAL BUG, kept: never true, as slide_timer is limited to max_slide_time wherever it grows.
        return wheel.slide_timer > bike.params.max_slide_time;
    }
    return wheel.slide_timer >= bike.params.max_slide_time;
}

// Drag against sideways motion, and rolling resistance.
void addRollDrag(Bike& bike, BikeWheel& wheel, float roll_drag, float slide_friction) {
    Body& body = bike.body;
    const auto push_back = [&](float drag, const Vec3f& direction) {
        body.force.x -= drag * direction.x;
        body.force.y -= drag * direction.y;
        body.force.z -= drag * direction.z;
    };
    if (wheel.max_sin_slip_angle < std::abs(bike.sin_slip_angle)) {
        RR_bikeWheelStartSlide(wheel);
        push_back(wheel.slide_side_drag * bike.sin_slip_angle, bike.side_axis);
        return;
    }
    Vec3f direction = body.vel_next;
    RR_vec3Normalize(direction);
    if (0 < wheel.sliding_fract) {
        // Each part is multiplied in the original's order.
        body.force.x -= direction.x * 0.05f * wheel.sliding_fract * wheel.force.z * slide_friction;
        body.force.y -= direction.y * 0.05f * wheel.sliding_fract * wheel.force.z * slide_friction;
        body.force.z -= direction.z * 0.05f * wheel.sliding_fract * wheel.force.z * slide_friction;
    } else {
        push_back(wheel.grip_side_drag * bike.sin_slip_angle, bike.side_axis);
    }
    body.force.x -= roll_drag * direction.x * wheel.force.z;
    body.force.y -= roll_drag * direction.y * wheel.force.z;
    body.force.z -= roll_drag * direction.z * wheel.force.z;
}

// Cuts the force of an overloaded tire to what it still holds.
void cutForce(const Ride& ride, Bike& bike, BikeWheel& wheel, float force, float limit, float slide_friction) {
    float force_left = slide_friction * wheel.force.z;
    force_left += (1 - wheel.sliding_fract) * (limit - force_left);
    const float scale = force_left / force;
    const float grip_scale = limit / force;
    if (scale < grip_scale) {
        // How fast the bike turns comes from Bike::wheel_force, which should stay that of the full grip.
        float lost;
        if (ride.has(OriginalBug::SLIPPING_TIRES_TURN_LESS)) {
            // ORIGINAL BUG, kept: a difference of two ratios as a force, next to nothing.
            lost = static_cast<float>(RR_signI(wheel.force.y)) * (grip_scale - scale);
        } else {
            lost = wheel.force.y * (grip_scale - scale);
        }
        bike.wheel_force = RR_vec3Add(bike.wheel_force, RR_vec3Scale(bike.side_axis, lost));
    }
    wheel.force.y *= scale;
    wheel.force.x *= scale;
    if (ride.has(OriginalBug::SLIPPING_TIRES_CARRY_LESS)) {
        // ORIGINAL BUG, kept: only the two forces along the ground should get weaker.
        wheel.force.z *= scale;
    }
}

bool isLeanSafe(const Ride& ride, const Bike& bike, float lean) {
    if (ride.has(OriginalBug::SLIDE_END_ON_SLOPES)) {
        // ORIGINAL BUG, kept: the range lies around safe_center, but this compares the lean's size with its
        // upper end.
        return std::abs(lean) < bike.safe_center + bike.safe_angle;
    }
    return std::abs(lean - bike.safe_center) < bike.safe_angle;
}

}  // namespace

float RR_bikeBrakeTorque(Bike& bike) {
    const BikeParams& params = bike.params;
    if (0 < bike.brake_timer) {
        if (params.max_braking_time < bike.brake_timer) {
            bike.brake_timer = params.max_braking_time;
        }
        return params.max_braking_torque * bike.brake_timer / params.max_braking_time;
    }
    return bike.wheel[WheelPlace::FRONT].jammed ? params.max_braking_torque * JAMMED_BRAKE : 0;
}

// At full throttle: a line from idle_torque up to max_torque at peak_rpm, then one down to redline_torque at
// max_rpm.
float RR_bikeEngineTorque(const Bike& bike) {
    const BikeParams& params = bike.params;
    if (bike.engine_off) {
        return 0;
    }
    const float rpm = bike.rpm < IDLE_RPM ? IDLE_RPM : bike.rpm;
    float torque;
    if (rpm <= params.peak_rpm) {
        torque = params.idle_torque + (rpm - IDLE_RPM) * (params.max_torque - params.idle_torque) / (params.peak_rpm - IDLE_RPM);
    } else {
        torque = params.max_torque + (rpm - params.peak_rpm) * (params.redline_torque - params.max_torque) / (params.max_rpm - params.peak_rpm);
    }
    float part = 1;
    if (bike.rpm <= bike.desired_rpm) {
        if (!(params.max_rpm < bike.desired_rpm)) {
            part = bike.desired_rpm / params.max_rpm;
        }
        part *= bike.values.power;
    } else if (bike.desired_rpm < bike.rpm) {
        part = bike.rpm * ENGINE_BRAKE / params.max_rpm;
    }
    if (0 < bike.wheelie_timer) {
        part *= WHEELIE_POWER;
    }
    part *= bike.gravity_scale;
    return torque * part;
}

float RR_bikeDriveForce(const Bike& bike) {
    return bike.params.reduction * bike.params.gear_ratio[bike.gear] * RR_bikeEngineTorque(bike) / bike.wheel[WheelPlace::REAR].radius;
}

void RR_bikeClearForces(Bike& bike) {
    RR_bodyClearForces(bike.body);
    for (BikeWheel& wheel : bike.wheel) {
        wheel.force = {};
    }
}

void RR_bikeWheelAddForce(Bike& bike, const BikeWheel& wheel) {
    const Vec3f force = RR_vec3Transform(wheel.force, bike.forward_axis, wheel.side_axis, wheel.normal_axis);
    bike.wheel_force = RR_vec3Add(bike.wheel_force, force);
    bike.body.force = RR_vec3Add(bike.body.force, force);
}

void RR_bikeWheelAddTorque(Bike& bike, const BikeWheel& wheel) {
    const auto add = [&](float force, const Vec3f& axis) {
        bike.body.torque = RR_vec3Add(bike.body.torque, RR_vec3Scale(RR_vec3Cross(wheel.arm_next, axis), force));
    };
    add(wheel.force.z, wheel.normal_axis);
    add(wheel.force.y, wheel.side_axis);
    add(wheel.force.x, bike.forward_axis);
}

TireGrip RR_bikeWheelGrip(const Ride& ride, const Bike& bike, BikeWheel& wheel) {
    const Friction& surface = surfaceBelow(ride, bike, wheel).friction;
    const float slide_friction = wheel.slide_friction * surface.slide;
    const float grip_friction = wheel.grip_friction * surface.grip;
    const float limit = gripLimit(bike.body, grip_friction, wheel.force.z);
    const float force = forceAlongGround(wheel);
    if (!(limit < force)) {
        gripFully(ride, wheel);
        return {grip_friction, force, limit};
    }
    // The original also looks here whether the tire lets go, but does nothing with the answer.
    const float excess = (force - limit) / (limit * FULL_SLIDE_EXCESS);
    if (wheel.is_front) {
        wheel.sliding_fract = MAX_FRONT_SLIDING < excess ? MAX_FRONT_SLIDING : excess;
    } else {
        wheel.sliding_fract = excess + 0.01f;
        if (MAX_REAR_SLIDING < wheel.sliding_fract) {
            wheel.sliding_fract = MAX_REAR_SLIDING;
        }
    }
    runSlideTimer(ride, bike, wheel);
    return {wheel.sliding_fract * slide_friction + (1 - wheel.sliding_fract) * grip_friction, force, limit};
}

void RR_bikeWheelRollForces(const Ride& ride, Bike& bike, BikeWheel& wheel) {
    const SurfaceTuning& surface = surfaceBelow(ride, bike, wheel);
    const float slide_friction = wheel.slide_friction * surface.friction.slide;
    if (1 < bike.body.speed && std::abs(bike.turn_angle) < DEGREES_TO_RADIANS) {
        addRollDrag(bike, wheel, surface.roll_drag, slide_friction);
    }
    if (bike.state == BikeState::RIDING || bike.state == BikeState::WHEELIE) {
        return;  // RR_bikeWheelGrip has checked it
    }
    const float limit = gripLimit(bike.body, wheel.grip_friction * surface.friction.grip, wheel.force.z);
    const float force = forceAlongGround(wheel);
    if (!(limit < force)) {
        gripFully(ride, wheel);
        return;
    }
    if (hasSlidLongEnough(ride, bike, wheel) && isOverloaded(wheel, limit)) {
        RR_bikeWheelStartSlide(wheel);
    } else if (0 < limit) {
        const float excess = (force - limit) / (limit * FULL_SLIDE_EXCESS);
        const float most = wheel.is_front ? MAX_FRONT_SLIDING : MAX_REAR_SLIDING;
        wheel.sliding_fract = most < excess ? most : excess;
        runSlideTimer(ride, bike, wheel);
    }
    cutForce(ride, bike, wheel, force, limit, slide_friction);
}

// It grips once it turns about as fast as the ground passes by, the bike doesn't lean too far, and it turns
// about as fast as the lean asks for. Slower than 1 it stops instead, with the brake on.
void RR_bikeWheelSlideEnd(const Ride& ride, const Bike& bike, BikeWheel& wheel) {
    const Body& body = bike.body;
    const float forward_vel = RR_vec3Dot(body.vel, bike.forward_axis);
    const float speed_per_omega = wheel.radius * bike.speed_scale;
    const float ground_omega = forward_vel / speed_per_omega;
    if (forward_vel <= -BIKE_REST_SPEED) {
        return;
    }
    const float lean = body.euler.x;
    if (std::abs(wheel.omega - ground_omega) * speed_per_omega < 1 && isLeanSafe(ride, bike, lean)) {
        if (1 < std::abs(ground_omega) * speed_per_omega) {
            const float turn_rate = -consoleTan(lean) * ride.tuning().gravity * bike.gravity_scale / forward_vel;
            if (std::abs(bike.sin_slip_angle) < wheel.max_sin_slip_angle &&
                std::abs(body.ang_vel.z - turn_rate) < bike.params.wheelbase * 0.7f && !wheel.jammed) {
                wheel.new_state = WheelState::ROLLING;
                wheel.omega = ground_omega;
                wheel.sliding_fract = 0;
                return;
            }
        } else if (wheel.speed_next < 2 && body.speed_next < 1) {
            if (wheel.jammed && JAM_SECONDS < wheel.jam_timer) {
                wheel.jammed = false;
                wheel.jam_timer = 0;
            }
            if (0 < bike.brake_timer) {
                wheel.new_state = WheelState::STOPPED;
                wheel.omega = 0;
                wheel.sliding_fract = 0;
            }
            return;
        }
    }
    wheel.sliding_fract = 1;
}

float RR_bodyInertiaAbout(const Body& body, const Vec3f& axis, bool use_next) {
    constexpr float NO_AXIS = 0.0001f;
    const Vec3f& inertia = body.params.inertia;
    const Axes& axes = use_next ? body.axes_next : body.axes;
    Vec3f direction = axis;
    if (RR_vec3Normalize(direction) < NO_AXIS) {
        return inertia.z;
    }
    return inertia.x * std::abs(RR_vec3Dot(axes.x, direction)) + inertia.y * std::abs(RR_vec3Dot(axes.y, direction)) +
           inertia.z * std::abs(RR_vec3Dot(axes.z, direction));
}
