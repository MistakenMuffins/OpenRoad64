// A wheel's force has three parts: x forward, y sideways, z along the ground's normal. The unknown ones are
// those with which the bike keeps its balance on the ground. Each condition for that is a linear equation,
// and the few of them are solved with Cramer's rule (det, inv_det). The names in all these functions:
//   X_by_Y   what one unit of the wheel force Y adds to equation X
//   X_rhs    the right-hand side of equation X, from the forces and torques known already.
//            X is normal, side or forward (forces along the bike's axes) or roll, pitch or yaw (torques about
//            its forward, side and normal axis). With one wheel down, normal and forward are for the wheel's
//            contact point, the turning of the bike included.
//   spring   the force that holds a wheel at the ground's height (RR_groundSpringForce)
//   slip     the way the tire moves over the ground
//   catch    a sliding wheel or part can catch on the ground for a step, which makes its friction up to 10
//            times as strong: that is what throws bikes over
#include "game/physics/forces.hpp"

#include <cmath>

#include "game/core/angles.hpp"
#include "game/core/numbers.hpp"
#include "game/physics/bike_contacts.hpp"
#include "game/physics/bike_step.hpp"
#include "game/physics/ride.hpp"

namespace {

constexpr float MAX_WHEEL_FORCE = 100000;  // more is taken for equations that have no good solution

BikePoint pointOf(WheelPlace place) { return place == WheelPlace::FRONT ? BikePoint::FRONT_WHEEL : BikePoint::REAR_WHEEL; }

const Friction& groundFriction(const Ride& ride, const Bike& bike, BikePoint point) {
    return ride.ground.surfaces[bike.obj[point].now.surface].friction;
}

float slideFriction(const Ride& ride, const Bike& bike, WheelPlace place) {
    return groundFriction(ride, bike, pointOf(place)).slide * bike.wheel[place].slide_friction;
}

float gripFriction(const Ride& ride, const Bike& bike, WheelPlace place) {
    return bike.wheel[place].grip_friction * groundFriction(ride, bike, pointOf(place)).grip;
}

float massPerInertia(const Body& body, const Vec3f& axis) {
    return body.params.mass / RR_bodyInertiaAbout(body, axis, true);
}

float springAt(const Ride& ride, const Bike& bike, BikePoint point, const Vec3f& normal) {
    return bike.gravity_scale * RR_groundSpringForce(ride, bike.depth[point], normal, bike.body.params.mass);
}

float wheelSpring(const Ride& ride, const Bike& bike, WheelPlace place) {
    const BikePoint point = pointOf(place);
    return ride.jumps.air_depth < bike.depth[point] ? springAt(ride, bike, point, bike.wheel[place].normal_axis) : 0;
}

// In a wheelie the ground doesn't pull the front wheel down.
float frontSpringUnlessWheelie(const Ride& ride, const Bike& bike) {
    const float spring = wheelSpring(ride, bike, WheelPlace::FRONT);
    return spring < 0 && 0 < bike.wheelie_timer ? 0 : spring;
}

// The torque about the bike's middle of one unit of a wheel's force along each of the bike's axes.
struct UnitTorques {
    Vec3f normal;
    Vec3f side;
    Vec3f forward;
};

UnitTorques unitTorques(const Bike& bike, WheelPlace place) {
    const Vec3f& arm = bike.wheel[place].arm_next;
    return {RR_vec3Cross(arm, bike.normal_axis), RR_vec3Cross(arm, bike.side_axis), RR_vec3Cross(arm, bike.forward_axis)};
}

// Which way a tire slips over the ground: the wheel's velocity less the tire's own. 1 long.
Vec3f slipDirection(const Bike& bike, WheelPlace place, float tire_speed) {
    Vec3f slip = RR_vec3Reject(RR_vec3Sub(bike.wheel[place].vel_next, RR_vec3Scale(bike.forward_axis, tire_speed)), bike.normal_axis);
    RR_vec3Normalize(slip);
    return slip;
}

// The two differ only in how they round.
float tireSpeed(const Bike& bike, const BikeWheel& wheel) { return wheel.omega * bike.speed_scale * wheel.radius; }
float tireSpeedRadiusFirst(const Bike& bike, const BikeWheel& wheel) { return wheel.omega * wheel.radius * bike.speed_scale; }

// --- Catching on the ground ---

void maybeCatch(Ride& ride, RiderId racer, const Body& body, float chance, float& friction_force, const JumpRates& rates = {}) {
    constexpr float SLOW = 10;
    if (RR_rand01(ride.randomOf(racer)) < chance * rates.catch_chance) {
        if (body.speed < SLOW) {
            chance *= body.speed * 0.1f;
        }
        friction_force *= chance * 10 * rates.catch_strength;
    }
}

// The more a wheel moves sideways, the likelier.
void maybeCatchWheel(Ride& ride, const Bike& bike, WheelPlace place, float& friction_force) {
    const BikeWheel& wheel = bike.wheel[place];
    float chance = std::abs(RR_vec3Dot(wheel.vel_next, bike.side_axis));
    if (0 < chance) {
        chance /= wheel.speed_next;
    }
    maybeCatch(ride, bike.racer, bike.body, chance, friction_force, ride.jumps);
}

bool hasNewSurface(const Bike& bike, BikePoint point) { return bike.obj[point].now.surface != bike.prev_surface[point]; }

void addFriction(const Bike& bike, BikeWheel& wheel, const Vec3f& slip, float friction_force) {
    wheel.force.x += -friction_force * RR_vec3Dot(slip, bike.forward_axis);
    wheel.force.y += -friction_force * RR_vec3Dot(slip, bike.side_axis);
}

// --- Two wheels on the ground ---

// Shares the weight between the wheels so that the bike doesn't pitch. False if there is no answer.
bool shareLoad(Bike& bike, float normal_rhs, float pitch_rhs, float pitch_by_front, float pitch_by_rear) {
    const float det = pitch_by_rear - pitch_by_front;
    if (det == 0) {
        return false;
    }
    const float inv_det = 1 / det;
    bike.wheel[WheelPlace::FRONT].force.z = (pitch_by_rear * normal_rhs - pitch_rhs) * inv_det;
    bike.wheel[WheelPlace::REAR].force.z = (pitch_rhs - pitch_by_front * normal_rhs) * inv_det;
    return true;
}

void shareLoadEvenly(Bike& bike, float normal_rhs) {
    bike.wheel[WheelPlace::REAR].force.z = bike.wheel[WheelPlace::FRONT].force.z = normal_rhs * 0.5f;
}

void limitLoads(const Ride& ride, Bike& bike) {
    for (BikeWheel& wheel : bike.wheel) {
        if (MAX_WHEEL_FORCE < std::abs(wheel.force.z)) {
            if (ride.has(OriginalBug::STRONG_PULL_BECOMES_PUSH)) {
                // ORIGINAL BUG, kept: the sign is lost, so what should hold the bike down throws it up.
                wheel.force.z = MAX_WHEEL_FORCE;
            } else {
                wheel.force.z = std::copysign(MAX_WHEEL_FORCE, wheel.force.z);
            }
        }
    }
}

void crash(Ride& ride, Bike& bike) {
    if (!bike.tumbling) {
        RR_racerCrashCount(ride, bike);
        RR_bikeCrash(ride, bike);
    }
}

// The brake holds the front wheel; above 10 metres a second a part of it acts on the whole bike instead,
// which is returned.
Vec3f addBrake(Bike& bike) {
    constexpr float FAST = 10;
    constexpr float MOST_ON_BODY = 0.8f;
    BikeWheel& front = bike.wheel[WheelPlace::FRONT];
    float brake_force = RR_bikeBrakeTorque(bike) / front.radius;
    float on_body = 0;
    if (FAST < bike.body.speed) {
        on_body = (bike.body.speed_next - FAST) * 0.01f;
        if (MOST_ON_BODY < on_body) {
            on_body = MOST_ON_BODY;
        }
        on_body *= brake_force;
        brake_force -= on_body;
    }
    front.force.x -= brake_force;
    front.torque = -brake_force * front.radius;
    return RR_vec3Scale(bike.forward_axis, -on_body);
}

void addDrive(Bike& bike) {
    BikeWheel& rear = bike.wheel[WheelPlace::REAR];
    const float drive_force = RR_bikeDriveForce(bike);
    rear.force.x += drive_force;
    rear.torque = -drive_force * rear.radius;
}

// The normal and sideways forces of two wheels that grip: five equations (normal, side, pitch, roll, yaw).
// The fifth unknown is the force of the turn along level_side (_by_turn).
void balanceRiding(const Ride& ride, Bike& bike, const UnitTorques& front_torques, const UnitTorques& rear_torques, float normal_rhs,
                   const Vec3f& front_spring_torque, const Vec3f& rear_spring_torque) {
    const Body& body = bike.body;
    BikeWheel& front = bike.wheel[WheelPlace::FRONT];
    BikeWheel& rear = bike.wheel[WheelPlace::REAR];
    const float normal_by_turn = -RR_vec3Dot(bike.level_side, bike.normal_axis);
    const float side_by_turn = -RR_vec3Dot(bike.level_side, bike.side_axis);
    const float side_rhs = -RR_vec3Dot(body.force, bike.side_axis);
    const float pitch_by_front_normal = RR_vec3Dot(front_torques.normal, bike.side_axis);
    const float pitch_by_rear_normal = RR_vec3Dot(rear_torques.normal, bike.side_axis);
    const float pitch_rhs = (-front.force.x * RR_vec3Dot(front_torques.forward, bike.side_axis) -
                             rear.force.x * RR_vec3Dot(rear_torques.forward, bike.side_axis)) * 0.5f -
                            RR_vec3Dot(body.torque, bike.side_axis) + RR_vec3Dot(front_spring_torque, bike.side_axis) +
                            RR_vec3Dot(rear_spring_torque, bike.side_axis);
    const float roll_by_front_normal = RR_vec3Dot(front_torques.normal, bike.forward_axis);
    const float roll_by_rear_normal = RR_vec3Dot(rear_torques.normal, bike.forward_axis);
    const float roll_by_front_side = RR_vec3Dot(front_torques.side, bike.forward_axis);
    const float roll_by_rear_side = RR_vec3Dot(rear_torques.side, bike.forward_axis);
    const float roll_rhs = -RR_vec3Dot(body.torque, bike.forward_axis) + RR_vec3Dot(front_spring_torque, bike.forward_axis) +
                           RR_vec3Dot(rear_spring_torque, bike.forward_axis);
    const float yaw_by_front_side = -pitch_by_front_normal;
    const float yaw_by_rear_side = -pitch_by_rear_normal;
    const float yaw_rhs = (-front.force.x * -roll_by_front_normal - rear.force.x * -roll_by_rear_normal) * 0.5f -
                          RR_vec3Dot(body.torque, bike.normal_axis);

    const float side_det = roll_by_rear_side * yaw_by_front_side - yaw_by_rear_side * roll_by_front_side;
    const float normal_det = roll_by_front_normal * pitch_by_rear_normal - pitch_by_front_normal * roll_by_rear_normal;
    const float yaw_diff = yaw_by_front_side - yaw_by_rear_side;
    const float pitch_diff = pitch_by_rear_normal - pitch_by_front_normal;
    const float det = normal_by_turn * normal_det * yaw_diff + side_by_turn * side_det * pitch_diff;
    if (det == 0) {
        shareLoadEvenly(bike, normal_rhs);
        return;
    }
    const float inv_det = 1 / det;
    // ORIGINAL BUG, kept: the sign of this one is wrong. On level ground normal_by_turn is 0, and it is gone.
    const float front_side_rhs = ride.has(OriginalBug::FRONT_LOAD_ON_SLOPES) ? side_rhs : -side_rhs;
    front.force.z = (side_by_turn * (normal_rhs * pitch_by_rear_normal - pitch_rhs) * side_det +
                     normal_by_turn * (front_side_rhs * pitch_by_rear_normal * side_det +
                                       yaw_diff * (roll_rhs * pitch_by_rear_normal - pitch_rhs * roll_by_rear_normal) +
                                       pitch_by_rear_normal * yaw_rhs * (roll_by_rear_side - roll_by_front_side))) * inv_det;
    rear.force.z = (side_by_turn * (pitch_rhs - pitch_by_front_normal * normal_rhs) * side_det +
                    normal_by_turn * (pitch_by_front_normal * side_rhs * side_det +
                                      yaw_diff * (pitch_rhs * roll_by_front_normal - pitch_by_front_normal * roll_rhs) +
                                      pitch_by_front_normal * yaw_rhs * (roll_by_front_side - roll_by_rear_side))) * inv_det;
    front.force.y = (side_by_turn * (yaw_by_rear_side * normal_rhs * normal_det +
                                     pitch_diff * (yaw_rhs * roll_by_rear_side - roll_rhs * yaw_by_rear_side) +
                                     pitch_rhs * yaw_by_rear_side * (roll_by_rear_normal - roll_by_front_normal)) +
                     normal_by_turn * (yaw_rhs - yaw_by_rear_side * side_rhs) * normal_det) * inv_det;
    rear.force.y = (side_by_turn * (pitch_by_front_normal * normal_rhs * normal_det +
                                    pitch_diff * (yaw_by_front_side * roll_rhs - yaw_rhs * roll_by_front_side) +
                                    pitch_rhs * yaw_by_front_side * (roll_by_front_normal - roll_by_rear_normal)) +
                    normal_by_turn * (yaw_by_front_side * side_rhs - yaw_rhs) * normal_det) * inv_det;
}

// Does each tire hold that? The first one that doesn't, the rear one before the front one, gets forces in
// proportion to its load, and then the loads are worked out again.
void limitToGrip(const Ride& ride, Bike& bike, const UnitTorques& front_torques, const UnitTorques& rear_torques, float normal_rhs,
                 const Vec3f& front_spring_torque, const Vec3f& rear_spring_torque) {
    BikeWheel& front = bike.wheel[WheelPlace::FRONT];
    BikeWheel& rear = bike.wheel[WheelPlace::REAR];
    const TireGrip rear_grip = RR_bikeWheelGrip(ride, bike, rear);
    const TireGrip front_grip = RR_bikeWheelGrip(ride, bike, front);
    for (BikeWheel* const wheel : {&rear, &front}) {
        if (wheel->force.z < 0) {
            wheel->force.x = wheel->force.y = 0;
        }
    }
    const float pitch_by_front_normal = RR_vec3Dot(front_torques.normal, bike.side_axis);
    const float pitch_by_rear_normal = RR_vec3Dot(rear_torques.normal, bike.side_axis);
    const float pitch_rhs = -RR_vec3Dot(bike.body.torque, bike.side_axis) + RR_vec3Dot(front_spring_torque, bike.side_axis) +
                            RR_vec3Dot(rear_spring_torque, bike.side_axis);
    if (rear_grip.force > rear_grip.limit) {
        const float side_per_normal = rear_grip.friction * rear.force.y / rear_grip.force;
        const float forward_per_normal = gripFriction(ride, bike, WheelPlace::REAR) * rear.force.x / rear_grip.force;
        const float pitch_by_rear = pitch_by_rear_normal + RR_vec3Dot(rear_torques.forward, bike.side_axis) * forward_per_normal;
        if (!shareLoad(bike, normal_rhs, pitch_rhs, pitch_by_front_normal, pitch_by_rear)) {
            return;
        }
        const float front_force = std::abs(front.force.y);
        float front_limit = front.grip_friction * RR_maxF(front.force.z, rear.force.z) * groundFriction(ride, bike, BikePoint::FRONT_WHEEL).grip;
        if (front_limit < 0) {
            front_limit = 0;
        }
        if (front_limit < front_force) {
            front.force.y /= front_force;
            front.force.y *= front_limit;
        }
        rear.force.y = side_per_normal * rear.force.z;
        rear.force.x = forward_per_normal * rear.force.z;
        return;
    }
    const float friction = gripFriction(ride, bike, WheelPlace::FRONT);
    if (RR_maxF(front_grip.limit, friction * rear.force.z) < front_grip.force) {
        const float side_per_normal = friction * front.force.y / front_grip.force;
        const float forward_per_normal = friction * front.force.x / front_grip.force;
        const float pitch_by_front = pitch_by_front_normal + RR_vec3Dot(front_torques.forward, bike.side_axis) * forward_per_normal;
        if (shareLoad(bike, normal_rhs, pitch_rhs, pitch_by_front, pitch_by_rear_normal)) {
            front.force.y = side_per_normal * front.force.z;
            front.force.x = forward_per_normal * front.force.z;
        }
    }
}

// One wheel grips and its forward force is known, the other one slides. Three equations (normal, pitch and
// roll) give both normal forces and the sideways force of the one that grips; then comes the friction of
// the other one.
void balanceOneSliding(Ride& ride, Bike& bike, WheelPlace grip_place, WheelPlace slide_place, float front_spring, const Vec3f& slip) {
    const Body& body = bike.body;
    BikeWheel& front = bike.wheel[WheelPlace::FRONT];
    BikeWheel& rear = bike.wheel[WheelPlace::REAR];
    BikeWheel& grip = bike.wheel[grip_place];
    BikeWheel& slide = bike.wheel[slide_place];
    const float rear_spring = wheelSpring(ride, bike, WheelPlace::REAR);
    const Vec3f front_spring_torque = RR_vec3Scale(RR_vec3Cross(front.arm_next, bike.normal_axis), front_spring);
    const Vec3f rear_spring_torque = RR_vec3Scale(RR_vec3Cross(rear.arm_next, bike.normal_axis), rear_spring);
    const UnitTorques grip_torques = unitTorques(bike, grip_place);
    const Vec3f slide_normal_torque = RR_vec3Cross(slide.arm_next, bike.normal_axis);
    const Vec3f slip_torque = RR_vec3Cross(slide.arm_next, slip);
    const float friction = slideFriction(ride, bike, slide_place);

    const float normal_rhs = -RR_vec3Dot(body.force, bike.normal_axis) + rear_spring + front_spring;
    const float pitch_by_grip_normal = RR_vec3Dot(grip_torques.normal, bike.side_axis);
    const float pitch_by_slide_normal = RR_vec3Dot(slide_normal_torque, bike.side_axis) - friction * RR_vec3Dot(slip_torque, bike.side_axis);
    const float pitch_rhs = -RR_vec3Dot(body.torque, bike.side_axis) - grip.force.x * RR_vec3Dot(grip_torques.forward, bike.side_axis) +
                            RR_vec3Dot(rear_spring_torque, bike.side_axis) + RR_vec3Dot(front_spring_torque, bike.side_axis);
    const float roll_by_grip_normal = RR_vec3Dot(grip_torques.normal, bike.forward_axis);
    const float roll_by_slide_normal = RR_vec3Dot(slide_normal_torque, bike.forward_axis) - friction * RR_vec3Dot(slip_torque, bike.forward_axis);
    const float roll_by_grip_side = RR_vec3Dot(grip_torques.side, bike.forward_axis);
    const float roll_rhs = -RR_vec3Dot(body.torque, bike.forward_axis) - grip.force.x * RR_vec3Dot(grip_torques.forward, bike.forward_axis) +
                           RR_vec3Dot(rear_spring_torque, bike.forward_axis) + RR_vec3Dot(front_spring_torque, bike.forward_axis);
    const float pitch_by_grip_side = 0;  // a sideways force has no torque about side_axis
    const float det = roll_by_slide_normal * pitch_by_grip_side - pitch_by_slide_normal * roll_by_grip_side +
                      pitch_by_grip_normal * roll_by_grip_side - roll_by_grip_normal * pitch_by_grip_side;
    if (det == 0) {
        front.force.y = 0;
        shareLoadEvenly(bike, normal_rhs);
        return;
    }
    const float inv_det = 1 / det;
    grip.force.z = (normal_rhs * (roll_by_slide_normal * pitch_by_grip_side - pitch_by_slide_normal * roll_by_grip_side) +
                    pitch_rhs * roll_by_grip_side - roll_rhs * pitch_by_grip_side) * inv_det;
    slide.force.z = (normal_rhs * pitch_by_grip_normal * roll_by_grip_side - normal_rhs * pitch_by_grip_side * roll_by_grip_normal -
                     pitch_rhs * roll_by_grip_side + roll_rhs * pitch_by_grip_side) * inv_det;
    grip.force.y = (normal_rhs * (pitch_by_slide_normal * roll_by_grip_normal - pitch_by_grip_normal * roll_by_slide_normal) +
                    pitch_rhs * (roll_by_slide_normal - roll_by_grip_normal) +
                    roll_rhs * (pitch_by_grip_normal - pitch_by_slide_normal)) * inv_det;

    float friction_force = friction * slide.force.z;
    // ORIGINAL BUG, kept: nobody asks whether the surface has just changed, as when both wheels slide. So the
    // wheel can catch in any step, on an even road too.
    if (ride.has(OriginalBug::SLIDES_CATCH_ANYWHERE) || hasNewSurface(bike, pointOf(slide_place))) {
        maybeCatchWheel(ride, bike, slide_place, friction_force);
    }
    addFriction(bike, slide, slip, friction_force);
}

// --- One wheel on the ground ---

// What the equations for a single wheel have in common.
struct OneWheel {
    UnitTorques torques;
    float arm_normal;  // the wheel's arm along the bike's axes
    float arm_side;
    float arm_forward;
    float arm_sq;
    float normal_by_normal;
    float normal_rhs;
    float forward_rhs;
    float roll_rhs;
};

OneWheel oneWheel(const Ride& ride, const Bike& bike, WheelPlace place) {
    const Body& body = bike.body;
    const Vec3f& arm = bike.wheel[place].arm_next;
    OneWheel one;
    one.torques = unitTorques(bike, place);
    one.arm_normal = RR_vec3Dot(arm, bike.normal_axis);
    one.arm_side = RR_vec3Dot(arm, bike.side_axis);
    one.arm_forward = RR_vec3Dot(arm, bike.forward_axis);
    one.arm_sq = RR_vec3Dot(arm, arm);

    const float spring = wheelSpring(ride, bike, place);
    const Vec3f spring_torque = RR_vec3Scale(one.torques.normal, spring);
    const Vec3f spring_torque_x_arm = RR_vec3Cross(spring_torque, arm);
    const Vec3f torque_x_arm = RR_vec3Cross(body.torque, arm);
    const float mass_per_torque_inertia = massPerInertia(body, body.torque);
    one.normal_by_normal = massPerInertia(body, one.torques.normal) * (one.arm_sq - one.arm_normal * one.arm_normal) + 1;
    one.normal_rhs = -RR_vec3Dot(body.force, bike.normal_axis) - mass_per_torque_inertia * RR_vec3Dot(torque_x_arm, bike.normal_axis) + spring +
                     mass_per_torque_inertia * RR_vec3Dot(spring_torque_x_arm, bike.normal_axis);
    one.forward_rhs = -RR_vec3Dot(body.force, bike.forward_axis) - mass_per_torque_inertia * RR_vec3Dot(torque_x_arm, bike.forward_axis) +
                      mass_per_torque_inertia * RR_vec3Dot(spring_torque_x_arm, bike.forward_axis);
    one.roll_rhs = -RR_vec3Dot(body.torque, bike.forward_axis) + RR_vec3Dot(spring_torque, bike.forward_axis);
    return one;
}

// The only wheel on the ground slides. One equation gives its normal force: it must not move into the
// ground. Friction works against the way it moves; how fast it turns doesn't matter.
void slideOnOneWheel(const Ride& ride, Bike& bike, WheelPlace place) {
    const Body& body = bike.body;
    BikeWheel& wheel = bike.wheel[place];
    const OneWheel one = oneWheel(ride, bike, place);
    wheel.force.z = one.normal_by_normal != 0 ? one.normal_rhs / one.normal_by_normal : one.normal_rhs;
    Vec3f slip = RR_vec3Add(RR_vec3Cross(body.ang_vel, wheel.arm), body.vel_next);
    RR_vec3Normalize(slip);
    addFriction(bike, wheel, slip, slideFriction(ride, bike, place) * wheel.force.z);
    // The original takes the front wheel's radius for the rear one too. Nobody can notice:
    // RR_bikeWheelSpinUpdate sets the torque anew before it reads it.
    wheel.torque = wheel.force.x * bike.wheel[WheelPlace::FRONT].radius;
}

// --- RR_bikeForcesDown ---

// A part of a fallen bike that touches the ground.
struct LyingPart {
    BikePoint point;
    Vec3f arm;
};

Vec3f bodyArm(const Bike& bike) { return RR_vec3Scale(bike.normal_axis, -bike.body.params.radius); }

// The spring pushes a part out of the ground, with friction of its own. The body's push goes through its
// middle and doesn't turn it.
void pushOut(const Ride& ride, Bike& bike, const LyingPart& part, float friction) {
    if (!(GROUND_DEPTH_AIR < bike.depth[part.point])) {
        return;
    }
    Body& body = bike.body;
    const Vec3f& normal = bike.obj[part.point].now.normal;
    const float spring = springAt(ride, bike, part.point, normal);
    const Vec3f push = RR_vec3Scale(normal, spring);
    if (part.point == BikePoint::BODY) {
        body.force = RR_vec3Add(body.force, push);
    } else {
        addForceAt(body, part.arm, push);
    }
    if (0 < spring) {
        addForceAt(body, part.arm, RR_vec3Scale(slideDirection(body, part.arm, normal), -(friction * spring)));
    }
}

// --- RR_bikeForces ---

void addGravityAndDrag(const Ride& ride, Bike& bike) {
    const RideTuning& tuning = ride.tuning();
    Body& body = bike.body;
    if (bike.state == BikeState::AIRBORNE) {
        // Goes over to air_gravity within a second.
        if (1 <= bike.airborne_timer) {
            body.force.z -= body.params.mass * bike.air_gravity_scale * tuning.air_gravity * bike.values.gravity;
        } else {
            body.force.z -= body.params.mass * (bike.airborne_timer * bike.air_gravity_scale * tuning.air_gravity +
                                                (1 - bike.airborne_timer) * tuning.gravity) * bike.values.gravity;
        }
        return;
    }
    body.force.z -= body.params.mass * bike.gravity_scale * tuning.gravity;
    addDrag(ride, body, bike.drag_factor);
}

// A spring that turns the bike back by the angle `too_far`, damped so that it doesn't swing.
void addPitchSpring(Bike& bike, float spring, float too_far) {
    Body& body = bike.body;
    const float damping = 2 * std::sqrt(spring * body.params.inertia.y);
    const float pitch_vel = RR_vec3Dot(body.ang_vel_next, bike.side_axis);
    const float torque = -spring * too_far - damping * pitch_vel;
    body.torque = RR_vec3Add(body.torque, RR_vec3Scale(bike.side_axis, torque));
}

void addWheelieSpring(Bike& bike) {
    constexpr float EVEN_PULL_SECONDS = 1.25f;  // with more than this left it pulls evenly, whatever the angle
    constexpr float EVEN_PULL_ANGLE = 0.185f;
    constexpr float SPIN_LEFT = 0.99f;
    Body& body = bike.body;
    if (0 < bike.wheelie_timer) {
        const float wanted_pitch = bike.terrain_pitch * 0.5f - bike.params.wheelie_angle;
        addPitchSpring(bike, bike.params.wheelie_spring,
                       EVEN_PULL_SECONDS < bike.wheelie_timer ? EVEN_PULL_ANGLE : RR_angleDiff(body.euler_next.y, wanted_pitch));
        body.ang_mom = RR_vec3Scale(body.ang_mom, SPIN_LEFT);
        body.ang_vel = RR_vec3Scale(body.ang_vel, SPIN_LEFT);
        body.ang_vel_next = RR_vec3Scale(body.ang_vel_next, SPIN_LEFT);
    } else if (bike.state == BikeState::WHEELIE) {
        // It is over: back down.
        addPitchSpring(bike, bike.params.wheelie_spring * 0.25f, RR_angleDiff(body.euler_next.y, bike.terrain_pitch));
    }
}

void addContactForces(Ride& ride, Bike& bike) {
    switch (bike.state) {
        case BikeState::STOPPED: RR_bikeForcesStopped(ride, bike); break;
        case BikeState::RIDING: RR_bikeForcesRiding(ride, bike); break;
        case BikeState::REAR_SLIDE: RR_bikeForcesRearSlide(ride, bike); break;
        case BikeState::FRONT_SLIDE: RR_bikeForcesFrontSlide(ride, bike); break;
        case BikeState::SLIDING: RR_bikeForcesSliding(ride, bike); break;
        case BikeState::BURNOUT: RR_bikeForcesBurnout(ride, bike); break;
        case BikeState::AIRBORNE: break;
        case BikeState::WHEELIE: RR_bikeForcesWheelie(ride, bike); break;
        case BikeState::STOPPIE: RR_bikeForcesStoppie(ride, bike); break;
        case BikeState::WHEELIE_SLIDE: RR_bikeForcesWheelieSlide(ride, bike); break;
        case BikeState::STOPPIE_SLIDE: RR_bikeForcesStoppieSlide(ride, bike); break;
        case BikeState::DOWN_BODY:
        case BikeState::DOWN_FRONT:
        case BikeState::DOWN_REAR: RR_bikeForcesDown(ride, bike); break;
    }
}

// Against a movement, whether through the air or turning.
float dragOf(const Ride& ride, const Body& body, float speed) {
    const RideTuning& tuning = ride.tuning();
    return (tuning.drag * speed + tuning.drag_sq * speed * speed) * body.params.drag_scale;
}

}  // namespace

