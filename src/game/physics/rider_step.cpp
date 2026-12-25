#include "game/physics/rider_step.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

#include "game/core/numbers.hpp"
#include "game/physics/attack.hpp"
#include "game/physics/bike_contacts.hpp"
#include "game/physics/bike_parts.hpp"
#include "game/physics/forces.hpp"

namespace {

constexpr float RIDER_HEALTH = 1100;
// Where the ground is looked for: below his feet and his head, this far from his middle.
constexpr float END_OFFSET = 0.6f;
constexpr float END_RADIUS = 0.3f;

constexpr RiderEnd ENDS[] = {RiderEnd::FEET, RiderEnd::HEAD};

float endOffset(RiderEnd end) { return end == RiderEnd::FEET ? -END_OFFSET : END_OFFSET; }

// Looks for the ground below one end of a rider who is at `pos`. False if there is none.
bool findGround(const Ride& ride, RiderBody& rider, RiderEnd end, const Vec3f& place) {
    GroundPoint& obj = rider.obj[end];
    obj.x = place.x * METRES_TO_GROUND;
    obj.y = place.y * METRES_TO_GROUND;
    obj.z = (place.z + rider.body.params.max_radius) * METRES_TO_GROUND;
    return RR_objUpdateGround(ride.ground, obj);
}

// Without ground, height 0 counts as the ground.
float depthAt(const GroundPoint& obj, bool found, const Vec3f& place) {
    return depthBelow(found ? obj.z * GROUND_TO_METRES : 0, place, END_RADIUS);
}

// From his middle to the ground below one end.
Vec3f groundArm(const RiderBody& rider, RiderEnd end) {
    const GroundPoint& obj = rider.obj[end];
    const Vec3f& pos = rider.body.pos_next;
    return {obj.x * GROUND_TO_METRES - pos.x, obj.y * GROUND_TO_METRES - pos.y, obj.z * GROUND_TO_METRES - pos.z};
}

float bodyFriction(const Ride& ride, const Body& body) { return ride.tuning().friction[body.params.friction_kind].slide; }

float frictionAt(const Ride& ride, const RiderBody& rider, RiderEnd end) {
    return ride.ground.surfaces[rider.obj[end].now.surface].friction.slide * bodyFriction(ride, rider.body);
}

// For the friction of the weight that lies on one end.
float loadFriction(const Ride& ride, const RiderBody& rider, RiderEnd end) {
    if (ride.has(OriginalBug::RIDERS_SLIDE_AS_ON_ROAD)) {
        // ORIGINAL BUG, kept: without the surface's part. Too much on dirt and grass, too little in water.
        return bodyFriction(ride, rider.body);
    }
    return frictionAt(ride, rider, end);
}

// The spring that brings an end to the ground's height, with its friction.
void addEndSpring(const Ride& ride, RiderBody& rider, RiderEnd end) {
    if (!(rider.depth[end] > GROUND_DEPTH_AIR)) {
        return;
    }
    Body& body = rider.body;
    const Vec3f arm = groundArm(rider, end);
    const Vec3f& normal = rider.obj[end].now.normal;
    const float spring = RR_groundSpringForce(ride, rider.depth[end], normal, body.params.mass);
    addForceAt(body, arm, RR_vec3Scale(normal, spring));
    if (spring > 0) {
        addForceAt(body, arm, RR_vec3Scale(slideDirection(body, arm, normal), -(frictionAt(ride, rider, end) * spring)));
    }
}

void slowDown(Body& body, float part) {
    body.ang_vel = RR_vec3Scale(body.ang_vel, part);
    body.ang_mom = RR_vec3Scale(body.ang_mom, part);
}

// --- RR_riderUpdate ---

// He flies off if the bike's speed has changed too much under him. Up and down it counts for half.
void checkThrownOff(const Ride& ride, Rider& rider) {
    constexpr float FRAMES_PER_SECOND = 60;  // of the screen; the original counts in them
    constexpr float MAX_CHANGE = 20;         // metres a second, for each of them
    Bike& bike = rider.machine;
    RiderBody& self = rider.body;
    Vec3f change = RR_vec3Sub(bike.body.vel, self.body.vel_next);
    const Vec3f up = RR_vec3Scale(bike.body.axes.z, RR_vec3Dot(change, bike.body.axes.z) * 0.5f);
    change = RR_vec3Sub(change, up);
    if (!(RR_vec3Normalize(change) >= ride.length.seconds * FRAMES_PER_SECOND * MAX_CHANGE)) {
        return;
    }
    self.launch_me = true;
    self.body.impulse = RR_vec3Add(self.body.impulse, RR_vec3Scale(change, self.body.params.mass * 0.5f * 20));
    if (!bike.blame.racer) {
        bike.blame.racer = self.racer;
        bike.blame.chain = 0;
    }
}

void runDazeTimers(RiderBody& self) {
    if (self.blind_time > 0 && self.daze_timer > self.blind_time) {
        self.blind_time = self.daze_timer = 0;
    } else if (self.stun_time > 0 && self.daze_timer > self.stun_time) {
        self.stun_time = self.daze_timer = 0;
    }
}

void runPowerUp(const Ride& ride, RiderAttack& attack) {
    if (attack.power_up_time > 0) {
        attack.power_up_time -= ride.length.seconds;
        if (attack.power_up_time <= 0) {
            attack.power_up = PowerUp::NONE;
            attack.power_up_time = 0;
        }
    }
}

Vec3f seatOffset(const Bike& bike, const Axes& axes) {
    const float up = 0.5f * bike.params.rider_height;
    const float forward = bike.params.rider_x;
    return {up * axes.z.x + forward * axes.x.x, up * axes.z.y + forward * axes.x.y, up * axes.z.z + forward * axes.x.z};
}

// Where he sits, if the bike is at `pos`. In another order than seatOffset, which rounds differently.
Vec3f seatPlace(const Bike& bike, const Vec3f& pos, const Axes& axes) {
    const float height = bike.params.rider_height;
    const float forward = bike.params.rider_x;
    return {pos.x + 0.5f * (height * axes.z.x) + forward * axes.x.x, pos.y + 0.5f * (height * axes.z.y) + forward * axes.x.y,
            pos.z + 0.5f * (height * axes.z.z) + forward * axes.x.z};
}

void moveWithBike(const Bike& bike, Body& body) {
    const Body& from = bike.body;
    body.quat = from.quat;
    body.euler = from.euler;
    body.axes = from.axes;
    body.euler_next = from.euler_next;
    body.axes_next = from.axes_next;
    body.vel = from.vel;
    body.vel_next = from.vel_next;
    body.ang_vel = from.ang_vel;
    body.ang_vel_next = from.ang_vel_next;
    body.pos = seatPlace(bike, from.pos, from.axes);
    body.pos_next = seatPlace(bike, from.pos_next, from.axes_next);
}

void moveAlone(const Ride& ride, RiderBody& self) {
    constexpr float SLOW = 2;
    Body& body = self.body;
    RR_bodyIntegrateLinear(body, ride.length);
    RR_bodyIntegrateAngular(body, ride.length);
    const bool is_in_air = self.state == RiderState::AIR;
    if (!is_in_air && body.speed < SLOW) {
        body.vel = RR_vec3Scale(body.vel, 0.9f);
        slowDown(body, 0.9f);
    } else {
        body.vel = RR_vec3Scale(body.vel, 0.99f);
    }
    const float spin_left = is_in_air ? 0.99f : 0.98f;
    slowDown(body, spin_left);
    body.ang_vel_next = RR_vec3Scale(body.ang_vel_next, spin_left);
}

// Turns him flat on his back, or on his front.
void turnFlat(RiderBody& self) {
    constexpr float FLAT = 0.985f;
    constexpr float BACK_TORQUE = 72;
    constexpr float FRONT_TORQUE = -64;
    Body& body = self.body;
    const Vec3f& normal = self.obj[RiderEnd::HEAD].now.normal;
    const float up = RR_vec3Dot(normal, body.axes_next.x);
    float torque;
    if (up > 0) {
        torque = (up > 0.9f ? (1 - up) * 10 : 1) * BACK_TORQUE;
    } else if (up < 0) {
        torque = FRONT_TORQUE;
    } else {
        return;
    }
    if (std::abs(up) < FLAT) {
        body.at_rest = false;
    }
    body.torque = RR_vec3Add(body.torque, RR_vec3Scale(RR_vec3Cross(body.axes_next.x, normal), torque));
}

void updateFallPose(Ride& ride, RiderBody& self) {
    constexpr float ROLLING_SPIN = 3.15f;  // radians a second
    Body& body = self.body;
    const bool is_sliding = self.fall_pose == FallPose::SLIDING_1 || self.fall_pose == FallPose::SLIDING_2 || self.fall_pose == FallPose::SLIDING_3;
    if (body.at_rest) {
        if (!self.lying) {
            self.fall_pose = FallPose::AT_REST;
        }
    } else if (body.no_rest || RR_vec3Dot(body.axes_next.x, body.ang_vel_next) > ROLLING_SPIN) {
        self.fall_pose = FallPose::FLYING;
    } else if (!is_sliding) {
        const float roll = std::abs(RR_vec3Dot(body.axes_next.z, body.ang_vel_next));
        const float pitch = std::abs(RR_vec3Dot(body.axes_next.y, body.ang_vel_next));
        if (self.lying || roll < pitch) {
            self.fall_pose = FallPose::SLIDING_3;
            if (!self.lying) {
                self.lying = true;
                RR_riderSpheresLying(body);
            }
        } else {
            self.fall_pose = RR_randI(ride.randomOf(self.racer), 2) == 0 ? FallPose::SLIDING_1 : FallPose::SLIDING_2;
        }
    }
}

void scaleForces(Body& body, float scale) {
    body.force = RR_vec3Scale(body.force, scale);
    body.impulse = RR_vec3Scale(body.impulse, scale);
    body.torque = RR_vec3Scale(body.torque, scale);
    body.ang_impulse = RR_vec3Scale(body.ang_impulse, scale);
}

Vec3f timesEach(const Vec3f& a, const Vec3f& b) { return {a.x * b.x, a.y * b.y, a.z * b.z}; }

Vec3f angularMomentum(const Ride& ride, const Vec3f& ang_vel, const Vec3f& inertia, const Axes& axes) {
    if (ride.has(OriginalBug::FALLING_CHANGES_SPIN)) {
        // ORIGINAL BUG, kept: the inertia is along his own axes, but ang_vel along the world's.
        return timesEach(inertia, ang_vel);
    }
    const Vec3f own = {RR_vec3Dot(ang_vel, axes.x), RR_vec3Dot(ang_vel, axes.y), RR_vec3Dot(ang_vel, axes.z)};
    return RR_vec3Transform(timesEach(inertia, own), axes.x, axes.y, axes.z);
}

}  // namespace

