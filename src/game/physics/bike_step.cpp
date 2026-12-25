#include "game/physics/bike_step.hpp"

#include <cmath>
#include <utility>

#include "game/core/angles.hpp"
#include "game/core/numbers.hpp"
#include "game/physics/bike_contacts.hpp"
#include "game/physics/bike_parts.hpp"
#include "game/physics/wheel_forces.hpp"

namespace {

constexpr float WHEELIE_SAFE_SECONDS = 1.25f;  // held longer, it tips over

// --- Turning ---

bool isAlmostStill(const Body& body, float spin) { return body.speed < BIKE_REST_SPEED && spin < BIKE_REST_SPIN && !body.no_rest; }

void stopDead(Body& body) {
    body.vel = {};
    body.speed = 0;
    body.ang_vel = {};
    body.ang_mom = {};
    body.at_rest = true;
}

void addTorque(Body& body, const StepLength& length) {
    const float dt = length.seconds;
    body.ang_mom.x += dt * body.torque.x + body.ang_impulse.x;
    body.ang_mom.y += dt * body.torque.y + body.ang_impulse.y;
    body.ang_mom.z += dt * body.torque.z + body.ang_impulse.z;
}

void spinFromMomentum(Body& body) { body.ang_vel = angularVelocity(body, alongAxes(body.ang_mom, body.axes)); }

void momentumFromSpin(Body& body) {
    const Vec3f& inertia = body.params.inertia;
    const Vec3f spin = alongAxes(body.ang_vel, body.axes);
    body.ang_mom = RR_vec3Transform({spin.x * inertia.x, spin.y * inertia.y, spin.z * inertia.z}, body.axes.x, body.axes.y, body.axes.z);
}

// How fast the bike turns to the side doesn't come from its torque but from the curve that the wheels' sideways
// force makes it ride, and that is never tighter than a radius of 8 metres.
void turnWithCurve(Bike& bike) {
    constexpr float ONE_OVER_RADIUS = 0.125f;
    Body& body = bike.body;
    const Vec3f up = RR_vec3Cross(bike.forward_axis, bike.level_side);
    float yaw_rate = RR_vec3Dot(body.ang_vel, up);
    body.ang_vel = RR_vec3Sub(body.ang_vel, RR_vec3Scale(up, yaw_rate));
    float side_accel = RR_vec3Dot(bike.wheel_force, bike.level_side) / body.params.mass;
    const float forward_speed = RR_vec3Dot(body.vel, bike.forward_axis);
    const float most = forward_speed * forward_speed * ONE_OVER_RADIUS;
    if (0 < side_accel) {
        side_accel = most < side_accel ? most : side_accel;
    } else {
        side_accel = side_accel < -most ? -most : side_accel;
    }
    if (1 < forward_speed) {
        yaw_rate = side_accel / forward_speed;
    } else {
        yaw_rate = 0;
        if (forward_speed < -BIKE_REST_SPEED) {
            bike.wheel[WheelPlace::REAR].new_state = WheelState::SLIDING;  // it rolls backwards
        }
    }
    body.ang_vel = RR_vec3Add(body.ang_vel, RR_vec3Scale(up, yaw_rate));
    momentumFromSpin(body);
}

// --- How fast the wheels turn ---

// The speed that a wheel has when it rolls.
float rollingOmega(const Bike& bike, const BikeWheel& wheel) {
    return RR_vec3Dot(bike.body.vel_next, bike.forward_axis) / (wheel.radius * bike.speed_scale);
}

// What the engine or the brake wants, and how hard it pulls there.
struct WheelDrive {
    float omega = 0;
    float torque = 0;
};

// The brake holds the front wheel, the engine turns the rear one.
WheelDrive wheelDrive(Bike& bike, const BikeWheel& wheel) {
    if (wheel.is_front) {
        return {0, RR_bikeBrakeTorque(bike)};
    }
    const float engine_torque = RR_bikeEngineTorque(bike);
    if (bike.tumbling) {
        return {};
    }
    const float ratio = bike.params.reduction * bike.params.gear_ratio[bike.gear];
    return {bike.desired_rpm * RPM_TO_RADIANS / ratio, ratio * std::abs(engine_torque)};
}

void RR_bikeWheelSpinAir(Bike& bike, BikeWheel& wheel, const StepLength& length) {
    const WheelDrive drive = wheelDrive(bike, wheel);
    wheel.omega = RR_moveIntoRange(wheel.omega, drive.omega, drive.torque * length.seconds / wheel.moment, 0, 0);
    wheel.torque = 0;
}

void RR_bikeWheelSpinRolling(const Bike& bike, BikeWheel& wheel) {
    wheel.omega = rollingOmega(bike, wheel);
    wheel.torque = 0;
}

// The same, which gives 0 when the bike stands.
void RR_bikeWheelSpinStopped(const Bike& bike, BikeWheel& wheel) {
    wheel.omega = rollingOmega(bike, wheel);
    wheel.torque = 0;
}

// Engine or brake against the ground, which pulls the wheel to the speed of one that rolls.
void RR_bikeWheelSpinSliding(Bike& bike, BikeWheel& wheel, const StepLength& length) {
    constexpr float GROUND_PULL = 1.1f;
    const float ground_torque = -wheel.force.x * wheel.radius * GROUND_PULL;
    const float ground_omega = rollingOmega(bike, wheel);
    const WheelDrive drive = wheelDrive(bike, wheel);
    wheel.omega = RR_moveIntoRange(wheel.omega, drive.omega, drive.torque * length.seconds / wheel.moment, ground_omega,
                                   std::abs(ground_torque) * length.seconds / wheel.moment);
    wheel.torque = 0;
}

// --- States ---

// A wheel's new_state becomes its state, unless it has got too slow or too fast for it.
void RR_bikeWheelUpdateState(const Ride& ride, const Bike& bike, BikeWheel& wheel) {
    constexpr float SLOWEST_ROLL = 1;
    constexpr float SLIDE_END_SPEED = 3;       // slower than both, a wheel stops sliding
    constexpr float SLIDE_END_ROLL = 1.5f;
    constexpr float JAM_SECONDS_STOPPED = 3;
    if (wheel.jammed && ride.has(OriginalBug::JAMS_END_EARLY)) {
        // ORIGINAL BUG, kept: RR_bikeWheelUpdateGrip counts the same time, so a jam is over after half of it.
        wheel.jam_timer += ride.length.seconds;
    }
    const float roll_speed = wheel.omega * (wheel.radius * bike.speed_scale);
    const bool is_braking = 0 < bike.brake_timer;
    switch (wheel.new_state) {
        case WheelState::ROLLING:
            if (roll_speed < SLOWEST_ROLL && is_braking && RR_vec3Length(bike.body.impulse) == 0) {
                wheel.omega = 0;
                wheel.new_state = WheelState::STOPPED;
            }
            break;
        case WheelState::STOPPED:
            if (wheel.jammed && JAM_SECONDS_STOPPED < wheel.jam_timer) {
                wheel.jammed = false;
                wheel.jam_timer = 0;
            }
            if (BIKE_REST_SPEED < roll_speed) {
                wheel.new_state = WheelState::ROLLING;
            }
            break;
        case WheelState::SLIDING:
            if (wheel.speed_next < SLIDE_END_SPEED && roll_speed < SLIDE_END_ROLL) {
                if (is_braking) {
                    wheel.new_state = WheelState::STOPPED;
                    wheel.omega = 0;
                } else {
                    wheel.new_state = WheelState::ROLLING;
                }
            }
            break;
        case WheelState::AIR: break;
    }
    wheel.state = wheel.new_state;
    if (wheel.new_state == WheelState::SLIDING) {
        wheel.sliding_fract = 1;
    } else if (wheel.new_state != WheelState::ROLLING) {
        wheel.sliding_fract = 0;
    }
}

// One that is off takes a second to start. Computer riders wait a random time before, players until they use the
// throttle, or a second.
void startEngine(Ride& ride, Bike& bike) {
    constexpr float LONGEST_WAIT = 1;
    constexpr float START_SECONDS = 1;
    if (bike.start_timer != 0) {
        bike.start_timer += ride.length.seconds;
        if (START_SECONDS <= bike.start_timer) {
            bike.start_timer = 0;
            bike.rpm = IDLE_RPM;
        }
        return;
    }
    const Rider* const rider = ride.world.riders.find(bike.racer);
    const float seconds = ride.world.phase_seconds;
    bool is_starting;
    if (rider != nullptr && rider->control == RiderControl::COMPUTER) {
        // The original picks a new time in every step until it has gone by.
        const int number = static_cast<int>(bike.racer.index);
        is_starting = static_cast<float>(((number + 3) * 17 + RR_randI(ride.randomOf(bike.racer), 3)) % 20) * 0.05f < seconds;
    } else {
        is_starting = seconds >= LONGEST_WAIT || bike.desired_rpm > IDLE_RPM;
    }
    if (is_starting) {
        bike.start_timer = ride.length.seconds;
    }
}

void updateEngine(Ride& ride, Bike& bike) {
    constexpr float SMOOTHING = 0.35f;
    constexpr float MOST_CHANGE = 2000;
    const BikeWheel& rear = bike.wheel[WheelPlace::REAR];
    if (!(2 < rear.omega * rear.radius) && bike.engine_off) {
        bike.rpm = 0 < bike.rpm ? bike.rpm + (bike.desired_rpm - bike.rpm) * 0.1f : 0;
    } else {
        bike.rpm = bike.params.reduction * bike.params.gear_ratio[bike.gear] * rear.omega * RADIANS_TO_RPM;
    }
    if (bike.rpm < 0) {
        bike.rpm = 0;
    }
    if (bike.rpm == 0 && bike.engine_off) {
        startEngine(ride, bike);
    }
    if (bike.state == BikeState::AIRBORNE) {
        bike.speed_factor = 1;
    } else {
        bike.speed_factor = 1 - ride.tuning().surfaces[bike.obj[BikePoint::REAR_WHEEL].now.surface].roll_drag;
        bike.speed_factor *= consoleSin(bike.terrain_pitch) * 0.2f + 1;
    }
    bike.avg_rpm += SMOOTHING * RR_clampF(bike.speed_factor * bike.rpm - bike.avg_rpm, -MOST_CHANGE, MOST_CHANGE);
}

BikeState stateFromWheels(WheelState front, WheelState rear) {
    switch (front) {
        case WheelState::STOPPED:
            switch (rear) {
                case WheelState::STOPPED: return BikeState::STOPPED;
                case WheelState::ROLLING: return BikeState::RIDING;
                case WheelState::SLIDING: return BikeState::BURNOUT;
                case WheelState::AIR: return BikeState::STOPPIE;
            }
            break;
        case WheelState::ROLLING:
            switch (rear) {
                case WheelState::STOPPED:
                case WheelState::ROLLING: return BikeState::RIDING;
                case WheelState::SLIDING: return BikeState::REAR_SLIDE;
                case WheelState::AIR: return BikeState::STOPPIE;
            }
            break;
        case WheelState::SLIDING:
            switch (rear) {
                case WheelState::STOPPED:
                case WheelState::ROLLING: return BikeState::FRONT_SLIDE;
                case WheelState::SLIDING: return BikeState::SLIDING;
                case WheelState::AIR: return BikeState::STOPPIE_SLIDE;
            }
            break;
        case WheelState::AIR:
            switch (rear) {
                case WheelState::STOPPED:
                case WheelState::ROLLING: return BikeState::WHEELIE;
                case WheelState::SLIDING: return BikeState::WHEELIE_SLIDE;
                case WheelState::AIR: return BikeState::AIRBORNE;
            }
            break;
    }
    return BikeState::RIDING;
}

void standStill(Bike& bike) {
    bike.body.vel = {};
    bike.body.vel_next = {};
    bike.body.speed = 0;
    bike.body.speed_next = 0;
    for (BikeWheel& wheel : bike.wheel) {
        wheel.vel = {};
        wheel.vel_next = {};
        wheel.speed_next = 0;
    }
}

// --- RR_bikeUpdate ---

void crash(Ride& ride, Bike& bike) {
    RR_racerCrashCount(ride, bike);
    RR_bikeCrash(ride, bike);
}

// A bike that stands isn't moved by small pushes.
void holdStill(const Ride& ride, Bike& bike) {
    Body& body = bike.body;
    if (RR_vec3Length(body.impulse) < body.params.mass * 0.75f) {
        body.impulse = {};
    }
    float spin_push = RR_vec3Dot(bike.normal_axis, body.ang_impulse);
    if (!ride.has(OriginalBug::STANDING_SPIN_ONE_WAY)) {
        spin_push = std::abs(spin_push);
    }
    // Else ORIGINAL BUG, kept: pushes that would spin it to the right are below 0, so never strong enough.
    if (spin_push < body.params.inertia.z * 1.5f) {
        body.ang_impulse = RR_vec3Reject(body.ang_impulse, bike.normal_axis);
    }
}

void slowSpin(Body& body, float part) {
    body.ang_vel = RR_vec3Scale(body.ang_vel, part);
    body.ang_mom = RR_vec3Scale(body.ang_mom, part);
}

// A wheelie that was held too long, with the bike upright or already past it.
bool isTippingOver(const Bike& bike) {
    constexpr float NEARLY_UPRIGHT = 0.1f;  // how far its own up still points up
    return bike.wheelie_timer > WHEELIE_SAFE_SECONDS && bike.body.axes.z.z < NEARLY_UPRIGHT;
}

void turn(Bike& bike, const StepLength& length, const HandlingRates& handling) {
    Body& body = bike.body;
    switch (bike.state) {
        case BikeState::RIDING:
            if (bike.hit_hard) {
                RR_bikeIntegrateAngular(bike, length);
            } else if (bike.wheel[WheelPlace::FRONT].sliding_fract == 0 && bike.wheel[WheelPlace::REAR].sliding_fract == 0) {
                if (body.speed > 2) {
                    RR_bikeIntegrateAngularGrip(bike, length);
                } else {
                    RR_bikeIntegrateAngularSlow(bike, length);
                }
            } else {
                RR_bikeIntegrateAngularSkid(bike, length);
            }
            break;
        case BikeState::WHEELIE:
            if (isTippingOver(bike)) {
                body.torque = RR_vec3Scale(body.torque, handling.wheelie_kick);
            }
            RR_bikeIntegrateAngularGrip(bike, length);
            break;
        case BikeState::REAR_SLIDE:
        case BikeState::FRONT_SLIDE:
        case BikeState::SLIDING:
        case BikeState::BURNOUT:
            slowSpin(body, 0.98f);
            RR_bikeIntegrateAngular(bike, length);
            break;
        case BikeState::STOPPED:
            body.ang_mom = RR_vec3Reject(body.ang_mom, bike.normal_axis);
            body.ang_vel = RR_vec3Reject(body.ang_vel, bike.normal_axis);
            RR_bikeIntegrateAngular(bike, length);
            break;
        default: RR_bikeIntegrateAngular(bike, length); break;
    }
}

void damp(Bike& bike) {
    Body& body = bike.body;
    if (body.at_rest) {
        body.vel = RR_vec3Scale(body.vel, 0.98f);
        slowSpin(body, 0.98f);
    }
    if (bike.tumbling) {
        const float kept = bike.state != BikeState::AIRBORNE && body.speed < 2 ? 0.98f : 0.999f;
        if (bike.state != BikeState::AIRBORNE) {
            body.vel = RR_vec3Scale(body.vel, kept);
        }
        slowSpin(body, kept);
    } else if (bike.brake_timer > 0) {
        slowSpin(body, 0.98f);
    }
    if (bike.tumbling ? bike.state != BikeState::DOWN_BODY : bike.state != BikeState::STOPPED) {
        body.at_rest = false;
    }
}

RideEvent eventOf(const Bike& bike, RideEventKind kind, float strength = 0) {
    return {.kind = kind, .rider = bike.racer, .place = bike.body.pos, .velocity = bike.body.vel, .strength = strength};
}

void updateTimers(Ride& ride, Bike& bike) {
    const float dt = ride.length.seconds;
    if (bike.tumbling) {
        bike.crash_timer += dt;
        bike.crash_anim_timer += dt;
    }
    if (bike.state == BikeState::AIRBORNE) {
        if (bike.airborne_timer == 0) {
            ride.send(eventOf(bike, RideEventKind::TAKE_OFF));
        }
        bike.airborne_timer += dt;
        bike.ground_timer = 0;
        bike.lean_spring_fract -= dt * 1.25f;
        if (bike.lean_spring_fract < 0.1f) {
            bike.lean_spring_fract = 0.1f;
        }
    } else {
        if (bike.airborne_timer > 0) {
            ride.send(eventOf(bike, RideEventKind::LAND, bike.airborne_timer));
        }
        bike.ground_timer += dt;
        bike.airborne_timer = 0;
        bike.lean_spring_fract += dt * 1.5f;
        if (bike.lean_spring_fract > 1) {
            bike.lean_spring_fract = 1;
        }
    }
}

bool isOnGround(const BikeWheel& wheel) { return wheel.state == WheelState::ROLLING || wheel.state == WheelState::STOPPED; }

// What he has done in a slide or a jump that he comes out of upright.
void tellStunt(Ride& ride, const Bike& bike) {
    constexpr float RADIANS_TO_DEGREES = 57.29578f;
    constexpr float LEAST_TURN = 3.926991f;   // 225 degrees
    constexpr float LEAST_ROLL = 3.6128316f;  // 207 degrees
    const Vec3f turned = {std::abs(bike.spin_angles.x), std::abs(bike.spin_angles.y), std::abs(bike.spin_angles.z)};
    if (turned.z > LEAST_TURN) {
        ride.send(eventOf(bike, RideEventKind::ROTATION, turned.z * RADIANS_TO_DEGREES));
    } else if (turned.y > LEAST_TURN) {
        ride.send(eventOf(bike, RideEventKind::ENDO, turned.y * RADIANS_TO_DEGREES));
    } else if (turned.x > LEAST_ROLL) {
        ride.send(eventOf(bike, RideEventKind::BARREL_ROLL, turned.x * RADIANS_TO_DEGREES));
    } else {
        ride.send(eventOf(bike, RideEventKind::SLIDE_SAVED));
    }
}

// A slide or jump begins when the bike is across its way, and ends when a wheel grips or it crashes.
void updateSlide(Ride& ride, Bike& bike) {
    constexpr float ACROSS = 0.5566f;  // the cosine of 56 degrees
    if (bike.slide_timer > 0) {
        if (isOnGround(bike.wheel[WheelPlace::FRONT]) || isOnGround(bike.wheel[WheelPlace::REAR]) || bike.tumbling) {
            bike.slide_timer = 0;
            if (!bike.tumbling) {
                tellStunt(ride, bike);
            }
        } else {
            bike.slide_timer += ride.length.seconds;
        }
    } else if (!bike.tumbling && bike.cos_slip_angle <= ACROSS && bike.body.speed > 4) {
        bike.slide_timer = ride.length.seconds;
        bike.slide_anim = static_cast<int>(ride.world.phase_steps & 1);
        ride.send(eventOf(bike, RideEventKind::SLIDE_START));
    }
    if (bike.ground_timer > 0 && bike.slide_timer == 0) {
        bike.spin_angles = {};
    }
}

// The speed shown is that of a wheel that rolls, if there is one.
void updateSpeedometer(Bike& bike, const StepLength& length) {
    const BikeWheel& front = bike.wheel[WheelPlace::FRONT];
    const BikeWheel& rear = bike.wheel[WheelPlace::REAR];
    const BikeWheel& shown = !isOnGround(front) && isOnGround(rear) ? rear : front;
    bike.speedometer = shown.omega * shown.radius;
    bike.odometer += length.seconds * bike.speedometer * bike.speed_scale;
    bike.speedometer *= bike.speed_factor;
    if (bike.speedometer < 0) {
        bike.speedometer = 0;
    }
}

}  // namespace

