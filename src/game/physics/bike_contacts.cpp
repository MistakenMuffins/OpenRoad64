#include "game/physics/bike_contacts.hpp"

#include <cmath>
#include <utility>

#include "game/core/angles.hpp"
#include "game/core/numbers.hpp"
#include "game/physics/bike_parts.hpp"
#include "game/physics/bike_step.hpp"
#include "game/physics/wheel_forces.hpp"
#include "game/race/score.hpp"

namespace {

constexpr BikePoint ALL_POINTS[] = {BikePoint::FRONT_WHEEL, BikePoint::REAR_WHEEL, BikePoint::BODY, BikePoint::FRONT_END, BikePoint::REAR_END};

constexpr WheelPlace wheelAt(BikePoint point) { return point == BikePoint::FRONT_WHEEL ? WheelPlace::FRONT : WheelPlace::REAR; }

RideEvent eventOf(const Bike& bike, RideEventKind kind, const Vec3f& place, BikePoint point) {
    const GroundFind& ground = bike.obj[point].now;
    return {.kind = kind, .rider = bike.racer, .place = place, .velocity = bike.body.vel, .normal = ground.normal, .surface = ground.surface};
}

void turnToEuler(Body& body) {
    body.quat = RR_eulerToQuat(body.euler);
    body.axes = RR_quatToAxes(body.quat);
}

// --- Where the bike's points are, and the ground below them ---

struct Standing {
    BikePointArray<float> depth;  // as Bike::depth, but for where the bike is now
    Vec3f front_arm;              // from the body's middle to the two ends
    Vec3f rear_arm;
    float front_ground_z = 0;  // below the wheels
    float rear_ground_z = 0;
};

Standing placeParts(Bike& bike) {
    const Body& body = bike.body;
    const BikeParams& params = bike.params;
    BikeWheel& front = bike.wheel[WheelPlace::FRONT];
    BikeWheel& rear = bike.wheel[WheelPlace::REAR];
    front.prev_pos = front.pos;
    rear.prev_pos = rear.pos;
    front.pos = RR_vec3Add(body.pos, partArm(body.axes, params.wheelbase * 0.5f, -params.cg_height));
    rear.pos = RR_vec3Add(body.pos, partArm(body.axes, params.wheelbase * -0.5f - bike.rear_dx, -bike.rear_dz));
    bike.draw_rear_pos = RR_vec3Add(body.pos, partArm(body.axes, params.wheelbase * -0.5f, -params.cg_height));
    Standing standing;
    standing.front_arm = partArm(body.axes, params.wheelbase * 0.5f, params.nose_height);
    standing.rear_arm = partArm(body.axes, params.wheelbase * -0.5f, params.tail_height);
    return standing;
}

void startSearch(Bike& bike, BikePoint point, const Vec3f& place) {
    GroundPoint& obj = bike.obj[point];
    obj.x = place.x * METRES_TO_GROUND;
    obj.y = place.y * METRES_TO_GROUND;
    obj.z = (bike.body.pos.z + bike.body.params.max_radius) * METRES_TO_GROUND;
}

// Without `wanted` it only notes the place.
bool searchBelow(const Ride& ride, Bike& bike, BikePoint point, const Vec3f& place, bool wanted = true) {
    startSearch(bike, point, place);
    return wanted && RR_objUpdateGround(ride.ground, bike.obj[point]);
}

// The bike stands on the top of a vehicle, a wall or something else there.
void standWheelOnTop(const Ride& ride, Bike& bike, BikePoint point, Standing& standing, float& ground_z) {
    if (const std::optional<float> top = topBelow(ride, bike, point, StepEnd::NOW)) {
        BikeWheel& wheel = bike.wheel[wheelAt(point)];
        ground_z = *top;
        wheel.normal_axis = STRAIGHT_UP;
        standing.depth[point] = depthBelow(ground_z, wheel.pos, wheel.hit_radius);
    }
}

void findBelowFrontWheel(const Ride& ride, Bike& bike, Standing& standing) {
    constexpr BikePoint POINT = BikePoint::FRONT_WHEEL;
    BikeWheel& wheel = bike.wheel[WheelPlace::FRONT];
    if (searchBelow(ride, bike, POINT, wheel.pos, !bike.off_world)) {
        standing.front_ground_z = bike.obj[POINT].z * GROUND_TO_METRES;
        standing.front_ground_z -= waterSink(bike);
        wheel.normal_axis = bike.obj[POINT].now.normal;
        standing.depth[POINT] = depthBelow(standing.front_ground_z, wheel.pos, wheel.hit_radius);
        RR_objCopy(bike.obj[POINT], bike.obj[BikePoint::FRONT_END]);
        RR_objCopy(bike.obj[POINT], bike.obj[BikePoint::BODY]);
    } else {
        wheel.normal_axis = STRAIGHT_UP;
        standing.depth[POINT] = 0;
        standing.front_ground_z = wheel.pos.z - wheel.hit_radius;
        RR_objReset(bike.obj[BikePoint::FRONT_END]);
        RR_objReset(bike.obj[BikePoint::BODY]);
    }
    standWheelOnTop(ride, bike, POINT, standing, standing.front_ground_z);
}

void findBelowFrontEnd(const Ride& ride, Bike& bike, Standing& standing) {
    constexpr BikePoint POINT = BikePoint::FRONT_END;
    GroundPoint& obj = bike.obj[POINT];
    float& depth = standing.depth[POINT];
    obj.now.normal = STRAIGHT_UP;
    if (!pointsDown(bike.wheel[WheelPlace::FRONT].normal_axis, standing.front_arm, bike.front_reach)) {
        depth = GROUND_DEPTH_NONE;
        RR_objInit(obj);
        return;
    }
    const Vec3f pos = RR_vec3Add(bike.body.pos, standing.front_arm);
    if (searchBelow(ride, bike, POINT, pos, !bike.off_world)) {
        depth = depthBelow(obj.z * GROUND_TO_METRES, pos, bike.params.nose_radius);
        depth -= waterSink(bike);
        RR_objCopy(obj, bike.obj[BikePoint::BODY]);
    } else {
        depth = 0;
        RR_objReset(bike.obj[BikePoint::BODY]);
    }
    std::optional<float> top = topBelow(ride, bike, POINT, StepEnd::NOW);
    const Vehicle* const vehicle = ride.world.vehicles.find(bike.vehicle_under[POINT]);
    if (vehicle != nullptr && ride.has(OriginalBug::FRONT_END_SINKS_IN_VEHICLES)) {
        top = vehicle->body.pos.z;  // ORIGINAL BUG: without the vehicle's height, so the front end sinks into it
    }
    if (top) {
        depth = depthBelow(*top, pos, bike.params.nose_radius);
    }
}

// This one also decides whether there is any ground at all.
void findBelowBody(const Ride& ride, Bike& bike, Standing& standing) {
    constexpr BikePoint POINT = BikePoint::BODY;
    const Body& body = bike.body;
    BikeWheel& front = bike.wheel[WheelPlace::FRONT];
    GroundPoint& obj = bike.obj[POINT];
    float& depth = standing.depth[POINT];
    if (searchBelow(ride, bike, POINT, body.pos)) {
        depth = depthBelow(obj.z * GROUND_TO_METRES, body.pos, body.params.radius);
        depth -= waterSink(bike);
        if (bike.off_world) {
            standing.front_ground_z = obj.z * GROUND_TO_METRES;
            standing.depth[BikePoint::FRONT_WHEEL] = depthBelow(standing.front_ground_z, front.pos, front.hit_radius);
        }
        bike.off_world = false;
        RR_objCopy(obj, bike.obj[BikePoint::REAR_END]);
        RR_objCopy(obj, bike.obj[BikePoint::REAR_WHEEL]);
    } else {
        bike.off_world = true;
        standing.front_ground_z = 0;
        front.normal_axis = STRAIGHT_UP;
        const Vec3f front_pos = RR_vec3Add(body.pos, standing.front_arm);
        standing.depth[BikePoint::FRONT_WHEEL] = depthBelow(0, front.pos, front.hit_radius);
        standing.depth[BikePoint::FRONT_END] = depthBelow(0, front_pos, bike.params.nose_radius);
        depth = depthBelow(0, body.pos, body.params.radius);
        RR_objReset(bike.obj[BikePoint::REAR_END]);
        RR_objReset(bike.obj[BikePoint::REAR_WHEEL]);
    }
    if (const std::optional<float> top = topBelow(ride, bike, POINT, StepEnd::NOW)) {
        depth = depthBelow(*top, body.pos, body.params.radius);
    }
}

void findBelowRearEnd(const Ride& ride, Bike& bike, Standing& standing) {
    constexpr BikePoint POINT = BikePoint::REAR_END;
    GroundPoint& obj = bike.obj[POINT];
    float& depth = standing.depth[POINT];
    obj.now.normal = STRAIGHT_UP;
    if (!pointsDown(bike.normal_axis, standing.rear_arm, bike.rear_reach)) {
        depth = GROUND_DEPTH_NONE;
        RR_objInit(obj);
        return;
    }
    const Vec3f pos = RR_vec3Add(bike.body.pos, standing.rear_arm);
    if (searchBelow(ride, bike, POINT, pos, !bike.off_world)) {
        depth = depthBelow(obj.z * GROUND_TO_METRES, pos, bike.params.tail_radius);
        depth -= waterSink(bike);
    } else {
        depth = bike.off_world ? depthBelow(0, pos, bike.params.tail_radius) : 0;
    }
    RR_objCopy(obj, bike.obj[BikePoint::REAR_WHEEL]);
    if (const std::optional<float> top = topBelow(ride, bike, POINT, StepEnd::NOW)) {
        depth = depthBelow(*top, pos, bike.params.tail_radius);
    }
}

void findBelowRearWheel(const Ride& ride, Bike& bike, Standing& standing) {
    constexpr BikePoint POINT = BikePoint::REAR_WHEEL;
    BikeWheel& wheel = bike.wheel[WheelPlace::REAR];
    GroundPoint& obj = bike.obj[POINT];
    if (searchBelow(ride, bike, POINT, wheel.pos, !bike.off_world)) {
        standing.rear_ground_z = obj.z * GROUND_TO_METRES;
        standing.rear_ground_z -= waterSink(bike);
        wheel.normal_axis = obj.now.normal;
        standing.depth[POINT] = depthBelow(standing.rear_ground_z, wheel.pos, wheel.hit_radius);
    } else if (bike.off_world) {
        standing.rear_ground_z = 0;
        wheel.normal_axis = STRAIGHT_UP;
        obj.now.normal = STRAIGHT_UP;
        standing.depth[POINT] = depthBelow(0, wheel.pos, wheel.hit_radius);
    } else {
        standing.rear_ground_z = wheel.pos.z - wheel.hit_radius;
        wheel.normal_axis = STRAIGHT_UP;
        standing.depth[POINT] = 0;
    }
    bike.rear_ground_z = standing.rear_ground_z;
    standWheelOnTop(ride, bike, POINT, standing, standing.rear_ground_z);
}

void findGroundPitch(Bike& bike, Standing& standing) {
    constexpr float DEPTH_WRONG = 10;  // deeper than this something went wrong, unless the body is that deep too
    constexpr float BODY_DEPTH_WRONG = 8;
    for (const BikePoint point : ALL_POINTS) {
        float& depth = standing.depth[point];
        if (DEPTH_WRONG < depth && standing.depth[BikePoint::BODY] < BODY_DEPTH_WRONG) {
            depth = 0;
        }
        if (bike.hop_step != 0 && depth < 0) {
            depth = 0;
        }
    }
    const float wheel_distance = RR_vec2Distance(RR_vec3ToVec2(bike.wheel[WheelPlace::FRONT].pos), RR_vec3ToVec2(bike.wheel[WheelPlace::REAR].pos));
    bike.terrain_pitch = -RR_angleWrap(RR_atan2Fast(standing.front_ground_z - standing.rear_ground_z, wheel_distance));
}

bool isRaisedInWheelie(const Bike& bike) {
    return 0 < bike.wheelie_timer || (bike.state == BikeState::WHEELIE && bike.body.euler.y < -bike.params.wheelie_angle);
}

// It just went off the edge of the world, or came back: it only moves to the height of the ground.
void moveOverEdge(Bike& bike, Standing& standing, const HandlingRates& handling) {
    Body& body = bike.body;
    BikeWheel& front = bike.wheel[WheelPlace::FRONT];
    BikeWheel& rear = bike.wheel[WheelPlace::REAR];
    const float depth = (standing.depth[BikePoint::FRONT_WHEEL] + standing.depth[BikePoint::REAR_WHEEL]) * 0.5f;
    body.pos.z += depth;
    front.pos.z += depth;
    rear.pos.z += depth;
    if (front.state != WheelState::AIR && rear.state != WheelState::AIR) {
        if (bike.state == BikeState::RIDING && front.sliding_fract == 0 && rear.sliding_fract == 0) {
            RR_bikeAlignToTravel(bike, handling);
        } else {
            RR_bikePitchToGround(bike);
        }
    } else if (isRaisedInWheelie(bike)) {
        RR_bikeWheelieAlign(bike, handling);
    }
    turnToEuler(body);
}

// --- Hitting it ---

constexpr float HIT_DEPTH = 0.05f;  // from here on it counts as a hit, from GROUND_DEPTH_MAX on it pushes too

// How much of a push at the bike's edge goes into its spin.
constexpr float FRAME_SPIN_SHARE = 0.4f;
constexpr float WHEEL_SPIN_SHARE = 0.3f;

void addImpulse(Body& body, const Vec3f& impulse, const Vec3f& arm, float spin_share) {
    body.impulse = RR_vec3AddMaxLength(body.impulse, impulse);
    body.ang_impulse = RR_vec3AddMaxLength(body.ang_impulse, RR_vec3Scale(RR_vec3Cross(arm, impulse), spin_share));
}

// The ground's friction where the bike hits it. `way` is where that point of the bike goes, 1 long. If the ground
// has just changed there, the bike may get caught: up to 10 times the friction.
void addHitFriction(Ride& ride, Bike& bike, BikePoint point, const Vec3f& way, const Vec3f& arm, float slide_friction, float hit, float catch_chance,
                    float spin_share) {
    constexpr float SLOW = 10;
    constexpr float CATCH_STRENGTH = 10;
    Body& body = bike.body;
    const Surface surface = bike.obj[point].now.surface;
    float friction = -slide_friction * ride.tuning().surfaces[surface].friction.slide;
    if (!ride.has(OriginalBug::HITS_WITHOUT_FRICTION)) {
        friction *= hit;
    }
    // Else ORIGINAL BUG, kept: not multiplied by how hard the ground is hit. So it is next to nothing for a bike.
    Vec3f impulse = RR_vec3Scale(way, friction);
    if (surface != bike.prev_surface[point] && RR_rand01(ride.randomOf(bike.racer)) < catch_chance) {
        if (body.speed < SLOW) {
            catch_chance = body.speed * 0.1f * catch_chance;
        }
        impulse = RR_vec3Scale(impulse, catch_chance * CATCH_STRENGTH);
        impulse = RR_bodyLimitImpulse(body, impulse, RR_vec3Cross(arm, way), false);
    }
    addImpulse(body, impulse, arm, spin_share);
}

Vec3f velocityAt(const Body& body, const Vec3f& arm) { return RR_vec3Add(body.vel, RR_vec3Cross(body.ang_vel, arm)); }

// The body or an end of the frame hits the ground.
void hitWithFrame(Ride& ride, Bike& bike, BikePoint point, float depth, float& hardest_hit) {
    constexpr float BOUNCE = 1.05f;
    constexpr float CATCH_CHANCE = 0.8f;
    if (!(HIT_DEPTH < depth)) {
        return;
    }
    Body& body = bike.body;
    const GroundPoint& obj = bike.obj[point];
    const Vec3f normal = obj.now.normal;
    const Vec3f arm = {obj.x * GROUND_TO_METRES - body.pos.x, obj.y * GROUND_TO_METRES - body.pos.y, obj.z * GROUND_TO_METRES - body.pos.z};
    const float hit = RR_bodyContactImpulse(body, normal, arm, ride.tuning().surfaces[obj.now.surface].bounce * BOUNCE, false);
    hardest_hit = hit < hardest_hit ? hardest_hit : hit;
    if (!(GROUND_DEPTH_MAX < depth)) {
        return;
    }
    addImpulse(body, RR_vec3Scale(normal, hit), arm, FRAME_SPIN_SHARE);
    Vec3f way = RR_vec3Reject(velocityAt(body, arm), normal);
    RR_vec3Normalize(way);
    addHitFriction(ride, bike, point, way, arm, ride.tuning().friction[body.params.friction_kind].slide, hit, CATCH_CHANCE, FRAME_SPIN_SHARE);
    Vec3f place = RR_vec3Add(arm, body.pos);
    if (point == BikePoint::BODY) {
        place = body.pos;
        place.z -= body.params.radius;
    }
    RideEvent event = eventOf(bike, RideEventKind::HIT_DEBRIS, place, point);
    event.strength = hit;
    ride.send(event);
}

void hitWithWheel(Ride& ride, Bike& bike, BikePoint point, float depth, float& hardest_hit) {
    constexpr float BOUNCE = 0.85f;
    constexpr float SPLASH_CRASH = 10;  // times the mass: landing in water harder than this
    constexpr float SPLASH_CRASH_DEPTH = 1.25f;
    if (!(GROUND_DEPTH_MAX < depth)) {
        return;
    }
    Body& body = bike.body;
    const BikeWheel& wheel = bike.wheel[wheelAt(point)];
    const Vec3f arm = wheel.arm;
    const Vec3f normal = wheel.normal_axis;
    const float bounce = ride.tuning().surfaces[bike.obj[point].now.surface].bounce;
    const float hit = RR_bodyContactImpulse(body, normal, arm, bounce * BOUNCE, false);
    const bool was_in_air = wheel.state == WheelState::AIR;
    if (was_in_air) {
        hardest_hit = RR_maxF(hardest_hit, hit);
    }
    addImpulse(body, RR_vec3Scale(normal, hit), arm, WHEEL_SPIN_SHARE);
    // Only sideways, and the more sideways it goes, the easier it gets caught.
    Vec3f way = velocityAt(body, arm);
    float catch_chance = std::abs(RR_vec3Dot(bike.side_axis, way));
    if (0 < catch_chance) {
        catch_chance /= RR_vec3Length(way);
    }
    way = RR_vec3Reject(RR_vec3Reject(way, normal), bike.forward_axis);
    RR_vec3Normalize(way);
    addHitFriction(ride, bike, point, way, arm, wheel.slide_friction, hit, catch_chance, WHEEL_SPIN_SHARE);
    if (1 <= bounce && was_in_air) {
        ride.send(eventOf(bike, RideEventKind::TIRE_SMOKE, RR_vec3Add(body.pos, arm), point));
    }
    if (body.params.mass * SPLASH_CRASH < hit && bike.obj[point].now.surface == Surface::WATER && !bike.tumbling) {
        RR_racerCrashCount(ride, bike);
        RR_bikeCrash(ride, bike);
        bike.water_depth = SPLASH_CRASH_DEPTH;
    }
}

// --- What it stands or lies on ---

bool isWheel(BikePoint point) { return point == BikePoint::FRONT_WHEEL || point == BikePoint::REAR_WHEEL; }

BikePoint deepestPoint(const BikePointArray<float>& depth) {
    BikePoint deepest = BikePoint::FRONT_WHEEL;
    for (const BikePoint point : ALL_POINTS) {
        if (depth[deepest] < depth[point]) {
            deepest = point;
        }
    }
    return deepest;
}

void setBothInAir(Bike& bike) {
    for (BikeWheel& wheel : bike.wheel) {
        wheel.new_state = WheelState::AIR;
    }
}

bool standsOnWheel(const Ride& ride, const Bike& bike) {
    return bike.wheel[WheelPlace::FRONT].state == WheelState::ROLLING || bike.wheel[WheelPlace::REAR].state == WheelState::ROLLING ||
           topBelow(ride, bike, BikePoint::FRONT_WHEEL, StepEnd::NOW) || topBelow(ride, bike, BikePoint::REAR_WHEEL, StepEnd::NOW);
}

// Its body touches the ground although it stands on a wheel.
void straightenUp(Ride& ride, Bike& bike) {
    Body& body = bike.body;
    const float inertia = body.params.inertia.x;
    body.ang_impulse.x -= body.axes.x.x * inertia * body.euler.x;
    body.ang_impulse.y -= body.axes.x.y * inertia * body.euler.x;
    body.ang_impulse.z -= body.axes.x.z * inertia * body.euler.x;
    Vec3f place = body.pos;
    place.z -= body.params.radius;
    ride.send(eventOf(bike, RideEventKind::SCRAPE, place, BikePoint::BODY));
}

// It lies on its body or on one end, which is a crash if it hasn't crashed yet.
void lieDown(Ride& ride, Bike& bike, BikePoint deepest, Standing& standing) {
    bike.on_side = true;
    setBothInAir(bike);
    if (!bike.tumbling) {
        RR_racerCrashCount(ride, bike);
        RR_bikeCrash(ride, bike);
    }
    Vec3f arm;
    if (deepest == BikePoint::BODY) {
        bike.new_state = BikeState::DOWN_BODY;
        // ORIGINAL BUG, only for looks and not here: it draws the sparks of this one near the middle of the world,
        // where nobody sees them.
        arm = RR_vec3Scale(bike.obj[deepest].now.normal, -bike.body.params.radius);
    } else if (deepest == BikePoint::REAR_END) {
        bike.new_state = BikeState::DOWN_REAR;
        arm = standing.rear_arm;
    } else {
        bike.new_state = BikeState::DOWN_FRONT;
        arm = standing.front_arm;
    }
    standing.depth[BikePoint::BODY] = standing.depth[deepest];
    RideEvent scrape = eventOf(bike, RideEventKind::SCRAPE, RR_vec3Add(bike.body.pos, arm), deepest);
    scrape.is_silent = true;  // a fallen bike that slides has another sound, see RR_sfxRoll
    ride.send(scrape);
}

// The wheel comes down: it rolls, or slides if the bike goes sideways too much.
void putWheelDown(Ride& ride, Bike& bike, BikePoint point) {
    BikeWheel& wheel = bike.wheel[wheelAt(point)];
    if (wheel.new_state != WheelState::AIR) {
        return;
    }
    if (wheel.max_sin_slip_angle < std::abs(bike.sin_slip_angle) || wheel.jammed) {
        RR_bikeWheelStartSlide(wheel);
    } else {
        wheel.new_state = WheelState::ROLLING;
    }
    if (bike.obj[point].now.surface == Surface::WATER) {
        ride.send(eventOf(bike, RideEventKind::HIT_DEBRIS, wheel.pos, point));
    }
}

void standOnWheels(Ride& ride, Bike& bike, BikePoint deepest, Standing& standing) {
    for (const BikePoint point : {BikePoint::FRONT_WHEEL, BikePoint::REAR_WHEEL}) {
        float& depth = standing.depth[point];
        const bool is_held_up = point == BikePoint::FRONT_WHEEL && 0 < bike.wheelie_timer;
        if (depth < ride.jumps.air_depth) {
            bike.wheel[wheelAt(point)].new_state = WheelState::AIR;
            depth = 0;
        } else if (0 < depth || deepest == point) {
            putWheelDown(ride, bike, point);
        } else if (is_held_up) {
            bike.wheel[wheelAt(point)].new_state = WheelState::AIR;
            depth = 0;
        }
    }
}

// --- What the wheels throw up ---

void sprayFromWheel(Ride& ride, const Bike& bike, BikePoint point) {
    constexpr float CHANCE_SLIDING = 0.07f;
    constexpr float CHANCE_ROLLING = 0.04f;
    const BikeWheel& wheel = bike.wheel[wheelAt(point)];
    RideEvent event = eventOf(bike, RideEventKind::WHEEL_SPRAY, wheel.pos, point);
    event.normal = wheel.normal_axis;
    if (wheel.state == WheelState::SLIDING) {
        event.strength = CHANCE_SLIDING;
        event.velocity = RR_vec3Add(event.velocity, RR_vec3Scale(bike.forward_axis, wheel.omega * -0.5f * wheel.radius));
        ride.send(event);
    } else if (wheel.state == WheelState::ROLLING && event.surface != Surface::ROAD) {
        event.strength = CHANCE_ROLLING;
        ride.send(event);
    }
}

// Half of a small depth is taken back in one step, and all but 7.5 centimetres of a large one.
float depthToLift(float depth) { return depth <= GROUND_DEPTH_MAX ? depth * 0.5f : depth + 0.075f - GROUND_DEPTH_MAX; }

}  // namespace

