// Things that mods put into a race and that can move there: a cow that crosses the road, a barrel that is kicked away, a tornado. The
// original has none: what stands beside its roads never moves (placed_object.hpp). Plain data in the World, the same on every PC.
#pragma once

#include <cstdint>

#include "core/text_id.hpp"
#include "game/core/quat.hpp"
#include "game/core/vec.hpp"
#include "game/object_id.hpp"

struct Ride;
struct World;
struct WorldMap;

enum class ObjectMotion : std::uint8_t {
    STANDS,  // where it is, whatever hits it
    GOES,    // on its way to `goal`, whatever hits it
    LOOSE,   // it falls, rolls and flies, and whoever hits it pushes it away
};
constexpr int OBJECT_MOTION_COUNT = 3;

struct MovingObject {
    int kind = 0;    // in WorldMap::object_kinds
    int number = 0;  // how many came before it in this race
    float scale = 1;
    ObjectMotion motion = ObjectMotion::STANDS;
    bool is_solid = true;  // else everybody goes through it

    Vec3f pos, pos_next;  // of its foot, in metres
    Quat turn, turn_next;
    Vec3f vel;   // metres a second
    Vec3f spin;  // radians a second, along the axis that it turns about

    // --- GOES ---
    Vec3f goal;
    float speed = 0;                // metres a second
    bool stays_on_ground = true;    // it follows the ground on its way; else it goes straight there through the air
    bool turns_to_goal = true;      // it looks where it goes

    std::uint32_t leave_step = 0;  // World::step when it is gone by itself; 0: never
    // Of its model, from its file. Empty: the one that always runs, if there is one.
    TextId animation;
    std::uint32_t animation_step = 0;  // World::step when that began
};

// `kind` is a number in WorldMap::object_kinds, `heading` in radians. It stands there.
ObjectId addObject(World& world, int kind, const Vec3f& pos, float heading);
void removeObject(World& world, ObjectId id);
// It goes there in a straight line and stands then.
void sendObject(MovingObject& object, const Vec3f& goal, float speed);

// Every step, once all others have moved.
void moveObjects(Ride& ride);

// Whether another PC may send this.
bool isWhole(const MovingObject& object, const WorldMap& map);