// --- For riders too ---

void addForceAt(Body& body, const Vec3f& arm, const Vec3f& force) {
    body.force = RR_vec3Add(body.force, force);
    body.torque = RR_vec3Add(body.torque, RR_vec3Cross(arm, force));
}

Vec3f slideDirection(const Body& body, const Vec3f& arm, const Vec3f& normal) {
    Vec3f direction = RR_vec3Reject(RR_vec3Add(body.vel_next, RR_vec3Cross(body.ang_vel_next, arm)), normal);
    RR_vec3Normalize(direction);
    return direction;
}

void addDrag(const Ride& ride, Body& body, float factor) {
    Vec3f direction = body.vel_next;
    float speed = RR_vec3Normalize(direction);
    body.force = RR_vec3Sub(body.force, RR_vec3Scale(direction, dragOf(ride, body, speed) * factor));
    direction = body.ang_vel_next;
    speed = RR_vec3Normalize(direction);
    body.torque = RR_vec3Sub(body.torque, RR_vec3Scale(direction, dragOf(ride, body, speed)));
}

float RR_groundSpringForce(const Ride& ride, float depth, const Vec3f& normal, float mass) {
    constexpr float HIGHEST = -0.6f;
    const float stiffness = ride.tuning().gravity * 0.06667f;
    depth = RR_clampF(depth, HIGHEST, GROUND_DEPTH_MAX);
    // On a slope the height is more than the way to the ground.
    return -(stiffness * mass * ride.length.rate) * (-depth / normal.z);
}