// --- Setting him up ---

// The spheres are his hips and his upper body, placed for the way he sits.
void RR_riderBodyParams(Body& body, SeatKind seat) {
    BodyParams& params = body.params;
    params.mass = 40;
    params.radius = 0.3f;
    params.max_radius = 0.9f;
    params.inertia = {28, 28, 7};
    params.inv_inertia = {0.035714287f, 0.035714287f, 0.14285715f};
    params.friction_kind = FrictionKind::PERSON;
    params.drag_scale = 0.25f;
    params.sphere_count = 2;
    if (seat == SeatKind::SPORT) {
        params.spheres[0] = {{-0.01f, 0, 0}, 0.3f};
        params.spheres[1] = {{0.22f, 0, 0.32f}, 0.25f};
    } else {
        params.spheres[0] = {{-0.06f, 0, 0.08f}, 0.3f};
        params.spheres[1] = {{0.11f, 0, 0.42f}, 0.25f};
    }
}

// Upright at the origin, without any motion, forces or impulses.
void RR_riderBodyReset(Body& body, SeatKind seat) {
    Body fresh;
    fresh.params = body.params;  // the third sphere stays; it doesn't count until he comes off
    fresh.spheres_now = body.spheres_now;
    fresh.spheres_next = body.spheres_next;
    RR_riderBodyParams(fresh, seat);
    body = fresh;
}