// --- Turning ---

// As RR_bodyIntegrateAngular, but it never wakes up a bike at rest, and in some states it never puts it to rest.
void RR_bikeIntegrateAngular(Bike& bike, const StepLength& length) {
    constexpr float MOST_SPIN = 12;
    const float dt = length.seconds;
    Body& body = bike.body;
    Vec3f ang_mom_step = body.ang_impulse;
    if (!body.at_rest) {
        ang_mom_step.x = dt * (body.torque.x + body.ang_impulse.x * length.rate);
        ang_mom_step.y = dt * (body.torque.y + body.ang_impulse.y * length.rate);
        ang_mom_step.z = dt * (body.torque.z + body.ang_impulse.z * length.rate);
    }
    body.ang_mom = RR_vec3Add(body.ang_mom, ang_mom_step);
    spinFromMomentum(body);
    const float spin = RR_vec3Length(body.ang_vel);
    if (spin > MOST_SPIN) {
        slowSpin(body, 0.9f);
    }
    const bool can_rest = bike.state != BikeState::REAR_SLIDE && bike.state != BikeState::BURNOUT && bike.state != BikeState::STOPPIE &&
                          bike.state != BikeState::WHEELIE;
    if (can_rest && isAlmostStill(body, spin)) {
        stopDead(body);
    }
    turnBySpin(body, length);
}