// First the part it lies on: the force that keeps it from moving into the ground, never a pull, and friction
// against the way it slides. Then each part in the ground is pushed out.
void RR_bikeForcesDown(Ride& ride, Bike& bike) {
    constexpr float CATCH_CHANCE = 0.8f;
    Body& body = bike.body;
    const LyingPart front_end = {BikePoint::FRONT_END, bike.front_arm};
    const LyingPart rear_end = {BikePoint::REAR_END, bike.rear_arm};
    const LyingPart middle = {BikePoint::BODY, bodyArm(bike)};
    const LyingPart& lies_on = bike.state == BikeState::DOWN_FRONT ? front_end : bike.state == BikeState::DOWN_REAR ? rear_end : middle;
    const Vec3f& arm = lies_on.arm;
    const Vec3f normal = lies_on.point == BikePoint::BODY ? bike.normal_axis : bike.obj[lies_on.point].now.normal;
    const float friction = groundFriction(ride, bike, lies_on.point).slide * ride.tuning().friction[body.params.friction_kind].slide;

    const Vec3f arm_x_normal = RR_vec3Cross(arm, normal);
    const Vec3f torque_x_arm = RR_vec3Cross(body.torque, arm);
    const float arm_normal = RR_vec3Dot(arm, normal);
    const float normal_by_normal = massPerInertia(body, arm_x_normal) * (RR_vec3Dot(arm, arm) - arm_normal * arm_normal) + 1;
    float normal_force = -RR_vec3Dot(body.force, bike.normal_axis) - massPerInertia(body, body.torque) * RR_vec3Dot(torque_x_arm, bike.normal_axis);
    if (normal_by_normal != 0) {
        normal_force /= normal_by_normal;
    }
    if (normal_force < 0) {
        normal_force = 0;
    }
    float friction_force = friction * normal_force;
    if (body.params.mass * body.speed_next < std::abs(friction_force * ride.length.seconds)) {
        friction_force = body.params.mass * body.speed_next * ride.length.rate;  // just enough to stop it
    }
    maybeCatch(ride, bike.racer, body, hasNewSurface(bike, lies_on.point) ? CATCH_CHANCE : 0, friction_force);
    const Vec3f direction = slideDirection(body, arm, normal);
    addForceAt(body, arm, RR_vec3Scale(normal, normal_force));
    addForceAt(body, arm, RR_vec3Scale(direction, -friction_force));

    for (const LyingPart& part : {front_end, rear_end, middle}) {
        pushOut(ride, bike, part, friction);
    }
}