void RR_riderReset(RiderBody& rider) {
    rider.state = RiderState::AIR;
    rider.new_state = RiderState::AIR;
    RR_riderBodyReset(rider.body, rider.seat);
    rider.ground_normal = STRAIGHT_UP;
    for (const RiderEnd end : ENDS) {
        rider.depth[end] = 0;
        RR_objInit(rider.obj[end]);
    }
    rider.off_world = false;
    rider.health = rider.max_health;
    rider.nearest = {};
    rider.nearest_distance = std::numeric_limits<float>::max();
    rider.next_nearest = {};
    rider.next_nearest_distance = std::numeric_limits<float>::max();
    resetAttack(rider.attack);
    rider.on_bike = false;
    rider.launch_me = false;
    rider.daze_timer = 0;
    rider.blind_time = 0;
    rider.stun_time = 0;
    rider.fall_pose = FallPose::FLYING;
    rider.lying = false;
    rider.draw_pos = {};
}

void RR_riderInit(RiderBody& rider) {
    rider.max_health = RIDER_HEALTH;
    rider.attack.power_up = PowerUp::NONE;
    rider.attack.power_up_time = 0;
    RR_riderReset(rider);
}

// Wider ones, a little in front of his middle.
void RR_riderSpheresLying(Body& body) {
    body.params.sphere_count = 2;
    for (int i = 0; i < 2; i++) {
        body.params.spheres[i].radius = 0.35f;
        body.params.spheres[i].middle.x = 0.04f;
    }
}