// --- For everything that hits something ---

float RR_bodyContactImpulse(const Body& body, const Vec3f& normal, const Vec3f& arm, float bounce, bool use_next) {
    const Vec3f arm_x_normal = RR_vec3Cross(arm, normal);
    const float inertia = RR_bodyInertiaAbout(body, arm_x_normal, use_next);
    const float normal_speed = RR_vec3Dot(use_next ? body.vel_next : body.vel, normal);
    float impulse = -normal_speed;
    impulse -= RR_vec3Dot(use_next ? body.ang_vel_next : body.ang_vel, arm_x_normal);
    impulse *= bounce;
    impulse /= 1 / body.params.mass + RR_vec3Dot(arm_x_normal, arm_x_normal) / inertia;
    return impulse < 0 ? 0 : impulse;
}

Vec3f RR_bodyLimitImpulse(const Body& body, const Vec3f& impulse, const Vec3f& arm_x_dir, bool use_next) {
    const float impulse_length = RR_vec3Length(impulse);
    const float arm_length = RR_vec3Length(arm_x_dir);
    const float energy = body.params.mass * 0.5f * body.speed * body.speed;
    const float spin_energy =
        impulse_length * 0.5f * arm_length * impulse_length * arm_length / RR_bodyInertiaAbout(body, arm_x_dir, use_next);
    return energy < spin_energy ? RR_vec3Scale(impulse, std::sqrt(energy / spin_energy)) : impulse;
}