// Both wheels grip: the normal way to ride.
void RR_bikeForcesRiding(Ride& ride, Bike& bike) {
    Body& body = bike.body;
    BikeWheel& front = bike.wheel[WheelPlace::FRONT];
    BikeWheel& rear = bike.wheel[WheelPlace::REAR];
    const float front_spring = frontSpringUnlessWheelie(ride, bike);
    const float rear_spring = wheelSpring(ride, bike, WheelPlace::REAR);
    const UnitTorques front_torques = unitTorques(bike, WheelPlace::FRONT);
    const UnitTorques rear_torques = unitTorques(bike, WheelPlace::REAR);
    const Vec3f front_spring_torque = RR_vec3Scale(front_torques.normal, front_spring);
    const Vec3f rear_spring_torque = RR_vec3Scale(rear_torques.normal, rear_spring);
    const Vec3f body_brake_force = addBrake(bike);
    addDrive(bike);

    const float normal_rhs = -RR_vec3Dot(body.force, bike.normal_axis) + front_spring + rear_spring;
    balanceRiding(ride, bike, front_torques, rear_torques, normal_rhs, front_spring_torque, rear_spring_torque);
    if (MAX_WHEEL_FORCE < std::abs(front.force.z) || MAX_WHEEL_FORCE < std::abs(rear.force.z)) {
        front.force = rear.force = {0, 0, normal_rhs * 0.5f};
        crash(ride, bike);
    }
    limitToGrip(ride, bike, front_torques, rear_torques, normal_rhs, front_spring_torque, rear_spring_torque);
    if (MAX_WHEEL_FORCE < RR_vec3Length(front.force) || MAX_WHEEL_FORCE < RR_vec3Length(rear.force)) {
        front.force = rear.force = {};
        crash(ride, bike);
    }

    body.force = RR_vec3Add(body.force, body_brake_force);
    // The turned front wheel pushes the bike sideways.
    const float steer_force = -body.params.mass * RR_vec3Dot(body.vel, bike.forward_axis) * consoleTan(bike.turn_angle);
    const Vec3f steer = RR_vec3Scale(bike.level_side, steer_force);
    body.force = RR_vec3Add(body.force, steer);
    bike.wheel_force = RR_vec3Add(bike.wheel_force, steer);
}

