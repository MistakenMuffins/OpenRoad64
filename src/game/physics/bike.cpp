#include "game/physics/bike.hpp"

#include <cmath>

#include "game/cars/car_body.hpp"
#include "game/core/angles.hpp"
#include "game/core/numbers.hpp"
#include "game/physics/bike_parts.hpp"
#include "game/physics/ride.hpp"
#include "game/race/rules.hpp"

namespace {

constexpr float DEPTH_WRONG = 10;  // deeper than this can't be: something went wrong

// --- RR_bikeUpdateAxes ---

Vec3f pointVelocity(const Vec3f& body_vel, const Vec3f& ang_vel, const Vec3f& arm) {
    return RR_vec3Add(RR_vec3Cross(ang_vel, arm), body_vel);
}

// Works out a wheel's sideways axis on the ground it stands on.
void RR_bikeWheelUpdateSideAxis(const Bike& bike, BikeWheel& wheel) {
    wheel.side_axis = RR_vec3Cross(wheel.normal_axis, bike.forward_axis);
    RR_vec3Normalize(wheel.side_axis);
}

// They come from the heading, the ground's pitch, and its sideways tilt under the wheels.
void updateGroundAxes(Bike& bike) {
    const float cos_pitch = consoleCos(bike.terrain_pitch);
    const float sin_pitch = consoleSin(bike.terrain_pitch);
    const float cos_yaw = consoleCos(bike.body.euler_next.z);
    const float sin_yaw = consoleSin(bike.body.euler_next.z);
    bike.forward_axis = {cos_yaw * cos_pitch, sin_yaw * cos_pitch, -sin_pitch};
    bike.level_side = {-(sin_yaw * cos_pitch), cos_yaw * cos_pitch, 0};
    RR_vec3Normalize(bike.level_side);

    BikeWheel& front = bike.wheel[WheelPlace::FRONT];
    BikeWheel& rear = bike.wheel[WheelPlace::REAR];
    Vec3f up = RR_vec3Add(front.normal_axis, rear.normal_axis);
    RR_vec3Normalize(up);
    bike.bank_angle = -RR_angleWrap(RR_atan2Fast(RR_vec3Dot(up, bike.level_side), up.z));
    bike.cos_bank_angle = consoleCos(bike.bank_angle);
    bike.sin_bank_angle = consoleSin(bike.bank_angle);
    bike.normal_axis = {cos_yaw * sin_pitch * bike.cos_bank_angle + bike.sin_bank_angle * sin_yaw,
                        sin_yaw * sin_pitch * bike.cos_bank_angle - bike.sin_bank_angle * cos_yaw, cos_pitch * bike.cos_bank_angle};
    bike.side_axis = RR_vec3Cross(bike.normal_axis, bike.forward_axis);
    for (BikeWheel& wheel : bike.wheel) {
        wheel.normal_axis = bike.normal_axis;
        RR_bikeWheelUpdateSideAxis(bike, wheel);
    }
}

// Place and speed of a wheel, `along` the bike and `down` from its middle, now and in the next step.
void updateWheel(const Body& body, BikeWheel& wheel, float along, float down) {
    wheel.arm = partArm(body.axes, along, -down);
    wheel.arm_next = partArm(body.axes_next, along, -down);
    wheel.pos = RR_vec3Add(body.pos, wheel.arm);
    wheel.pos_next = RR_vec3Add(body.pos_next, wheel.arm_next);
    wheel.vel = pointVelocity(body.vel, body.ang_vel, wheel.arm);
    wheel.vel_next = pointVelocity(body.vel_next, body.ang_vel_next, wheel.arm_next);
    wheel.speed_next = RR_vec3Length(wheel.vel_next);
}

// The angle between where the bike goes over the ground and where it points.
void updateSlipAngle(Bike& bike) {
    constexpr float SLOWEST = 2;
    const Body& body = bike.body;
    bike.sin_slip_angle = 0;
    bike.cos_slip_angle = 1;
    if (!(SLOWEST < body.speed_next)) {
        return;
    }
    // Rolling over moves the wheels sideways too.
    const float roll_speed = RR_vec3Dot(body.ang_vel_next, body.axes.x) * bike.params.cg_height;
    const Vec3f contact_vel = RR_vec3Add(body.vel_next, RR_vec3Scale(body.axes.y, roll_speed));
    const float side_speed = RR_vec3Dot(contact_vel, bike.side_axis);
    const float forward_speed = RR_vec3Dot(contact_vel, bike.forward_axis);
    const float ground_speed = std::sqrt(forward_speed * forward_speed + side_speed * side_speed);
    if (ground_speed != 0) {
        bike.sin_slip_angle = side_speed / ground_speed;
        bike.cos_slip_angle = forward_speed / ground_speed;
    }
}

// --- RR_bikeFindGround ---

// The search for the ground below a point of the bike starts at the top of the body.
void startSearch(Bike& bike, BikePoint point, const Vec3f& place) {
    GroundPoint& obj = bike.obj[point];
    obj.x = place.x * METRES_TO_GROUND;
    obj.y = place.y * METRES_TO_GROUND;
    obj.z = (bike.body.pos_next.z + bike.body.params.max_radius) * METRES_TO_GROUND;
}

// Without `wanted` it only notes the place, and there is no ground.
bool searchBelow(const Ride& ride, Bike& bike, BikePoint point, const Vec3f& place, bool wanted, bool reset) {
    GroundPoint& obj = bike.obj[point];
    startSearch(bike, point, place);
    return wanted && RR_objUpdateGroundReset(ride.ground, obj, reset);
}

// Without any ground, height 0 counts as the ground.
void putWheelOnNothing(Bike& bike, WheelPlace place, BikePoint point) {
    BikeWheel& wheel = bike.wheel[place];
    wheel.normal_axis = STRAIGHT_UP;
    bike.depth[point] = depthBelow(0, wheel.pos_next, wheel.hit_radius);
}

// The ground's normal and depth for a wheel. False if there is no ground.
bool findWheelGround(const Ride& ride, Bike& bike, WheelPlace place, BikePoint point, bool wanted, bool reset) {
    BikeWheel& wheel = bike.wheel[place];
    if (!searchBelow(ride, bike, point, wheel.pos_next, wanted, reset)) {
        return false;
    }
    const GroundPoint& obj = bike.obj[point];
    float ground_z = obj.z * GROUND_TO_METRES;
    ground_z -= waterSink(bike);
    bike.depth[point] = depthBelow(ground_z, wheel.pos_next, wheel.hit_radius);
    wheel.normal_axis = obj.now.normal;
    return true;
}

// On a vehicle or a wall, its top is the ground.
void standWheelOnTop(const Ride& ride, Bike& bike, WheelPlace place, BikePoint point) {
    if (const std::optional<float> top = topBelow(ride, bike, point, StepEnd::NEXT)) {
        BikeWheel& wheel = bike.wheel[place];
        wheel.normal_axis = STRAIGHT_UP;
        bike.depth[point] = depthBelow(*top, wheel.pos_next, wheel.hit_radius);
    }
}

// The same for the front or rear end. Its depth is worked out in another order than a wheel's, which
// rounds differently.
bool findEndGround(const Ride& ride, Bike& bike, BikePoint point, const Vec3f& pos, float radius, bool wanted, bool reset) {
    if (!searchBelow(ride, bike, point, pos, wanted, reset)) {
        return false;
    }
    bike.depth[point] = depthBelow(bike.obj[point].z * GROUND_TO_METRES, pos, radius);
    bike.depth[point] -= waterSink(bike);
    return true;
}

// --- RR_bikeReset ---

// The original's tables have weaker engines, brakes and springs, and lighter bodies, than it uses.
constexpr float TORQUE_SCALE = 1.8f;
constexpr Vec3f INERTIA_SCALE = {1.4f, 1.4f, 1.26f};

// Stops it: no spin, forces or impulses, all angles 0. Its place and speed stay; RR_bikePlace sets them.
void RR_bodyReset(Body& body, const BodyParams& params) {
    RR_bodyLoadParams(body, params);
    body.accel = {};
    body.ang_vel_next = {};
    body.euler = {};
    body.euler_next = {};
    body.ang_vel = {};
    body.ang_mom = {};
    RR_bodyClearForces(body);
    RR_bodyClearImpulses(body);
    body.spheres_ready = false;
    body.at_rest = false;
    body.no_rest = false;
}

// Rolling, but not turning yet. All bikes have the same wheels.
BikeWheel RR_bikeWheelReset(const Ride& ride, const BikeWheel& before, bool is_front) {
    const LevelTuning& level = ride.level();
    const Friction& tire = ride.tuning().friction[level.tire];
    BikeWheel wheel;
    wheel.is_front = is_front;
    wheel.radius = is_front ? 0.28f : 0.31f;
    wheel.hit_radius = 0.1f;
    wheel.moment = is_front ? 0.784f : 1.1532f;
    wheel.normal_axis = STRAIGHT_UP;
    wheel.max_sin_slip_angle = consoleSin((level.extra_slip_angle + 45) * DEGREES_TO_RADIANS);
    wheel.slide_friction = tire.slide;
    wheel.grip_friction = tire.grip;
    wheel.slide_side_drag = 1200;
    wheel.grip_side_drag = 2400;
    // These two stay as they were; the next step sets them.
    wheel.prev_pos = before.prev_pos;
    wheel.side_axis = before.side_axis;
    return wheel;
}

BikeParams scaledParams(const BikeParams& params) {
    BikeParams scaled = params;
    scaled.max_torque *= TORQUE_SCALE;
    scaled.idle_torque *= TORQUE_SCALE;
    scaled.redline_torque *= TORQUE_SCALE;
    scaled.max_braking_torque *= TORQUE_SCALE;
    scaled.wheelie_spring *= TORQUE_SCALE;
    scaled.stoppie_spring *= TORQUE_SCALE;
    return scaled;
}

// How far an end of the bike is from its middle.
float reachOf(float wheelbase, float height) {
    return std::sqrt(wheelbase * 0.25f * wheelbase + height * height);
}

float rpmInGear(const Bike& bike) {
    return bike.params.reduction * bike.params.gear_ratio[bike.gear] * bike.wheel[WheelPlace::REAR].omega * RADIANS_TO_RPM;
}

}  // namespace