float RR_moveIntoRange(float number, float low, float low_step, float high, float high_step) {
    if (high < low) {
        std::swap(low, high);
        std::swap(low_step, high_step);
    }
    if (number < low) {
        const float half = (low - number) * 0.5f;
        if (half <= low_step && half <= high_step) {
            number = low;
            low_step -= half;
            high_step -= half;
        } else if (half <= low_step) {
            number += high_step;
            return low - number < low_step ? low : number + low_step;
        } else if (half <= high_step) {
            number += low_step;
            low_step = 0;
            if (!(low - number < high_step)) {
                return number + high_step;
            }
            high_step -= low - number;
            number = low;
        } else {
            number += low_step;
            return number + high_step;
        }
    }
    if (high <= number) {
        const float half = (number - high) * 0.5f;
        if (half <= low_step && half <= high_step) {
            low_step -= half;
            high_step -= half;
            number = high;
        } else if (half <= low_step) {
            number -= high_step;
            high_step = 0;
            const float left = number - high;
            if (!(left < low_step)) {
                return number - low_step;
            }
            low_step -= left;
            number = high;
        } else if (half <= high_step) {
            number -= low_step;
            return number - high < high_step ? high : number - high_step;
        } else {
            number -= low_step;
            return number - high_step;
        }
    }
    if (low_step <= high_step) {
        high_step -= low_step;
        return high - number <= high_step ? high : number + high_step;
    }
    low_step -= high_step;
    return number - low <= low_step ? low : number - low_step;
}