// Only the rear wheel is on the ground, and grips. Two equations: the bike doesn't roll over, and the wheel
// doesn't move into the ground.
void RR_bikeForcesWheelie(const Ride& ride, Bike& bike) {
    BikeWheel& rear = bike.wheel[WheelPlace::REAR];
    const OneWheel one = oneWheel(ride, bike, WheelPlace::REAR);
    addDrive(bike);
    const float roll_by_normal = RR_vec3Dot(one.torques.normal, bike.forward_axis);
    const float roll_by_side = RR_vec3Dot(one.torques.side, bike.forward_axis);
    const float normal_by_side = -massPerInertia(bike.body, one.torques.side) * one.arm_normal * one.arm_side;
    const float det = roll_by_normal * normal_by_side - roll_by_side * one.normal_by_normal;
    if (det != 0) {
        const float inv_det = 1 / det;
        rear.force.z = (normal_by_side * one.roll_rhs - roll_by_side * one.normal_rhs) * inv_det;
        rear.force.y = (roll_by_normal * one.normal_rhs - one.normal_by_normal * one.roll_rhs) * inv_det;
    } else {
        // A torque as the force: normal_rhs was meant. Nobody can notice, as det is almost never exactly 0.
        rear.force.z = one.roll_rhs;
    }
    // Only for how far the tires slide: the forces aren't limited here.
    RR_bikeWheelGrip(ride, bike, bike.wheel[WheelPlace::FRONT]);
    RR_bikeWheelGrip(ride, bike, rear);
}