void RR_bikeIntegrateAngularSlow(Bike& bike, const StepLength& length) {
    Body& body = bike.body;
    addTorque(body, length);
    spinFromMomentum(body);
    turnWithCurve(bike);
    if (isAlmostStill(body, RR_vec3Length(body.ang_vel))) {
        const float speed = body.speed;
        stopDead(body);
        body.speed = speed;  // the original leaves it, only here
    }
    turnBySpin(body, length);
}

// First the curve, then the torque: so that can turn the bike off its curve.
void RR_bikeIntegrateAngularSkid(Bike& bike, const StepLength& length) {
    Body& body = bike.body;
    turnWithCurve(bike);
    addTorque(body, length);
    spinFromMomentum(body);
    if (isAlmostStill(body, RR_vec3Length(body.ang_vel))) {
        stopDead(body);
    }
    turnBySpin(body, length);
}

// The original also limits how fast it turns here, from 0 to 10 turns a second, but throws the result away: else a
// bike could only turn one way.
void RR_bikeIntegrateAngularGrip(Bike& bike, const StepLength& length) {
    Body& body = bike.body;
    addTorque(body, length);
    spinFromMomentum(body);
    turnWithCurve(bike);
    if (isAlmostStill(body, RR_vec3Length(body.ang_vel))) {
        stopDead(body);
    }
    turnBySpin(body, length);
}