// --- On the ground ---

void RR_riderGroundContacts(Ride& ride, RiderBody& rider) {
    constexpr float BOUNCE = 0.85f;
    constexpr float TURN_LEFT = 0.25f;     // so much of the turn that the ground gives him
    constexpr float HEARD_IMPULSE = 20;
    constexpr float FAR_BELOW = 10;        // one end deeper than this, the other one not even NEAR_BELOW
    constexpr float NEAR_BELOW = 8;
    Body& body = rider.body;
    const auto end_place = [&](RiderEnd end) { return RR_vec3Add(body.pos, RR_vec3Scale(body.axes.z, endOffset(end))); };
    const Vec3f feet = end_place(RiderEnd::FEET);
    const Vec3f head = end_place(RiderEnd::HEAD);
    const bool feet_found = findGround(ride, rider, RiderEnd::FEET, feet);
    const bool head_found = findGround(ride, rider, RiderEnd::HEAD, head);
    rider.off_world = !feet_found && !head_found;
    // If only one end has ground, the other one counts as just touching it.
    float feet_depth = feet_found || rider.off_world ? depthAt(rider.obj[RiderEnd::FEET], feet_found, feet) : 0;
    float head_depth = head_found || rider.off_world ? depthAt(rider.obj[RiderEnd::HEAD], head_found, head) : 0;

    float max_impulse = 0;
    Vec3f max_place;
    const auto push_off = [&](RiderEnd end, const Vec3f& place) {
        const GroundFind& ground = rider.obj[end].now;
        const Vec3f arm = RR_vec3Sub(place, body.pos);
        const float impulse = RR_bodyContactImpulse(body, ground.normal, arm, BOUNCE, false);
        if (max_impulse < impulse) {
            max_impulse = impulse;
            max_place = place;
        }
        const Vec3f push = RR_vec3Scale(ground.normal, impulse);
        body.impulse = RR_vec3AddMaxLength(body.impulse, push);
        body.ang_impulse = RR_vec3AddMaxLength(body.ang_impulse, RR_vec3Scale(RR_vec3Cross(arm, push), TURN_LEFT));
        ride.send({.kind = RideEventKind::RIDER_SPRAY, .rider = rider.racer, .place = place, .velocity = body.vel, .normal = ground.normal,
                   .surface = ground.surface, .strength = impulse});
    };
    if (feet_depth > GROUND_DEPTH_MAX) {
        push_off(RiderEnd::FEET, feet);
    }
    if (head_depth > GROUND_DEPTH_MAX) {
        push_off(RiderEnd::HEAD, head);
        rider.lying = true;
        RR_riderSpheresLying(body);
    }
    if (max_impulse > HEARD_IMPULSE) {
        ride.send({.kind = RideEventKind::RIDER_IMPACT, .rider = rider.racer, .place = max_place, .velocity = body.vel, .strength = max_impulse});
    }

    // That ground is above him: don't lift him onto it.
    if (feet_depth > FAR_BELOW && head_depth < NEAR_BELOW) {
        feet_depth = 0;
    } else if (head_depth > FAR_BELOW && feet_depth < NEAR_BELOW) {
        head_depth = 0;
    }
    float depth = feet_depth > head_depth ? feet_depth : head_depth;
    if (depth < GROUND_DEPTH_AIR) {
        depth = 0;
        rider.new_state = RiderState::AIR;
    } else if (rider.state == RiderState::AIR && depth > 0) {
        rider.new_state = RiderState::GROUND;
    }
    body.pos.z += depth < GROUND_DEPTH_MAX ? depth * 0.5f : depth - GROUND_DEPTH_MAX;
}