// Only the front wheel is on the ground, and grips. Three equations: the bike doesn't roll over, and the
// wheel moves neither into the ground nor forward, as far as the brake can hold it.
void RR_bikeForcesStoppie(const Ride& ride, Bike& bike) {
    const Body& body = bike.body;
    BikeWheel& front = bike.wheel[WheelPlace::FRONT];
    const OneWheel one = oneWheel(ride, bike, WheelPlace::FRONT);
    const float mass_per_normal_inertia = massPerInertia(body, one.torques.normal);
    const float mass_per_side_inertia = massPerInertia(body, one.torques.side);
    const float mass_per_forward_inertia = massPerInertia(body, one.torques.forward);
    const float brake_force = RR_bikeBrakeTorque(bike) / front.radius;

    const float roll_by_forward = 0;  // a forward force has no torque about forward_axis
    const float roll_by_normal = RR_vec3Dot(one.torques.normal, bike.forward_axis);
    const float roll_by_side = RR_vec3Dot(one.torques.side, bike.forward_axis);
    const float roll_rhs = one.roll_rhs;
    const float normal_by_normal = one.normal_by_normal;
    const float normal_by_side = -mass_per_side_inertia * one.arm_normal * one.arm_side;
    const float normal_by_forward = -mass_per_forward_inertia * one.arm_normal * one.arm_forward;
    const float normal_rhs = one.normal_rhs;
    const float forward_by_normal = -mass_per_normal_inertia * one.arm_forward * one.arm_normal;
    const float forward_by_side = -mass_per_side_inertia * one.arm_forward * one.arm_side;
    const float forward_by_forward = mass_per_forward_inertia * (one.arm_sq - one.arm_forward * one.arm_forward) + 1;
    const float forward_rhs = one.forward_rhs;
    const float det = roll_by_normal * (forward_by_side * normal_by_forward - normal_by_side * forward_by_forward) +
                      normal_by_normal * (roll_by_side * forward_by_forward - forward_by_side * roll_by_forward) +
                      forward_by_normal * (normal_by_side * roll_by_forward - roll_by_side * normal_by_forward);
    if (det != 0) {
        const float inv_det = 1 / det;
        front.force.z = (roll_rhs * (forward_by_side * normal_by_forward - normal_by_side * forward_by_forward) +
                         normal_rhs * (roll_by_side * forward_by_forward - forward_by_side * roll_by_forward) +
                         forward_rhs * (normal_by_side * roll_by_forward - roll_by_side * normal_by_forward)) * inv_det;
        front.force.y = (roll_rhs * (normal_by_normal * forward_by_forward - normal_by_forward * forward_by_normal) +
                         normal_rhs * (forward_by_normal * roll_by_forward - roll_by_normal * forward_by_forward) +
                         forward_rhs * (roll_by_normal * normal_by_forward - normal_by_normal * roll_by_forward)) * inv_det;
        front.force.x = (roll_rhs * (normal_by_side * forward_by_normal - normal_by_normal * forward_by_side) +
                         normal_rhs * (roll_by_normal * forward_by_side - roll_by_side * forward_by_normal) +
                         forward_rhs * (normal_by_normal * roll_by_side - roll_by_normal * normal_by_side)) * inv_det;
    } else {
        front.force = {0, 0, normal_rhs};
    }
    if (brake_force < front.force.x) {
        front.force.x = brake_force;
    } else if (front.force.x < -brake_force) {
        front.force.x = -brake_force;
    }
    front.torque = front.force.x * front.radius;
}

// Both wheels slide, so only the two normal forces are unknown: friction is in proportion to them.
void RR_bikeForcesSliding(Ride& ride, Bike& bike) {
    const Body& body = bike.body;
    BikeWheel& front = bike.wheel[WheelPlace::FRONT];
    BikeWheel& rear = bike.wheel[WheelPlace::REAR];
    const float front_spring = wheelSpring(ride, bike, WheelPlace::FRONT);
    const float rear_spring = wheelSpring(ride, bike, WheelPlace::REAR);
    const Vec3f front_normal_torque = RR_vec3Cross(front.arm_next, bike.normal_axis);
    const Vec3f rear_normal_torque = RR_vec3Cross(rear.arm_next, bike.normal_axis);
    const Vec3f front_slip = slipDirection(bike, WheelPlace::FRONT, tireSpeed(bike, front));
    const Vec3f rear_slip = slipDirection(bike, WheelPlace::REAR, tireSpeed(bike, rear));
    const float front_friction = slideFriction(ride, bike, WheelPlace::FRONT);
    const float rear_friction = slideFriction(ride, bike, WheelPlace::REAR);

    const float normal_rhs = -RR_vec3Dot(body.force, bike.normal_axis) + rear_spring + front_spring;
    const float pitch_by_front_normal = RR_vec3Dot(front_normal_torque, bike.side_axis) -
                                        front_friction * RR_vec3Dot(RR_vec3Cross(front.arm_next, front_slip), bike.side_axis);
    const float pitch_by_rear_normal = RR_vec3Dot(rear_normal_torque, bike.side_axis) -
                                       rear_friction * RR_vec3Dot(RR_vec3Cross(rear.arm_next, rear_slip), bike.side_axis);
    const float pitch_rhs = -RR_vec3Dot(body.torque, bike.side_axis) + RR_vec3Dot(RR_vec3Scale(rear_normal_torque, rear_spring), bike.side_axis) +
                            RR_vec3Dot(RR_vec3Scale(front_normal_torque, front_spring), bike.side_axis);
    if (!shareLoad(bike, normal_rhs, pitch_rhs, pitch_by_front_normal, pitch_by_rear_normal)) {
        shareLoadEvenly(bike, normal_rhs);
        return;
    }
    limitLoads(ride, bike);
    const auto add_friction = [&](WheelPlace place, float friction, const Vec3f& slip) {
        float friction_force = friction * bike.wheel[place].force.z;
        if (hasNewSurface(bike, pointOf(place))) {
            maybeCatchWheel(ride, bike, place, friction_force);
        }
        addFriction(bike, bike.wheel[place], slip, friction_force);
    };
    add_friction(WheelPlace::FRONT, front_friction, front_slip);
    add_friction(WheelPlace::REAR, rear_friction, rear_slip);
}