void RR_bodyLoadParams(Body& body, const BodyParams& params) {
    body.params = params;
    Vec3f& inertia = body.params.inertia;
    inertia.x *= INERTIA_SCALE.x;
    inertia.y *= INERTIA_SCALE.y;
    inertia.z *= INERTIA_SCALE.z;
    body.params.inv_inertia = {1 / inertia.x, 1 / inertia.y, 1 / inertia.z};
}

void RR_bikeUpdateAxes(Bike& bike) {
    const Body& body = bike.body;
    const float half_length = bike.params.wheelbase * 0.5f;
    const float cg_height = bike.params.cg_height;
    BikeWheel& front = bike.wheel[WheelPlace::FRONT];
    BikeWheel& rear = bike.wheel[WheelPlace::REAR];
    updateGroundAxes(bike);

    updateWheel(body, front, half_length, cg_height);
    bike.front_arm = partArm(body.axes_next, half_length, bike.params.nose_height);
    bike.front_pos = RR_vec3Add(body.pos_next, bike.front_arm);
    bike.rear_arm = partArm(body.axes_next, -half_length, bike.params.tail_height);
    bike.rear_pos = RR_vec3Add(body.pos_next, bike.rear_arm);

    bike.draw_rear_pos = RR_vec3Add(body.pos, partArm(body.axes, -half_length, -cg_height));
    bike.draw_rear_pos.z -= rear.hit_radius;
    bike.rear_dx = 0;
    bike.rear_dz = cg_height;
    if (bike.state == BikeState::WHEELIE) {
        // The tire touches the ground further back.
        const float angle = RR_angleDiff(bike.terrain_pitch, body.euler.y);
        bike.rear_dx = cg_height * consoleSin(angle);
        bike.rear_dz = cg_height * consoleCos(angle);
    }
    updateWheel(body, rear, -half_length - bike.rear_dx, bike.rear_dz);
    updateSlipAngle(bike);
}