void RR_riderGroundHeights(const Ride& ride, RiderBody& rider) {
    constexpr float ABOVE_HIM = 8;  // the ground that one end found, if the other one is less than NEAR in it
    constexpr float NEAR = 2;
    for (const RiderEnd end : ENDS) {
        const Vec3f place = RR_vec3Add(rider.body.pos_next, RR_vec3Scale(rider.body.axes_next.z, endOffset(end)));
        findGround(ride, rider, end, place);
        rider.depth[end] = depthAt(rider.obj[end], true, place);
    }
    rider.ground_normal = rider.obj[RiderEnd::FEET].now.normal;
    float& feet_depth = rider.depth[RiderEnd::FEET];
    float& head_depth = rider.depth[RiderEnd::HEAD];
    if (feet_depth > ABOVE_HIM && head_depth < NEAR) {
        head_depth = feet_depth;
    } else if (head_depth > ABOVE_HIM && feet_depth < NEAR) {
        feet_depth = head_depth;
    } else {
        return;
    }
    for (GroundPoint& obj : rider.obj) {
        RR_objReset(obj);
    }
}

// With at most one end near the ground. At his deeper end comes the force that, with its friction and the
// turning it causes, just cancels what pushes that end down; it never pulls.
void RR_riderGroundForcesOneEnd(const Ride& ride, RiderBody& rider) {
    Body& body = rider.body;
    const RiderEnd end = rider.depth[RiderEnd::FEET] > rider.depth[RiderEnd::HEAD] ? RiderEnd::FEET : RiderEnd::HEAD;
    const Vec3f normal = rider.obj[end].now.normal;
    const Vec3f arm = groundArm(rider, end);
    const float friction = frictionAt(ride, rider, end);
    const Vec3f slide = slideDirection(body, arm, normal);
    const Vec3f torque_x_arm = RR_vec3Cross(body.torque, arm);

    const float mass_per_inertia = body.params.mass * body.params.inv_inertia.y;
    const float arm_sq = mass_per_inertia * RR_vec3Dot(arm, arm);
    const float normal_arm = RR_vec3Dot(normal, arm);
    const float slide_arm = RR_vec3Dot(slide, arm);
    const float down_by_load = normal.z - friction * slide.z + arm_sq * normal.z - mass_per_inertia * normal_arm * arm.z -
                               arm_sq * friction * slide.z + mass_per_inertia * friction * slide_arm * arm.z;
    float load = -body.force.z - mass_per_inertia * torque_x_arm.z;
    if (down_by_load != 0) {
        load /= down_by_load;
    }
    if (load < 0) {
        load = 0;
    }
    addForceAt(body, arm, RR_vec3Scale(normal, load));
    addForceAt(body, arm, RR_vec3Scale(slide, -(loadFriction(ride, rider, end) * load)));
    addEndSpring(ride, rider, RiderEnd::FEET);
    addEndSpring(ride, rider, RiderEnd::HEAD);
}

// With both ends near the ground they share the weight: two equations, for the sum of the loads and for the
// torque with which they pitch him.
void RR_riderGroundForces(const Ride& ride, RiderBody& rider) {
    constexpr float NEAR = -0.15f;
    if (rider.depth[RiderEnd::FEET] < NEAR || rider.depth[RiderEnd::HEAD] < NEAR) {
        RR_riderGroundForcesOneEnd(ride, rider);
        return;
    }
    Body& body = rider.body;
    const Vec3f& feet_normal = rider.obj[RiderEnd::FEET].now.normal;
    const Vec3f& head_normal = rider.obj[RiderEnd::HEAD].now.normal;
    Vec3f up = RR_vec3Add(feet_normal, head_normal);
    RR_vec3Normalize(up);
    const Vec3f side = RR_vec3Cross(up, body.axes_next.z);
    // For the head the original takes the normal at the feet too. Nobody can notice: they are 1.2 metres
    // apart, so the slope hardly ever changes between them.
    const Vec3f unit_torque = RR_vec3Cross(body.axes_next.z, feet_normal);
    const float pitch_by_feet = RR_vec3Dot(RR_vec3Scale(unit_torque, END_OFFSET), side);
    const float pitch_by_head = RR_vec3Dot(RR_vec3Scale(unit_torque, -END_OFFSET), side);
    const float total_load = -RR_vec3Dot(body.force, up);
    float pitch_torque = RR_vec3Dot(body.torque, side);
    if (ride.has(OriginalBug::RIDERS_PITCH_HARDER)) {
        // ORIGINAL BUG, kept: the feet are at the lower end of his axis, so unit_torque is the opposite of
        // what a load does. With this sign the loads double the torque instead of cancelling it.
        pitch_torque = -pitch_torque;
    }

    EnumArray<float, RiderEnd, RIDER_END_COUNT> load;
    const float det = pitch_by_head - pitch_by_feet;
    if (det != 0) {
        const float inv_det = 1 / det;
        load[RiderEnd::FEET] = (pitch_by_head * total_load - pitch_torque) * inv_det;
        load[RiderEnd::HEAD] = (pitch_torque - pitch_by_feet * total_load) * inv_det;
    } else {
        load[RiderEnd::FEET] = load[RiderEnd::HEAD] = total_load * 0.5f;
    }
    for (const RiderEnd end : ENDS) {
        if (load[end] < 0) {
            load[end] = 0;
        }
        const Vec3f& normal = rider.obj[end].now.normal;
        const Vec3f arm = groundArm(rider, end);
        addForceAt(body, arm, RR_vec3Scale(normal, load[end]));
        addForceAt(body, arm, RR_vec3Scale(slideDirection(body, arm, normal), -(loadFriction(ride, rider, end) * load[end])));
    }
    addEndSpring(ride, rider, RiderEnd::FEET);
    addEndSpring(ride, rider, RiderEnd::HEAD);
}