int RR_angleQuadrant(float angle) { return wholePart((angle + PI) / (PI / 2)); }

// --- Crashes ---

// Two people can be to blame: whoever hit him last, and whoever started a chain of crashes that got to him.
void RR_racerCrashCount(Ride& ride, Bike& bike) {
    const RiderId self = bike.racer;
    const RiderId last_hitter = bike.blame.last_hitter;
    const RiderId starter = bike.blame.racer;
    const bool are_two = last_hitter && starter && starter != last_hitter;
    const RiderId hitter = are_two && starter != self ? starter : last_hitter;
    Rider* const scorer = ride.world.riders.find(hitter);
    Rider* const victim = ride.world.riders.find(self);
    if (scorer != nullptr && victim != nullptr) {
        RR_scoreCrash(ride, *scorer, *victim);
    }
    if (Rider* const rival = ride.world.riders.find(last_hitter); rival != nullptr && victim != nullptr && victim->gang != Gang::COPS && victim->gang != rival->gang) {
        rival->rivals_downed++;
    }
    ride.send({.kind = RideEventKind::CRASH,
               .rider = self,
               .other = hitter,
               .place = bike.body.pos,
               .velocity = bike.body.vel,
               .strength = bike.body.speed});
    if (are_two) {
        return;
    }
    // A new chain begins.
    const RiderId to_blame = last_hitter ? last_hitter : self;
    bike.blame.racer = to_blame;
    bike.blame.chain = 0;
    if (Rider* const rider = ride.world.riders.find(self)) {
        rider->body.blame.racer = to_blame;
        rider->body.blame.chain = 0;
    }
}

