#include "game/things/moving_object.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

#include "assets/world_map.hpp"
#include "game/physics/ride.hpp"
#include "game/race/spawn_plan.hpp"
#include "game/world.hpp"

ObjectId addObject(World& world, int kind, const Vec3f& pos, float heading) {
    MovingObject object;
    object.kind = kind;
    object.number = world.race.objects_spawned++;
    object.pos = object.pos_next = pos;
    object.turn = object.turn_next = RR_eulerToQuat({0, 0, heading});
    return putNumbered(world.objects, object);
}

void removeObject(World& world, ObjectId id) { world.objects.remove(id); }

void sendObject(MovingObject& object, const Vec3f& goal, float speed) {
    object.motion = ObjectMotion::GOES;
    object.goal = goal;
    object.speed = speed;
}

namespace {

void goOn(MovingObject& object, float seconds) {
    const Vec3f way = RR_vec3Sub(object.goal, object.pos);
    const float left = RR_vec3Length(way), step = object.speed * seconds;
    if (left <= step) {
        object.pos_next = object.goal;
        object.vel = {};
        object.motion = ObjectMotion::STANDS;
        return;
    }
    object.vel = RR_vec3Scale(way, object.speed / left);
    object.pos_next = RR_vec3Add(object.pos, RR_vec3Scale(object.vel, seconds));
}

}  // namespace

void moveObjects(Ride& ride) {
    World& world = ride.world;
    for (const ObjectId id : byAge(world.objects)) {
        MovingObject& object = *world.objects.find(id);
        if (object.leave_step != 0 && world.step >= object.leave_step) {
            removeObject(world, id);
            continue;
        }
        object.pos = object.pos_next;
        object.turn = object.turn_next;
        if (object.motion == ObjectMotion::GOES) {
            goOn(object, world.rules.stepSeconds());
        }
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
    return object.kind >= 0 && object.kind < static_cast<int>(map.object_kinds.size()) && object.number >= 0 && object.scale >= SMALLEST && object.scale <= LARGEST &&
           isUpTo(object.pos, FARTHEST) && isUpTo(object.pos_next, FARTHEST) && isUpTo(object.goal, FARTHEST) && isUpTo(object.vel, FASTEST) && isUpTo(object.spin, FASTEST) &&
           object.speed >= 0 && object.speed <= FASTEST && isTurn(object.turn) && isTurn(object.turn_next);
}