void RR_bikeForcesRearSlide(Ride& ride, Bike& bike) {
    BikeWheel& front = bike.wheel[WheelPlace::FRONT];
    const float brake_force = RR_bikeBrakeTorque(bike) / front.radius;
    front.force.x -= brake_force;
    front.torque = -brake_force * front.radius;
    const float tire_speed = tireSpeedRadiusFirst(bike, bike.wheel[WheelPlace::REAR]);
    balanceOneSliding(ride, bike, WheelPlace::FRONT, WheelPlace::REAR, wheelSpring(ride, bike, WheelPlace::FRONT),
                      slipDirection(bike, WheelPlace::REAR, tire_speed));
}

void RR_bikeForcesFrontSlide(Ride& ride, Bike& bike) {
    addDrive(bike);
    const float tire_speed = tireSpeed(bike, bike.wheel[WheelPlace::FRONT]);
    balanceOneSliding(ride, bike, WheelPlace::REAR, WheelPlace::FRONT, frontSpringUnlessWheelie(ride, bike),
                      slipDirection(bike, WheelPlace::FRONT, tire_speed));
}

void RR_bikeForcesStoppieSlide(const Ride& ride, Bike& bike) { slideOnOneWheel(ride, bike, WheelPlace::FRONT); }
void RR_bikeForcesWheelieSlide(const Ride& ride, Bike& bike) { slideOnOneWheel(ride, bike, WheelPlace::REAR); }

// Does it start to move, or does it stay? If the engine is stronger than the brake, as far as the tires hold
// either, the bike gets a speed of 1 at once.
void RR_bikeForcesStopped(const Ride& ride, Bike& bike) {
    constexpr float PITCH_PUSH = 100;
    constexpr float START_SPEED = 1;
    Body& body = bike.body;
    BikeWheel& front = bike.wheel[WheelPlace::FRONT];
    BikeWheel& rear = bike.wheel[WheelPlace::REAR];
    body.torque = RR_vec3Add(body.torque, RR_vec3Scale(bike.side_axis, PITCH_PUSH));
    shareLoad(bike, -RR_vec3Dot(body.force, bike.normal_axis), -RR_vec3Dot(body.torque, bike.side_axis),
              RR_vec3Dot(RR_vec3Cross(front.arm_next, bike.normal_axis), bike.side_axis),
              RR_vec3Dot(RR_vec3Cross(rear.arm_next, bike.normal_axis), bike.side_axis));

    float brake_force = RR_bikeBrakeTorque(bike) / front.radius;
    if (gripFriction(ride, bike, WheelPlace::FRONT) * front.force.z < brake_force || front.jammed) {
        const float ground = groundFriction(ride, bike, BikePoint::FRONT_WHEEL).slide;
        // ORIGINAL BUG, kept: the ground's sliding friction with the tire's gripping one. A held wheel that
        // slides brakes up to half too hard.
        const float tire = ride.has(OriginalBug::STANDING_BRAKE_TOO_STRONG) ? front.grip_friction : front.slide_friction;
        brake_force = ground * tire * front.force.z;
    }
    float drive_force = RR_bikeDriveForce(bike);
    const float rear_limit = gripFriction(ride, bike, WheelPlace::REAR) * rear.force.z;
    const bool rear_spins = rear_limit < drive_force;
    if (rear_spins) {
        drive_force = rear_limit;
    }

    front.force = {};
    rear.force = {};
    if (drive_force <= brake_force) {
        front.new_state = WheelState::STOPPED;
        rear.new_state = WheelState::STOPPED;
        RR_bodyClearForces(body);
    } else {
        const float forward_force = RR_vec3Dot(body.force, bike.forward_axis) + drive_force - brake_force;
        body.force = RR_vec3Scale(bike.forward_axis, forward_force);
        body.vel = body.vel_next = RR_vec3Scale(bike.forward_axis, START_SPEED);
        body.speed = body.speed_next = START_SPEED;
        body.at_rest = false;
        for (BikeWheel& wheel : bike.wheel) {
            wheel.new_state = WheelState::ROLLING;
            wheel.vel = wheel.vel_next = body.vel;
            wheel.speed_next = START_SPEED;
            wheel.omega = START_SPEED / (wheel.radius * bike.speed_scale);
        }
    }
    // ORIGINAL BUG, kept: it notes that the rear tire doesn't hold the engine, but then sets the wheel's state
    // again, as above. So a bike that stands can't make a burnout, only one that still rolls a little.
    if (rear_spins && !ride.has(OriginalBug::NO_BURNOUT_FROM_STANDING)) {
        rear.new_state = WheelState::SLIDING;
    }
}