void RR_bikeCrash(Ride& ride, Bike& bike) {
    bike.tumbling = true;
    RR_bikeUpdateState(ride, bike);
    Rider* const rider = ride.world.riders.find(bike.racer);
    if (bike.rider_on && rider != nullptr) {
        rider->body.launch_me = true;
    }
}

// --- The ground ---

void RR_bikeGroundContacts(Ride& ride, Bike& bike) {
    constexpr float QUIET_HIT = 25;
    constexpr float QUIET_LANDING = 150;
    Body& body = bike.body;
    const bool was_off_world = bike.off_world;
    for (const BikePoint point : ALL_POINTS) {
        bike.prev_surface[point] = bike.obj[point].now.surface;
    }
    bike.on_side = false;

    // Each search starts with what the one before has found, so their order counts.
    Standing standing = placeParts(bike);
    findBelowFrontWheel(ride, bike, standing);
    findBelowFrontEnd(ride, bike, standing);
    findBelowBody(ride, bike, standing);
    findBelowRearEnd(ride, bike, standing);
    findBelowRearWheel(ride, bike, standing);
    findGroundPitch(bike, standing);
    if (bike.off_world != was_off_world) {
        moveOverEdge(bike, standing, ride.handling);
        return;
    }

    float hardest_hit = -1;
    for (const BikePoint point : {BikePoint::BODY, BikePoint::FRONT_END, BikePoint::REAR_END}) {
        hitWithFrame(ride, bike, point, standing.depth[point], hardest_hit);
    }
    const BikePoint deepest = deepestPoint(standing.depth);
    if (QUIET_HIT < hardest_hit) {
        RideEvent event = eventOf(bike, RideEventKind::HIT_GROUND, body.pos, BikePoint::BODY);
        event.strength = hardest_hit;
        ride.send(event);
    }

    if (isWheel(deepest)) {
        standOnWheels(ride, bike, deepest, standing);
    } else if (standing.depth[deepest] < ride.jumps.air_depth) {
        setBothInAir(bike);
        bike.front_sus_travel = GROUND_DEPTH_AIR;
        bike.rear_sus_travel = GROUND_DEPTH_AIR;
        bike.new_state = BikeState::AIRBORNE;
        return;
    } else if (deepest == BikePoint::BODY && standsOnWheel(ride, bike)) {
        straightenUp(ride, bike);
    } else {
        lieDown(ride, bike, deepest, standing);
    }

    for (const BikePoint point : {BikePoint::FRONT_WHEEL, BikePoint::REAR_WHEEL}) {
        hitWithWheel(ride, bike, point, standing.depth[point], hardest_hit);
    }
    if (QUIET_LANDING < hardest_hit) {
        RideEvent event = eventOf(bike, RideEventKind::WHEELS_LAND, body.pos, BikePoint::BODY);
        event.strength = hardest_hit;
        ride.send(event);
    }
    RR_bikeLiftOutOfGround(bike, standing.depth[BikePoint::FRONT_WHEEL], standing.depth[BikePoint::REAR_WHEEL], standing.depth[BikePoint::BODY], ride.handling);
    turnToEuler(body);
    sprayFromWheel(ride, bike, BikePoint::FRONT_WHEEL);
    sprayFromWheel(ride, bike, BikePoint::REAR_WHEEL);
}