// From the front to the rear, each point starts its search with what the one before has found. Once one of
// them has no ground, the others behind it have none either.
std::optional<float> topBelow(const Ride& ride, const Bike& bike, BikePoint point, StepEnd when) {
    if (const Vehicle* const vehicle = ride.world.vehicles.find(bike.vehicle_under[point])) {
        return (when == StepEnd::NOW ? vehicle->body.pos.z : vehicle->body.pos_next.z) + topOf(*vehicle);
    }
    return bike.on_top[point] ? std::optional(bike.top[point]) : std::nullopt;
}

void RR_bikeFindGround(const Ride& ride, Bike& bike) {
    const Body& body = bike.body;
    BikeWheel& front = bike.wheel[WheelPlace::FRONT];
    BikeWheel& rear = bike.wheel[WheelPlace::REAR];
    BikePointArray<GroundPoint>& obj = bike.obj;
    BikePointArray<float>& depth = bike.depth;
    const bool reset = front.state == WheelState::AIR || rear.state == WheelState::AIR;
    bool found = !bike.off_world;

    if (findWheelGround(ride, bike, WheelPlace::FRONT, BikePoint::FRONT_WHEEL, found, reset)) {
        RR_objCopy(obj[BikePoint::FRONT_WHEEL], obj[BikePoint::FRONT_END]);
        RR_objCopy(obj[BikePoint::FRONT_WHEEL], obj[BikePoint::BODY]);
    } else {
        found = false;
        putWheelOnNothing(bike, WheelPlace::FRONT, BikePoint::FRONT_WHEEL);
        RR_objReset(obj[BikePoint::FRONT_END]);
        RR_objReset(obj[BikePoint::BODY]);
    }
    standWheelOnTop(ride, bike, WheelPlace::FRONT, BikePoint::FRONT_WHEEL);

    const auto find_end = [&](BikePoint end, BikePoint next, const Vec3f& pos, float radius, bool points_down) {
        if (!points_down) {
            depth[end] = GROUND_DEPTH_NONE;
            RR_objInit(obj[end]);
        } else if (findEndGround(ride, bike, end, pos, radius, found, reset)) {
            RR_objCopy(obj[end], obj[next]);
        } else {
            found = false;
            depth[end] = depthBelow(0, pos, radius);
            obj[end].now.normal = STRAIGHT_UP;
        }
        if (const std::optional<float> top = topBelow(ride, bike, end, StepEnd::NEXT)) {
            depth[end] = depthBelow(*top, pos, radius);
        }
    };
    const bool front_points_down = pointsDown(front.normal_axis, bike.front_arm, bike.front_reach);
    find_end(BikePoint::FRONT_END, BikePoint::BODY, bike.front_pos, bike.params.nose_radius, front_points_down);

    if (searchBelow(ride, bike, BikePoint::BODY, body.pos_next, found, reset)) {
        float ground_z = obj[BikePoint::BODY].z * GROUND_TO_METRES;
        ground_z -= waterSink(bike);
        depth[BikePoint::BODY] = depthBelow(ground_z, body.pos_next, body.params.radius);
        bike.normal_axis = obj[BikePoint::BODY].now.normal;
        RR_objCopy(obj[BikePoint::BODY], obj[BikePoint::REAR_END]);
        RR_objCopy(obj[BikePoint::BODY], obj[BikePoint::REAR_WHEEL]);
    } else {
        found = false;
        depth[BikePoint::BODY] = depthBelow(0, body.pos_next, body.params.radius);
        bike.normal_axis = STRAIGHT_UP;
        putWheelOnNothing(bike, WheelPlace::FRONT, BikePoint::FRONT_WHEEL);
        RR_objReset(obj[BikePoint::REAR_END]);
        RR_objReset(obj[BikePoint::REAR_WHEEL]);
    }
    if (const std::optional<float> top = topBelow(ride, bike, BikePoint::BODY, StepEnd::NEXT)) {
        bike.normal_axis = STRAIGHT_UP;
        depth[BikePoint::BODY] = depthBelow(*top, body.pos_next, body.params.radius);
    }

    startSearch(bike, BikePoint::REAR_END, bike.rear_pos);
    bool rear_points_down;
    if (ride.has(OriginalBug::REAR_GROUND_TEST)) {
        // ORIGINAL BUG, kept: the front end's test again. When the front end points up and the rear one
        // down, nobody looks for the ground below the rear end, and it isn't pushed out.
        rear_points_down = pointsDown(front.normal_axis, bike.front_arm, bike.front_reach);
    } else {
        rear_points_down = pointsDown(bike.normal_axis, bike.rear_arm, bike.rear_reach);
    }
    find_end(BikePoint::REAR_END, BikePoint::REAR_WHEEL, bike.rear_pos, bike.params.tail_radius, rear_points_down);

    if (!findWheelGround(ride, bike, WheelPlace::REAR, BikePoint::REAR_WHEEL, found, reset)) {
        putWheelOnNothing(bike, WheelPlace::REAR, BikePoint::REAR_WHEEL);
        putWheelOnNothing(bike, WheelPlace::FRONT, BikePoint::FRONT_WHEEL);
    }
    standWheelOnTop(ride, bike, WheelPlace::REAR, BikePoint::REAR_WHEEL);

    for (const BikePoint point : {BikePoint::FRONT_WHEEL, BikePoint::REAR_WHEEL, BikePoint::BODY, BikePoint::FRONT_END, BikePoint::REAR_END}) {
        if (DEPTH_WRONG < depth[point]) {
            depth[point] = 0;
            obj[point].now.triangle = {};
            obj[point].before.triangle = {};
        }
        if (bike.hop_step != 0 && depth[point] < 0) {
            depth[point] = 0;
        }
    }
}

