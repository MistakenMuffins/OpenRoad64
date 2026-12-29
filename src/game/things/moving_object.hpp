// Things that mods put into a race and that can move there: a cow on the road, a barrel, whatever the mod makes of it. The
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

struct MovingObject {
    int kind = 0;    // in WorldMap::object_kinds
    int number = 0;  // how many came before it in this race
    float scale = 1;
    bool is_solid = true;   // else everybody goes through it
    // It falls, bounces and rolls, and whoever hits it pushes it away. Else it moves exactly as `vel` and `spin` say, whatever is in
    // its way: that is up to the mod.
    bool is_loose = false;

    Vec3f pos, pos_next;  // of its foot, in metres
    Quat turn, turn_next;
    Vec3f vel;   // metres a second
    Vec3f spin;  // radians a second, along the axis that it turns about

    // Of its model, from its file. Empty: the one that always runs, if there is one.
    TextId animation;
    std::uint32_t animation_step = 0;  // World::step when that began
};

// `kind` is a number in WorldMap::object_kinds, `heading` in radians. It stands there.
ObjectId addObject(World& world, int kind, const Vec3f& pos, float heading);
void removeObject(World& world, ObjectId id);

// Every step, once all others have moved.
void moveObjects(Ride& ride);

// Whether another PC may send this.
bool isWhole(const MovingObject& object, const WorldMap& map);
