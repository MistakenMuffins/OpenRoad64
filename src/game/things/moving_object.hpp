// Things that mods put into a race and that can move there: a cow on the road, a barrel, whatever the mod makes of it. The
// original has none: what stands beside its roads never moves (placed_object.hpp). Plain data in the World, the same on every PC.
#pragma once

#include <cstdint>

#include "core/text_id.hpp"
#include "game/core/quat.hpp"
#include "game/core/vec.hpp"
#include "game/object_id.hpp"
#include "game/object_lights.hpp"
#include "game/rider_id.hpp"
#include "game/things/thing_pieces.hpp"

struct Ride;
struct World;
struct WorldMap;

constexpr std::uint32_t NO_THING = 0xffffffff;
constexpr float MOST_GRAVITY = 10;

struct MovingObject {
    int kind = 0;    // in WorldMap::object_kinds
    int number = 0;  // how many came before it in this race
    float scale = 1;
    bool is_solid = true;   // else everybody goes through it
    // It falls, bounces and rolls, and whoever hits it pushes it away. Else it moves exactly as `vel` and `spin` say, whatever is in
    // its way: that is up to the mod.
    bool is_loose = false;
    float gravity = 1;  // times the usual, for a loose one

    bool needs_ground = false;  // its first step puts it on the ground, wherever that is
    std::uint32_t taken_thing = NO_THING;  // what it was before a mod took it, in RoadThings::standing: see taken_things.hpp
    LightRules lights;

    Vec3f pos, pos_next;  // of its foot, in metres
    Quat turn, turn_next;
    Vec3f vel;   // metres a second
    Vec3f spin;  // radians a second, along the axis that it turns about
    float still_seconds = 0;  // for so long a loose one has lain still. Then it rests, until something moves it

    // Of its model, from its file. Empty: the one that always runs, if there is one.
    TextId animation;
    std::uint32_t animation_step = 0;  // World::step when that began
    float animation_start = 0;     // seconds of it that are left out
    float animation_speed = 1;     // times as fast as it is made
    bool animation_stays = false;  // at its end, instead of beginning again

    int skin = NO_SKIN;  // of a rider or somebody on foot: their clothes, as in RiderFigure
    RiderId rider;       // whose body or bike this is while they are off it: see leaveBike(). It is gone when they are on it again
    static constexpr int NO_SKIN = -1;

    PieceMask hidden_pieces = 0;  // of its model
    // Of one that has only some pieces, see showOnly(): their middle in the model, which is the object's own place, and how large
    // they are together, in metres. All 0: it is the whole model.
    Vec3f pieces_middle, pieces_size;
    bool isInPieces() const { return pieces_size.x > 0; }
};

// `kind` is a number in WorldMap::object_kinds, `heading` in radians. It stands there.
ObjectId addObject(World& world, int kind, const Vec3f& pos, float heading);
void removeObject(World& world, ObjectId id);

// Every step, once all others have moved.
void moveObjects(Ride& ride);

// Whether another PC may send this.
bool isWhole(const MovingObject& object, const WorldMap& map);
