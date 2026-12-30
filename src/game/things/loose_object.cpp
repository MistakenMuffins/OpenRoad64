#include "game/things/loose_object.hpp"

#include <optional>

#include "game/cars/car_body.hpp"
#include "game/cars/car_solids.hpp"
#include "game/core/numbers.hpp"
#include "game/things/motion.hpp"
#include "game/things/object_shape.hpp"

namespace {

// From its own place to its lowest point.
Vec3f floorOf(const ObjectKind& kind, const MovingObject& object) { return RR_quatRotate(object.turn_next, {0, 0, kind.floor() * object.scale}); }

CarBody bodyOf(const ObjectKind& kind, const MovingObject& object) {
    const float half = 0.005f * object.scale;  // from centimetres
    const CarShape shape(static_cast<float>(kind.width_cm) * half, static_cast<float>(kind.depth_cm) * half, static_cast<float>(kind.height_cm) * half * 2);
    return {shape, massOf(kind, object), RR_vec3Add(object.pos_next, floorOf(kind, object)), object.turn_next, object.vel, object.spin};
}

// The foot of a huge one that turns would go faster than anything may.
void leaveMotion(CarBody& body, MovingObject& object) {
    body.limitSpeed();
    object.vel = body.velocityAt(object.pos_next);
    if (const float speed = RR_vec3Length(object.vel); speed > FASTEST_MOTION) {
        object.vel = RR_vec3Scale(object.vel, FASTEST_MOTION / speed);
    }
    object.spin = body.spin;
}

struct Floor {
    Vec3f place, normal;
};

std::optional<Floor> floorBelow(const Ride& ride, const Vec3f& place, GroundPoint& point) {
    point.x = place.x * GROUND_UNITS_PER_METRE;
    point.y = place.y * GROUND_UNITS_PER_METRE;
    point.z = place.z * GROUND_UNITS_PER_METRE;
    if (!RR_objUpdateGround(ride.ground, point)) {
        return std::nullopt;
    }
    return Floor{{place.x, place.y, point.z / GROUND_UNITS_PER_METRE}, point.now.normal};
}

// How many of its corners touch the ground.
int bounceOff(const Floor& floor, CarBody& body) {
    constexpr float BOUNCE = 0.35f, BOUNCE_SPEED = 1.5f;  // in metres a second: slower than that it stays down
    constexpr float FRICTION = 0.6f;
    constexpr float TOUCHES = 0.02f;  // metres
    int touching = 0;
    float deepest = 0;
    for (const Vec3f& corner : body.shape.corners) {
        const Vec3f place = body.placeOf(corner);
        const float depth = RR_vec3Dot(RR_vec3Sub(floor.place, place), floor.normal);
        if (depth < -TOUCHES) {
            continue;
        }
        touching++;
        deepest = RR_maxF(deepest, depth);
        const float speed = -RR_vec3Dot(body.velocityAt(place), floor.normal);
        if (!(speed > 0)) {
            continue;
        }
        const float push = speed * (speed > BOUNCE_SPEED ? 1 + BOUNCE : 1) / body.easeAt(place, floor.normal);
        body.push(place, RR_vec3Scale(floor.normal, push));
        Vec3f along = RR_vec3Reject(body.velocityAt(place), floor.normal);
        if (const float slides = RR_vec3Normalize(along); slides > 0) {
            body.push(place, RR_vec3Scale(along, -RR_minF(push * FRICTION, slides / body.easeAt(place, along))));
        }
    }
    body.middle = RR_vec3Add(body.middle, RR_vec3Scale(floor.normal, deepest));
    return touching;
}

void sendHit(Ride& ride, ObjectId id, const MovingObject& object, const CarHit& hit) {
    constexpr float HIT = 0.8f;  // metres a second: less is only touching
    if (hit.vehicle && hit.strength > HIT) {
        ride.send({.kind = RideEventKind::VEHICLE_HIT_THING, .place = hit.place, .velocity = object.vel, .normal = RR_vec3Negate(hit.normal), .strength = hit.strength,
                   .object_kind = object.kind, .vehicle = hit.vehicle, .object = id});
    }
}

}  // namespace

void moveLoose(Ride& ride, ObjectId id, MovingObject& object) {
    constexpr float PARTS_PER_SECOND = 100;
    constexpr float RESTS_AFTER = 0.5f;            // seconds
    constexpr float STILL = 0.3f, STILL_SPIN = 0.6f;  // metres and radians a second
    const ObjectKind& kind = ride.ground.map.object_kinds[static_cast<std::size_t>(object.kind)];
    CarBody body = bodyOf(kind, object);
    const float reach = body.shape.half_length + body.shape.half_width + body.shape.height;
    NearCars cars(ride, body.middle, RR_vec3Length(object.vel), reach);
    if (object.still_seconds >= RESTS_AFTER && !cars.isAnyMoving()) {
        object.vel = object.spin = {};
        return;
    }
    const NearSolids solids(ride, body.middle, reach + RR_vec3Length(body.vel) * ride.length.seconds + 1);
    const int parts = RR_clampI(wholePart(ride.length.seconds * PARTS_PER_SECOND + 0.95f), 1, 30);
    const float seconds = ride.length.seconds / static_cast<float>(parts);
    GroundPoint ground;
    CarHit car_hit, thing_hit;
    int touching = 0;
    for (int i = 1; i <= parts; i++) {
        body.vel.z -= ride.tuning().gravity * object.gravity * seconds;
        body.move(seconds);
        cars.collide(body, static_cast<float>(i) * seconds, car_hit);
        solids.collide(body, thing_hit);
        const std::optional<Floor> floor = floorBelow(ride, body.middle, ground);
        if (!floor && object.gravity == 0) {
            continue;
        }
        if (!floor) {
            object.vel = object.spin = {};  // nothing is there to fall on: it stays where it is
            return;
        }
        touching = bounceOff(*floor, body);
    }
    object.turn_next = body.quat;
    object.pos_next = RR_vec3Sub(RR_vec3Sub(body.middle, RR_vec3Scale(body.axes.z, body.weight_height)), floorOf(kind, object));
    leaveMotion(body, object);
    const bool is_still = touching >= 3 && RR_vec3Length(body.vel) < STILL && RR_vec3Length(body.spin) < STILL_SPIN;
    object.still_seconds = is_still ? object.still_seconds + ride.length.seconds : 0;
    sendHit(ride, id, object, car_hit);
}

void pushLoose(const ObjectKind& kind, MovingObject& object, const Vec3f& place, const Vec3f& impulse) {
    CarBody body = bodyOf(kind, object);
    body.push(place, impulse);
    leaveMotion(body, object);
    object.still_seconds = 0;
}