// --- The wheels ---

void RR_bikeWheelSpinUpdate(Bike& bike, BikeWheel& wheel, const StepLength& length) {
    switch (wheel.state) {
        case WheelState::STOPPED: RR_bikeWheelSpinStopped(bike, wheel); break;
        case WheelState::ROLLING: RR_bikeWheelSpinRolling(bike, wheel); break;
        case WheelState::AIR: RR_bikeWheelSpinAir(bike, wheel, length); break;
        case WheelState::SLIDING: RR_bikeWheelSpinSliding(bike, wheel, length); break;
    }
    if (wheel.omega < 0) {
        wheel.omega = 0;
    }
}

void RR_bikeWheelStartSlide(BikeWheel& wheel) {
    wheel.new_state = WheelState::SLIDING;
    wheel.sliding_fract = 1;
}

void RR_bikeWheelUpdateGrip(Ride& ride, Bike& bike, BikeWheel& wheel) {
    constexpr float JAM_SECONDS = 7;
    if (wheel.jammed) {
        wheel.jam_timer += ride.length.seconds;
        if (JAM_SECONDS < wheel.jam_timer) {
            wheel.jammed = false;
            wheel.jam_timer = 0;
        }
    }
    if (wheel.new_state != WheelState::AIR) {
        if (wheel.state == WheelState::SLIDING) {
            RR_bikeWheelSlideEnd(ride, bike, wheel);
        } else if (wheel.state == WheelState::STOPPED || wheel.state == WheelState::ROLLING) {
            RR_bikeWheelRollForces(ride, bike, wheel);
        }
    }
    if (wheel.state == WheelState::AIR) {
        wheel.slide_timer -= ride.length.seconds;
        if (wheel.slide_timer < 0) {
            wheel.slide_timer = 0;
        }
    }
}