void RR_riderGravityDrag(const Ride& ride, RiderBody& rider) {
    if (rider.on_bike) {
        return;
    }
    Body& body = rider.body;
    if (rider.state == RiderState::AIR) {
        body.force.z -= body.params.mass * ride.tuning().air_gravity;
        return;
    }
    body.force.z -= body.params.mass * ride.tuning().gravity;
    addDrag(ride, body, 1);
    RR_riderGroundForces(ride, rider);
}

// --- On the bike ---

void RR_riderImpulsesToBike(const RiderBody& rider, Bike& bike) {
    if (bike.hop_step != 0) {
        return;
    }
    // He sits off the bike's middle, so what pushes him also turns it.
    const Vec3f offset = RR_vec3Sub(rider.body.pos_next, bike.body.pos_next);
    const Vec3f turn = RR_vec3Cross(offset, rider.body.impulse);
    bike.body.impulse = RR_vec3AddMaxLength(rider.body.impulse, bike.body.impulse);
    bike.body.ang_impulse = RR_vec3AddMaxLength(rider.body.ang_impulse, bike.body.ang_impulse);
    bike.body.ang_impulse = RR_vec3AddMaxLength(turn, bike.body.ang_impulse);
}

void RR_riderUpdate(Ride& ride, Rider& rider) {
    constexpr float HEALTH_PER_SECOND = 25;
    Bike& bike = rider.machine;
    RiderBody& self = rider.body;
    Body& body = self.body;
    if (self.on_bike) {
        checkThrownOff(ride, rider);
    }
    if (self.health == 0) {
        self.launch_me = true;
    }
    if (self.on_bike) {
        if (self.launch_me) {
            RR_bikeRiderGetOff(ride, rider);
        } else if (bike.state != BikeState::AIRBORNE && self.stun_time <= 0 && self.blind_time <= 0 && bike.slide_timer <= 0) {
            RR_hitInfoTick(bike.blame, ride.length);
            RR_hitInfoTick(self.blame, ride.length);
        }
    }
    runDazeTimers(self);

    if (self.on_bike && !self.launch_me) {
        moveWithBike(bike, body);
    } else {
        moveAlone(ride, self);
    }
    if (self.health < self.max_health && self.on_bike) {
        self.health += ride.length.seconds * HEALTH_PER_SECOND;
    }
    runPowerUp(ride, self.attack);
    RR_bodyClearImpulses(body);
    if (self.on_bike) {
        self.draw_pos = body.pos;
    } else {
        RR_riderGroundContacts(ride, self);
        self.draw_pos = RR_vec3Add(body.pos, RR_vec3Scale(body.axes.x, 0.24f));
        self.state = self.new_state;
        body.no_rest = self.state == RiderState::AIR;
        if (body.no_rest) {
            body.at_rest = false;
        }
        RR_bodyPredictLinear(body, ride.length);
        RR_bodyPredictAngular(body, ride.length);
    }
    moveWeapon(ride.tuning(), self);
    RR_bodyStepDelta(body);
    RR_bodyClearForces(body);
    RR_riderGroundHeights(ride, self);
    if (!self.on_bike) {
        turnFlat(self);
        updateFallPose(ride, self);
    }
}