// When a wheel is moved, the body goes to the middle above both. The rest is for the wheels' new places: the
// suspension, the angle of a wheelie, and with both wheels down the pitch and the heading of the line between them.
void RR_bikeLiftOutOfGround(Bike& bike, float front_depth, float rear_depth, float body_depth, const HandlingRates& handling) {
    Body& body = bike.body;
    BikeWheel& front = bike.wheel[WheelPlace::FRONT];
    BikeWheel& rear = bike.wheel[WheelPlace::REAR];
    const auto way_out = [&](float depth) { return RR_vec3Scale(bike.normal_axis, depth / bike.normal_axis.z); };

    if (front_depth < body_depth && rear_depth < body_depth) {
        const Vec3f lift = way_out(depthToLift(body_depth));
        front.pos = RR_vec3Add(front.pos, lift);
        rear.pos = RR_vec3Add(rear.pos, lift);
        bike.draw_rear_pos = RR_vec3Add(bike.draw_rear_pos, lift);
        body.pos = RR_vec3Add(body.pos, lift);
        return;
    }
    front_depth = depthToLift(front_depth);
    rear_depth = depthToLift(rear_depth);
    if (0 <= rear_depth && 0 <= front_depth) {
        if (front_depth < rear_depth) {
            front_depth += (rear_depth - front_depth) * 0.5f;
        } else if (rear_depth < front_depth) {
            rear_depth += (front_depth - rear_depth) * 0.5f;
        }
    }
    const Vec3f rear_lift = way_out(rear_depth);
    front.pos = RR_vec3Add(front.pos, way_out(front_depth));
    rear.pos = RR_vec3Add(rear.pos, rear_lift);
    bike.draw_rear_pos = RR_vec3Add(bike.draw_rear_pos, rear_lift);
    body.pos.x = (front.pos.x + bike.draw_rear_pos.x) * 0.5f;
    body.pos.y = (front.pos.y + bike.draw_rear_pos.y) * 0.5f;
    body.pos.z = (front.pos.z + bike.draw_rear_pos.z) * 0.5f;
    body.pos = RR_vec3Add(body.pos, RR_vec3Scale(body.axes.z, bike.params.cg_height));
    if (body.axes.z.z != 0) {
        bike.front_sus_travel = front_depth / body.axes.z.z;
        bike.rear_sus_travel = rear_depth / body.axes.z.z;
    } else {
        bike.front_sus_travel = GROUND_DEPTH_MAX;
        bike.rear_sus_travel = GROUND_DEPTH_MAX;
    }
    if (isRaisedInWheelie(bike)) {
        RR_bikeWheelieAlign(bike, handling);
        return;
    }
    if (front.state == WheelState::AIR || rear.state == WheelState::AIR) {
        return;
    }
    const Vec3f rear_to_front = RR_vec3Sub(front.pos, rear.pos);
    body.euler.z = RR_angleWrap(RR_atan2Fast(rear_to_front.y, rear_to_front.x));
    body.euler.y = -RR_angleWrap(RR_atan2Fast(rear_to_front.z, RR_vec2Length(RR_vec3ToVec2(rear_to_front))));
    if (bike.state == BikeState::RIDING) {
        const float max_slide_time = bike.params.max_slide_time;
        if (!bike.hit_hard && rear.slide_timer < max_slide_time && front.slide_timer < max_slide_time && rear.sliding_fract == 0 && front.sliding_fract == 0) {
            RR_bikeYawToVelocity(bike, 1, handling);
        }
        body.euler.x = RR_clampF(body.euler.x, -BIKE_MAX_ROLL, BIKE_MAX_ROLL);
    }
}

