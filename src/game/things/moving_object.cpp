#include "game/things/moving_object.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

#include "assets/world_map.hpp"
#include "game/core/numbers.hpp"
#include "game/people/person.hpp"
#include "game/physics/ground.hpp"
#include "game/physics/ride.hpp"
#include "game/race/spawn_plan.hpp"
#include "game/things/loose_object.hpp"
#include "game/things/object_shape.hpp"
#include "game/things/seats.hpp"
#include "game/world.hpp"

namespace {

constexpr float EDGE = 10000;  // metres: behind that nobody can be, and nothing goes on

void putOnGround(const Ride& ride, MovingObject& object) {
    GroundPoint point;
    point.x = object.pos_next.x * GROUND_UNITS_PER_METRE;
    point.y = object.pos_next.y * GROUND_UNITS_PER_METRE;
    point.z = object.pos_next.z * GROUND_UNITS_PER_METRE;
    if (RR_objUpdateGround(ride.ground, point)) {
        object.pos_next.z = point.z / GROUND_UNITS_PER_METRE - shapeOf(ride.ground.map.object_kinds, object).floor() * object.scale;
    }
    object.needs_ground = false;
}

// Exactly as its speed and its spin say.
void moveOn(MovingObject& object, float seconds) {
    object.pos_next = RR_vec3Add(object.pos, RR_vec3Scale(object.vel, seconds));
    if (const float speed = RR_vec3Length(object.spin); speed > 0) {
        object.turn_next = RR_quatNormalize(RR_quatMul(RR_quatFromAxisAngle(RR_vec3Scale(object.spin, 1 / speed), speed * seconds), object.turn));
    }
}

}  // namespace

ObjectId addObject(World& world, int kind, const Vec3f& pos, float heading) {
    MovingObject object;
    object.kind = kind;
    object.number = world.race.objects_spawned++;
    object.pos = object.pos_next = pos;
    object.turn = object.turn_next = RR_eulerToQuat({0, 0, heading});
    return putNumbered(world.objects, object);
}

void removeObject(World& world, ObjectId id) { world.objects.remove(id); }

void moveObjects(Ride& ride) {
    World& world = ride.world;
    const float seconds = world.rules.stepSeconds();
    for (const ObjectId id : byAge(world.objects)) {
        MovingObject& object = *world.objects.find(id);
        if (object.rider && !isOffBike(world, object.rider)) {
            world.objects.remove(id);
            continue;
        }
        if (object.needs_ground) {
            putOnGround(ride, object);
        }
        object.pos = object.pos_next;
        object.turn = object.turn_next;
        if (object.is_loose) {
            moveLoose(ride, id, object);
        } else {
            moveOn(object, seconds);
        }
        Vec3f& next = object.pos_next;
        next = {RR_clampF(next.x, -EDGE, EDGE), RR_clampF(next.y, -EDGE, EDGE), RR_clampF(next.z, -EDGE, EDGE)};
    }
}

bool isWhole(const MovingObject& object, const WorldMap& map) {
    constexpr float FARTHEST = 1e5f;  // metres
    constexpr float FASTEST = 1000;   // metres a second, and radians
    constexpr float SMALLEST = 0.01f, LARGEST = 100;
    // Not for NaN either.
    const auto isUpTo = [](const Vec3f& vec, float most) { return std::fabs(vec.x) <= most && std::fabs(vec.y) <= most && std::fabs(vec.z) <= most; };
    const auto isTurn = [](const Quat& turn) {
        const float length = turn.x * turn.x + turn.y * turn.y + turn.z * turn.z + turn.w * turn.w;
        return length > 0.9f && length < 1.1f;
    };
    return object.kind >= 0 && object.kind < static_cast<int>(map.object_kinds.size()) && object.number >= 0 && object.scale >= SMALLEST && object.scale <= LARGEST && std::fabs(object.gravity) <= MOST_GRAVITY &&
           isUpTo(object.pos, FARTHEST) && isUpTo(object.pos_next, FARTHEST) && isUpTo(object.vel, FASTEST) && isUpTo(object.spin, FASTEST) &&
           object.skin >= MovingObject::NO_SKIN && object.skin < FIRST_PERSON_SKIN + PERSON_SKIN_COUNT && object.animation_start >= 0 && object.animation_start <= FARTHEST &&
           object.animation_speed >= 0 && object.animation_speed <= FASTEST &&
           isUpTo(object.pieces_middle, FASTEST) && isUpTo(object.pieces_size, FASTEST) && std::min({object.pieces_size.x, object.pieces_size.y, object.pieces_size.z}) >= 0 &&
           isTurn(object.turn) && isTurn(object.turn_next) && object.still_seconds >= 0 && object.still_seconds <= FARTHEST;
}