// --- States ---

void RR_bikeUpdateState(Ride& ride, Bike& bike) {
    constexpr float SLOWEST_RIDE = 1;
    Body& body = bike.body;
    BikeWheel& front = bike.wheel[WheelPlace::FRONT];
    BikeWheel& rear = bike.wheel[WheelPlace::REAR];
    RR_bikeWheelUpdateState(ride, bike, front);
    RR_bikeWheelUpdateState(ride, bike, rear);
    updateEngine(ride, bike);
    if (bike.tumbling) {
        // Its wheels don't grip.
        for (BikeWheel& wheel : bike.wheel) {
            if (wheel.state != WheelState::AIR) {
                wheel.state = WheelState::SLIDING;
            }
        }
        if (bike.on_side) {
            bike.state = bike.new_state;  // from RR_bikeGroundContacts
            return;
        }
    }
    bike.new_state = stateFromWheels(front.state, rear.state);
    if (bike.new_state == BikeState::STOPPED) {
        standStill(bike);
    }
    bike.state = bike.new_state;
    body.no_rest = bike.state == BikeState::AIRBORNE;
    if (bike.state == BikeState::RIDING && RR_vec3Dot(bike.forward_axis, body.vel) < SLOWEST_RIDE) {
        body.vel = RR_vec3Add(body.vel, bike.forward_axis);
        body.vel_next = RR_vec3Add(body.vel_next, bike.forward_axis);
    }
}