// Undoes RR_bikeRiderMergeMass. The forces and impulses that both got in this step are scaled with their
// mass, so that they still do the same.
void RR_bikeRiderSplitMass(const Ride& ride, Rider& rider) {
    Body& self = rider.body.body;
    Body& bike = rider.machine.body;
    float scale = 1 / self.params.mass;
    RR_riderBodyParams(self, rider.body.seat);
    scale *= self.params.mass;
    // Three spheres now, over his whole length.
    self.params.sphere_count = 3;
    self.params.spheres = {Sphere{{0, 0, 0}, 0.32f}, Sphere{{0, 0, 0.6f}, 0.3f}, Sphere{{0, 0, -0.6f}, 0.28f}};
    scaleForces(self, scale);

    scale = 1 / bike.params.mass;
    RR_bodyLoadParams(bike, ride.world.content.bikes.find(rider.bike)->tuning.body);
    scale *= bike.params.mass;
    scaleForces(bike, scale);
}

// He flies on with the bike's speed, that of its spin at his seat, and the impulses he got.
void RR_bikeRiderGetOff(Ride& ride, Rider& rider) {
    constexpr float BIKE_DAMAGE = 19;
    Bike& bike = rider.machine;
    RiderBody& self = rider.body;
    Body& body = self.body;
    RR_bikeRiderSplitMass(ride, rider);
    bike.health -= BIKE_DAMAGE;
    body.vel = RR_vec3Add(body.vel, RR_vec3Cross(bike.body.ang_vel, seatOffset(bike, bike.body.axes)));
    body.vel.x += body.impulse.x / body.params.mass;
    body.vel.y += body.impulse.y / body.params.mass;
    body.vel.z += body.impulse.z / body.params.mass;
    body.vel_next = body.vel;
    body.ang_vel_next = bike.body.ang_vel;
    body.ang_mom = RR_vec3Add(body.ang_impulse, angularMomentum(ride, bike.body.ang_vel, body.params.inertia, bike.body.axes));
    // Not the spin, as it should be ang_mom times that. Nobody can notice: RR_bodyIntegrateAngular, which
    // comes next, works it out again.
    body.ang_vel = timesEach(bike.body.ang_vel, body.params.inv_inertia);
    body.quat = bike.body.quat;
    body.quat_next = bike.body.quat_next;
    bike.tumbling = true;
    bike.rider_on = false;
    self.on_bike = false;
    RR_bodyClearForces(body);
    RR_bodyClearImpulses(body);
    stopAttack(self.attack, false);
    self.attack.anim_time = 0;
    self.state = RiderState::AIR;
    self.new_state = RiderState::AIR;
    body.at_rest = false;
    body.no_rest = true;
    self.health = 0;
    if (rider.control == RiderControl::PLAYER) {
        // The original picks one of three cameras for the fall. Ours is up to whoever draws; but the number
        // comes from the race's row, so it has to be taken.
        RR_randI(ride.randomOf(self.racer), 350);
    }
    ride.send({.kind = RideEventKind::RIDER_THROWN_OFF, .rider = self.racer, .other = bike.blame.racer, .place = body.pos, .velocity = body.vel});
}

void RR_bikeRiderMergeMass(Bike& bike, RiderBody& rider) {
    BodyParams& both = bike.body.params;
    const float total_mass = both.mass + rider.body.params.mass;
    const float ratio = total_mass / both.mass;
    both.mass = total_mass;
    both.inertia = RR_vec3Scale(both.inertia, ratio);
    both.inv_inertia = RR_vec3Scale(both.inv_inertia, 1 / ratio);
    // The same for him, as he moves like the bike while he sits on it.
    rider.body.params.mass = both.mass;
    rider.body.params.inertia = both.inertia;
    rider.body.params.inv_inertia = both.inv_inertia;
}

void RR_bikeRiderGetOn(Ride& ride, Rider& rider) {
    RiderBody& self = rider.body;
    rider.machine.rider_on = true;
    self.on_bike = true;
    self.launch_me = false;
    RR_hitInfoClear(self.blame);
    RR_bikeRiderMergeMass(rider.machine, self);
    self.body.vel_next = rider.machine.body.vel;  // or RR_riderUpdate would throw him off at once
    RR_riderUpdate(ride, rider);
}