// The brake holds the front wheel, and the rear one spins. Four equations (normal, pitch, forward and side)
// give both normal forces and what holds the front wheel in place while the bike turns about it.
void RR_bikeForcesBurnout(const Ride& ride, Bike& bike) {
    constexpr float REAR_SIDE_SCALE = 1.5f;
    Body& body = bike.body;
    BikeWheel& front = bike.wheel[WheelPlace::FRONT];
    BikeWheel& rear = bike.wheel[WheelPlace::REAR];
    // The more it leans, the more it goes sideways.
    const float lean_pull = body.params.mass * ride.tuning().gravity * consoleSin(body.euler.x);
    body.force = RR_vec3Add(body.force, RR_vec3Scale(bike.side_axis, lean_pull));

    const UnitTorques front_torques = unitTorques(bike, WheelPlace::FRONT);
    const Vec3f rear_normal_torque = RR_vec3Cross(rear.arm_next, bike.normal_axis);
    const float front_spring = wheelSpring(ride, bike, WheelPlace::FRONT);
    const float rear_spring = wheelSpring(ride, bike, WheelPlace::REAR);
    const Vec3f front_spring_torque = RR_vec3Scale(front_torques.normal, front_spring);
    const Vec3f rear_spring_torque = RR_vec3Scale(rear_normal_torque, rear_spring);
    // The friction of each wheel for one unit of its load.
    const Vec3f front_friction = RR_vec3Scale(slipDirection(bike, WheelPlace::FRONT, 0), -slideFriction(ride, bike, WheelPlace::FRONT));
    const Vec3f rear_friction = RR_vec3Scale(slipDirection(bike, WheelPlace::REAR, tireSpeedRadiusFirst(bike, rear)),
                                             -slideFriction(ride, bike, WheelPlace::REAR));
    const Vec3f rear_friction_torque = RR_vec3Cross(rear.arm_next, rear_friction);

    const float normal_rhs = -RR_vec3Dot(body.force, bike.normal_axis) + rear_spring + front_spring;
    const float pitch_by_front_normal = RR_vec3Dot(front_torques.normal, bike.side_axis);
    const float pitch_by_rear_normal = RR_vec3Dot(rear_normal_torque, bike.side_axis) + RR_vec3Dot(rear_friction_torque, bike.side_axis);
    const float pitch_by_front_forward = RR_vec3Dot(front_torques.forward, bike.side_axis);
    const float pitch_rhs = -RR_vec3Dot(body.torque, bike.side_axis) + RR_vec3Dot(rear_spring_torque, bike.side_axis) +
                            RR_vec3Dot(front_spring_torque, bike.side_axis);

    float yaw_rate_sq = RR_vec3Dot(body.ang_vel, bike.normal_axis);
    yaw_rate_sq *= yaw_rate_sq;
    const float forward_by_rear_normal = RR_vec3Dot(rear_friction, bike.forward_axis);
    float forward_rhs = -RR_vec3Dot(body.force, bike.forward_axis) + body.params.mass * 0.5f * bike.params.wheelbase * yaw_rate_sq;
    if (ride.has(OriginalBug::LEANING_BURNOUT_PUSH)) {
        // ORIGINAL BUG, kept: these are torques in a sum of forces.
        forward_rhs = forward_rhs + RR_vec3Dot(rear_spring_torque, bike.forward_axis) + RR_vec3Dot(front_spring_torque, bike.forward_axis);
    } else {
        // What they do at the front wheel, as in a stoppie.
        const Vec3f spring_torque = RR_vec3Add(rear_spring_torque, front_spring_torque);
        forward_rhs += massPerInertia(body, spring_torque) * RR_vec3Dot(RR_vec3Cross(spring_torque, front.arm_next), bike.forward_axis);
    }

    const float mass_per_inertia = body.params.mass * body.params.inv_inertia.z;
    const float front_arm_side = RR_vec3Dot(front.arm_next, bike.side_axis);
    const float front_arm_forward = RR_vec3Dot(front.arm_next, bike.forward_axis);
    const float side_by_rear_normal = RR_vec3Dot(rear_friction, bike.side_axis) * REAR_SIDE_SCALE +
                                      mass_per_inertia * RR_vec3Dot(RR_vec3Cross(rear_friction_torque, front.arm_next), bike.side_axis);
    const float side_by_front_side = mass_per_inertia * (RR_vec3Dot(front.arm_next, front.arm_next) - front_arm_side * front_arm_side) + 1;
    // ORIGINAL BUG, kept: the sign. In a wheelie and a stoppie such terms are negative.
    const float side_sign = ride.has(OriginalBug::LEANING_BURNOUT_SIDE_SIGN) ? 1.0f : -1.0f;
    const float side_by_front_forward = side_sign * mass_per_inertia * front_arm_side * front_arm_forward;
    const float side_rhs = -RR_vec3Dot(body.force, bike.side_axis) -
                           mass_per_inertia * RR_vec3Dot(RR_vec3Cross(body.torque, front.arm_next), bike.side_axis);
    const float det = pitch_by_front_forward * forward_by_rear_normal + pitch_by_front_normal - pitch_by_rear_normal;
    if (det == 0) {
        shareLoadEvenly(bike, normal_rhs);
        return;
    }
    const float inv_det = 1 / det;
    front.force.z = (normal_rhs * pitch_by_front_forward * forward_by_rear_normal - pitch_by_front_forward * forward_rhs + pitch_rhs -
                     normal_rhs * pitch_by_rear_normal) * inv_det;
    rear.force.z = (pitch_by_front_normal * normal_rhs - pitch_rhs + pitch_by_front_forward * forward_rhs) * inv_det;
    // ORIGINAL BUG, kept: the term is the same as the one subtracted right after it, so both are gone.
    const float missing_term = ride.has(OriginalBug::BURNOUT_SIDE_FORCE) ? pitch_by_front_forward * forward_rhs * side_by_rear_normal
                                                                         : forward_rhs * pitch_by_rear_normal * side_by_front_forward;
    front.force.y = (pitch_by_front_normal * normal_rhs * forward_by_rear_normal * side_by_front_forward -
                     pitch_by_front_normal * normal_rhs * side_by_rear_normal -
                     pitch_rhs * forward_by_rear_normal * side_by_front_forward +
                     pitch_rhs * side_by_rear_normal +
                     missing_term -
                     pitch_by_front_forward * forward_rhs * side_by_rear_normal -
                     forward_rhs * pitch_by_front_normal * side_by_front_forward -
                     side_rhs * pitch_by_rear_normal +
                     side_rhs * pitch_by_front_forward * forward_by_rear_normal +
                     side_rhs * pitch_by_front_normal) / side_by_front_side * inv_det;
    front.force.x = (pitch_rhs * forward_by_rear_normal - forward_rhs * pitch_by_rear_normal + forward_rhs * pitch_by_front_normal -
                     pitch_by_front_normal * normal_rhs * forward_by_rear_normal) * inv_det;
    front.force.x += front.force.z * RR_vec3Dot(front_friction, bike.forward_axis);
    front.force.y += front.force.z * RR_vec3Dot(front_friction, bike.side_axis);
    if (bike.brake_timer == 0) {
        front.force.x = 0;
        front.new_state = WheelState::ROLLING;
    }
    limitLoads(ride, bike);
    rear.force.x += rear.force.z * RR_vec3Dot(rear_friction, bike.forward_axis);
    rear.force.y += rear.force.z * REAR_SIDE_SCALE * RR_vec3Dot(rear_friction, bike.side_axis);
}

void RR_bikeForces(Ride& ride, Bike& bike) {
    Body& body = bike.body;
    BikeWheel& front = bike.wheel[WheelPlace::FRONT];
    BikeWheel& rear = bike.wheel[WheelPlace::REAR];
    bike.wheel_force = {};
    addGravityAndDrag(ride, bike);
    if (bike.state == BikeState::WHEELIE || bike.state == BikeState::RIDING) {
        addWheelieSpring(bike);
    }
    const bool can_tip_over = bike.state == BikeState::STOPPIE || bike.state == BikeState::RIDING;
    if (can_tip_over && body.euler_next.y > bike.params.stoppie_angle) {
        addPitchSpring(bike, bike.params.stoppie_spring, RR_angleDiff(body.euler_next.y, bike.params.stoppie_angle));
    }
    addContactForces(ride, bike);

    // What the tires hold of them goes to the body.
    RR_bikeWheelUpdateGrip(ride, bike, front);
    RR_bikeWheelUpdateGrip(ride, bike, rear);
    if (0 < bike.wheelie_timer && front.force.z < 0) {
        front.force = {};
    }
    RR_bikeWheelAddForce(bike, front);
    RR_bikeWheelAddForce(bike, rear);
    const bool is_riding = bike.state == BikeState::RIDING;
    const float roll_torque = RR_vec3Dot(body.torque, bike.forward_axis);
    RR_bikeWheelAddTorque(bike, front);
    RR_bikeWheelAddTorque(bike, rear);
    if (is_riding) {
        // The wheels don't tip it over.
        body.torque = RR_vec3Add(RR_vec3Reject(body.torque, bike.forward_axis), RR_vec3Scale(bike.forward_axis, roll_torque));
    }
    if (!ride.has(OriginalBug::NO_BURNOUT_FROM_STANDING) && bike.state == BikeState::STOPPED && rear.new_state == WheelState::SLIDING) {
        rear.state = WheelState::SLIDING;  // lets the engine spin it up
    }
    RR_bikeWheelSpinUpdate(bike, front, ride.length);
    RR_bikeWheelSpinUpdate(bike, rear, ride.length);
}