void RR_bikeReset(const Ride& ride, Bike& bike, const BikeKind& kind) {
    // What isn't set here starts anew, as it does in a fresh Bike.
    Bike fresh;
    fresh.params = scaledParams(kind.tuning.bike);
    if (!ride.has(OriginalBug::LONG_SLIDE_AFTER_RESET)) {
        fresh.params.max_slide_time *= ride.level().slide_time_scale;
    }
    // Else ORIGINAL BUG, kept: only RR_bikeInit scales max_slide_time, so a bike that was put back on the
    // road can slide twice as long before its tires lose their hold.
    fresh.forward_axis = {1, 0, 0};
    fresh.normal_axis = STRAIGHT_UP;
    fresh.side_axis = {0, 1, 0};
    fresh.level_side = {0, 1, 0};
    fresh.body = bike.body;
    RR_bodyReset(fresh.body, kind.tuning.body);
    BikeWheel& front = fresh.wheel[WheelPlace::FRONT];
    BikeWheel& rear = fresh.wheel[WheelPlace::REAR];
    front = RR_bikeWheelReset(ride, bike.wheel[WheelPlace::FRONT], true);
    rear = RR_bikeWheelReset(ride, bike.wheel[WheelPlace::REAR], false);
    for (BikeWheel* const wheel : {&front, &rear}) {
        wheel->slide_friction *= bike.values.grip;
        wheel->grip_friction *= bike.values.grip;
    }
    fresh.grip = front.grip_friction < rear.grip_friction ? front.grip_friction : rear.grip_friction;
    fresh.rear_dz = fresh.params.cg_height;
    fresh.front_reach = reachOf(fresh.params.wheelbase, fresh.params.nose_height);
    fresh.rear_reach = reachOf(fresh.params.wheelbase, fresh.params.tail_height);
    for (const BikePoint point : {BikePoint::FRONT_WHEEL, BikePoint::REAR_WHEEL, BikePoint::BODY, BikePoint::FRONT_END, BikePoint::REAR_END}) {
        fresh.obj[point] = bike.obj[point];
        RR_objInit(fresh.obj[point]);
    }

    // What lasts for the whole race.
    fresh.racer = bike.racer;
    fresh.values = bike.values;
    fresh.air_gravity_scale = bike.air_gravity_scale;
    fresh.auto_shift = bike.auto_shift;
    fresh.top = bike.top;
    fresh.odometer = bike.odometer;
    fresh.weapon_count = bike.weapon_count;
    fresh.max_health = bike.max_health;
    fresh.health = modeRules(ride.world).keeps_health ? bike.health : bike.max_health;
    bike = fresh;
}