// The friction and the ground's tilt give how far it can lean to either side; safe_center is the middle of that. No
// more than a curve of 8 metres needs at this speed, but always from 26 to 85.5 degrees. What is left of 30 degrees
// may be used to turn the front wheel.
void RR_bikeUpdateLeanLimits(const Ride& ride, Bike& bike) {
    constexpr float TAN_MAX_ROLL = 9.514364f;
    const Body& body = bike.body;
    const float sin_bank = bike.sin_bank_angle;
    const float cos_bank = bike.cos_bank_angle;
    if (body.speed < 1) {
        bike.safe_angle = 0;
        bike.safe_center = bike.bank_angle;
    } else {
        // Without a limit, on ground that tilts very much. ORIGINAL BUG, kept: it takes the angle for its tangent, so
        // the limit is 56 degrees and not 84.
        const float no_limit = static_cast<float>(RR_signI(sin_bank)) * (ride.has(OriginalBug::STEEP_GROUND_LEAN) ? BIKE_MAX_ROLL : TAN_MAX_ROLL);
        float highest = (bike.grip * cos_bank + sin_bank) / (cos_bank - bike.grip * sin_bank);
        if (cos_bank * highest - sin_bank < 0) {
            highest = no_limit;
        }
        float lowest = sin_bank - bike.grip * cos_bank;
        lowest /= cos_bank + bike.grip * sin_bank;
        if (cos_bank * lowest - sin_bank > 0) {
            lowest = no_limit;
        }
        if (highest < lowest) {
            std::swap(highest, lowest);
        }
        highest = RR_clampF(consoleAtan(highest), 0, BIKE_MAX_ROLL);
        lowest = RR_clampF(consoleAtan(lowest), -BIKE_MAX_ROLL, 0);
        bike.safe_center = RR_angleWrap(lowest + highest) * 0.5f;
        bike.safe_angle = RR_angleDiff(highest, lowest) * 0.5f;
    }
    const float turn_lean = RR_angleWrap(RR_atan2Fast(body.speed * body.speed * 0.125f, ride.tuning().gravity * bike.gravity_scale));
    bike.safe_angle = RR_minF(bike.safe_angle, turn_lean);
    bike.safe_angle += 0.034906585f;                        // 2 degrees
    bike.safe_angle = RR_maxF(bike.safe_angle, 0.4537856f);  // 26 degrees
    bike.safe_angle = RR_minF(bike.safe_angle, 1.4922565f);  // 85.5 degrees
    bike.max_turn_angle = 0.5235988f - bike.safe_angle;      // 30 degrees
    if (bike.max_turn_angle < 0) {
        bike.max_turn_angle = 0;
    }
}