void RR_bikeClampRoll(Bike& bike) {
    Body& body = bike.body;
    if (!(BIKE_MAX_ROLL < std::abs(body.euler_next.x))) {
        return;
    }
    body.euler_next.x = RR_clampF(body.euler_next.x, -BIKE_MAX_ROLL, BIKE_MAX_ROLL);
    body.quat_next = RR_eulerToQuat(body.euler_next);
    body.axes_next = RR_quatToAxes(body.quat_next);
}

// The push back acts at the wheels, below the middle; its size allows for the spin that this gives.
void RR_bikeDampSideImpulse(Bike& bike) {
    if (bike.state != BikeState::RIDING) {
        return;
    }
    Body& body = bike.body;
    const float cg_height = bike.params.cg_height;
    const float side_impulse = RR_vec3Dot(body.impulse, bike.side_axis);
    const float lean = RR_vec3Dot(body.axes.z, bike.side_axis);
    const float upright = 1 - lean * lean;
    const float divisor = body.params.mass * cg_height * cg_height * upright * body.params.inv_inertia.x + 1;
    const Vec3f impulse = RR_vec3Scale(bike.side_axis, -side_impulse * 0.5f / divisor);
    body.impulse = RR_vec3AddMaxLength(body.impulse, impulse);
    const Vec3f ang_impulse = RR_vec3Scale(RR_vec3Cross(impulse, body.axes.z), cg_height);
    body.ang_impulse = RR_vec3AddMaxLength(body.ang_impulse, ang_impulse);
}