void RR_bikeInit(const Ride& ride, Bike& bike, const BikeKind& kind, bool is_cop) {
    RR_bikeReset(ride, bike, kind);
    if (ride.has(OriginalBug::LONG_SLIDE_AFTER_RESET)) {
        bike.params.max_slide_time *= ride.level().slide_time_scale;
    }
    bike.auto_shift = true;
    bike.max_health = ride.level().bike_health;
    bike.max_health += kind.tuning.extra_health;
    if (modeRules(ride.world).player_is_cop && is_cop) {
        bike.max_health = 1;  // the player is the cop, and one blow does it
    }
    bike.health = bike.max_health;
    bike.odometer = 0;
    bike.weapon_count = {};
    bike.air_gravity_scale = kind.tuning.air_gravity_scale;
}

void RR_bikePlace(const Ride& ride, Bike& bike, const Vec2f& pos, float yaw, float speed, float from_height) {
    Body& body = bike.body;
    BikeWheel& front = bike.wheel[WheelPlace::FRONT];
    BikeWheel& rear = bike.wheel[WheelPlace::REAR];

    // Where the wheels are, seen from above.
    const float cos_yaw = consoleCos(yaw);
    const float sin_yaw = consoleSin(yaw);
    body.pos.x = pos.x;
    body.pos.y = pos.y;
    front.arm = {bike.params.wheelbase * 0.5f, 0, -bike.params.cg_height};
    rear.arm = {-bike.params.wheelbase * 0.5f, 0, -bike.params.cg_height};
    for (BikeWheel& wheel : bike.wheel) {
        wheel.pos.x = body.pos.x + wheel.arm.x * cos_yaw - wheel.arm.y * sin_yaw;
        wheel.pos.y = body.pos.y + wheel.arm.y * cos_yaw + wheel.arm.x * sin_yaw;
    }

    // The ground below them; height 0 if either has none.
    GroundPoint point;
    const auto find_below = [&](const BikeWheel& wheel) {
        point.x = wheel.pos.x * METRES_TO_GROUND;
        point.y = wheel.pos.y * METRES_TO_GROUND;
        point.z = from_height * METRES_TO_GROUND;
        return RR_objUpdateGround(ride.ground, point);
    };
    float front_ground_z = 0;
    float rear_ground_z = 0;
    if (find_below(rear)) {
        rear_ground_z = point.z * GROUND_TO_METRES;
    } else {
        bike.off_world = true;
    }
    if (!bike.off_world && find_below(front)) {
        front_ground_z = point.z * GROUND_TO_METRES;
    } else {
        bike.off_world = true;
        rear_ground_z = 0;
    }
    bike.rear_ground_z = rear_ground_z;
    rear.pos_next.z = rear.pos.z = rear_ground_z + rear.hit_radius;
    front.pos_next.z = front.pos.z = front_ground_z + front.hit_radius;
    body.pos.z = (front_ground_z + rear_ground_z) * 0.5f;
    body.pos.z += bike.params.cg_height;

    // The pitch that puts both wheels on it.
    bike.terrain_pitch = -RR_angleWrap(RR_atan2Fast(front_ground_z - rear_ground_z, bike.params.wheelbase));
    body.quat = RR_quatNormalize(RR_eulerToQuat({0, bike.terrain_pitch, yaw}));
    body.axes = RR_quatToAxes(body.quat);
    body.euler = RR_axesToEuler(body.axes);

    // Its speed, and the wheels turning with it.
    const bool is_moving = 0 < speed;
    body.speed = speed;
    body.vel = {speed * body.axes.x.x, speed * body.axes.x.y, speed * body.axes.x.z};
    body.at_rest = !is_moving;
    body.no_rest = false;
    for (BikeWheel& wheel : bike.wheel) {
        wheel.omega = speed / wheel.radius;
        wheel.state = wheel.new_state = is_moving ? WheelState::ROLLING : WheelState::STOPPED;
    }
    bike.speed_scale = 1;
    bike.gravity_scale = 1;
    bike.state = bike.new_state = is_moving ? BikeState::RIDING : BikeState::STOPPED;

    // The next step starts from the same.
    body.ang_vel = {};
    body.ang_mom = {};
    body.ang_vel_next = {};
    body.vel_next = body.vel;
    body.speed_next = body.speed;
    body.pos_next = body.pos;
    body.euler_next = body.euler;
    body.quat_next = body.quat;
    body.axes_next = body.axes;
    bike.wheel_force = {};
    RR_bikeUpdateAxes(bike);
    RR_bodyClearForces(body);
    RR_bodyClearImpulses(body);

    // The gear for this speed.
    bike.rpm = rpmInGear(bike);
    while (bike.gear < bike.params.max_gear && bike.params.max_rpm < bike.rpm) {
        bike.gear++;
        bike.rpm = rpmInGear(bike);
    }
    bike.avg_rpm = bike.rpm;
    bike.draw_pos = body.pos;
}