// --- Angles ---

void RR_bikePitchToGround(Bike& bike) {
    float& pitch = bike.body.euler.y;
    pitch = bike.terrain_pitch * 0.5f + pitch * 0.5f;
}

void RR_bikeAlignToTravel(Bike& bike, const HandlingRates& handling) {
    Vec3f& euler = bike.body.euler;
    const Vec3f& vel = bike.body.vel;
    RR_bikePitchToGround(bike);
    euler.z = RR_angleWrap(euler.z + RR_angleDiff(RR_angleWrap(RR_atan2Fast(vel.y, vel.x)), euler.z) * handling.heading_level);
}

// After a while in a wheelie the front goes up further, so one that is held too long tips over.
void RR_bikeWheelieAlign(Bike& bike, const HandlingRates& handling) {
    constexpr float RAMP_SECONDS = 1;
    constexpr float MOST_TIP = 0.05f;  // radians a step
    Vec3f& euler = bike.body.euler;
    const Vec3f& vel = bike.body.vel;
    float wanted_pitch = bike.terrain_pitch * 0.5f - bike.params.wheelie_angle;
    if (WHEELIE_SAFE_SECONDS < bike.wheelie_timer) {
        const float ramp = WHEELIE_SAFE_SECONDS + RAMP_SECONDS < bike.wheelie_timer ? 1 : bike.wheelie_timer - WHEELIE_SAFE_SECONDS;
        wanted_pitch = RR_minF(euler.y - ramp * MOST_TIP * handling.wheelie_tip, wanted_pitch);
    }
    euler.y = 0.5f * wanted_pitch + 0.5f * euler.y;
    euler.z = RR_angleWrap(euler.z + RR_angleDiff(RR_angleWrap(RR_atan2Fast(vel.y, vel.x)), euler.z) * handling.heading_level);
}

void RR_bikeYawToVelocity(Bike& bike, float strength, const HandlingRates& handling) {
    Vec3f& euler = bike.body.euler;
    const Vec3f& vel = bike.body.vel;
    euler.z = RR_angleWrap(euler.z + strength * handling.heading * RR_angleDiff(RR_angleWrap(RR_atan2Fast(vel.y, vel.x)), euler.z));
}

// --- The whole step ---

void RR_bikeUpdate(Ride& ride, Bike& bike) {
    constexpr float UPRIGHT = 0.08726646f;    // 5 degrees
    constexpr float FALLS_OVER = 1.5184364f;  // 87 degrees
    const StepLength& length = ride.length;
    Body& body = bike.body;

    // Move it.
    RR_bikeDampSideImpulse(bike);
    if (bike.state == BikeState::STOPPED) {
        holdStill(ride, bike);
    }
    if (!RR_bodyIntegrateLinear(body, length) && !bike.tumbling) {
        crash(ride, bike);
    }
    bike.spin_angles.z += length.seconds * RR_vec3Dot(body.ang_vel, body.axes.z);
    bike.spin_angles.y += length.seconds * RR_vec3Dot(body.ang_vel, body.axes.y);
    bike.spin_angles.x += length.seconds * RR_vec3Dot(body.ang_vel, body.axes.x);
    if (bike.state == BikeState::STOPPED) {
        if (body.speed < BIKE_REST_SPEED) {
            body.at_rest = true;
        }
        if (std::abs(body.euler.x) > UPRIGHT) {
            body.at_rest = false;
        }
    }
    turn(bike, length, ride.handling);

    // Put it on the ground.
    RR_bodyClearImpulses(body);
    RR_bikeGroundContacts(ride, bike);
    bike.draw_pos = body.pos;
    RR_bikeUpdateState(ride, bike);
    damp(bike);

    // Where it will be after the next step.
    if (!RR_bodyPredictLinear(body, length) && !bike.tumbling) {
        crash(ride, bike);
    }
    RR_bodyPredictAngular(body, length);
    if (bike.state == BikeState::RIDING) {
        RR_bikeClampRoll(bike);
    }
    RR_bodyStepDelta(body);
    RR_bikeUpdateAxes(bike);
    RR_bikeUpdateLeanLimits(ride, bike);
    RR_bikeClearForces(bike);
    RR_bikeFindGround(ride, bike);
    const bool may_lean = bike.state == BikeState::AIRBORNE || bike.state == BikeState::WHEELIE || bike.state == BikeState::STOPPIE;
    if (std::abs(body.euler_next.x) > FALLS_OVER && !may_lean && !bike.tumbling) {
        crash(ride, bike);
    }

    updateTimers(ride, bike);
    updateSlide(ride, bike);
    updateSpeedometer(bike, length);
}
