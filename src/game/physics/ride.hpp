// What the functions of the physics are given besides the thing they move.
#pragma once

#include <cstdint>
#include <optional>
#include <vector>

#include "game/physics/ground.hpp"
#include "game/physics/handling.hpp"
#include "game/physics/n64_jumps.hpp"
#include "game/physics/step_length.hpp"
#include "game/race/track_path.hpp"
#include "game/world.hpp"

// Something that happened, for sounds, sparks, messages and the rumble. It never changes the race: whoever
// shows it uses its own random numbers, not the World's. In the original, sparks take numbers from the same
// row as the race, but only near a camera; so there the race depends on who is looking.
enum class RideEventKind : std::uint8_t {
    HIT_GROUND,    // a bike's body or frame hits the ground: once a step, `strength` is the hardest impulse
    HIT_DEBRIS,    // where that was: sparks, or what the surface is made of; also a wheel that lands in water
    SCRAPE,        // the bike lies or slides there on its body or frame: the same, and a sound
    WHEELS_LAND,   // hard enough to be heard; `strength` as in HIT_GROUND
    TIRE_SMOKE,
    WHEEL_SPRAY,   // what a wheel throws up; `strength` is how likely that was in each of the original's frames
    TAKE_OFF,      // no part of the bike is near the ground any more
    LAND,          // it is again; `strength` is how many seconds it was in the air
    RIDER_IMPACT,  // a rider hits the ground: once a step, `strength` is the hardest impulse; heard from 50 on
    RIDER_SPRAY,   // what he throws up there, at his feet or his head
    RIDER_THROWN_OFF,  // he comes off his bike; `other` started it, or he himself
    // The collisions: one in every step in which the two touch, and for each wall. `strength` is the hardest
    // impulse. From HARD_HIT on (100, see collisions.hpp) the original's controller shakes. It makes no sound
    // below 200 for two bikes and 300 for walls and objects.
    BIKES_TOUCH,
    HIT_WALL,      // a bike; above HARD_HIT it crashes, below it slides along
    HIT_OBJECT,    // a bike, something that stands around: `object_kind`
    HIT_RIDER,     // a bike, `other`'s body
    HOP,           // a bike was thrown over what it hit
    WALL_SPARKS,   // a bike's middle scrapes along a wall or an object
    RIDER_HIT_WALL,  // his body, also while he is on the bike
    RIDER_HIT_OBJECT,
    HIT_VEHICLE,   // a bike, a car or another `vehicle`
    RIDER_HIT_VEHICLE,  // their body
    ROADKILL,      // the same harder than HARD_HIT, and they are off the bike
    // People on foot: `person`. Whoever falls stays down, so only one of the last three comes for each, and only once.
    HIT_PERSON,    // a bike, somebody who stands or walks: in every step in which the two touch
    PERSON_STRUCK,        // `rider`'s blow lands on them, also if they lie there already; `strength` is its damage
    PERSON_KNOCKED_DOWN,  // that blow, or an earlier one, threw them down
    PERSON_RUN_OVER,      // `rider` did it: with their body, or a bike did that they ride or, by crashing it, are to blame for
    PERSON_HIT_BY_VEHICLE,  // nobody's fault: `rider` is empty
    RIDERS_TOUCH,
    KNOCKED_OUT,   // he has no health left: `other` hit him, or rode the bike that landed on him
    CRASH,         // `other` is to blame, if anyone
    SLIDE_START,
    SLIDE_SAVED,
    WHEELIE,
    ROTATION,      // stunts; `strength` is the angle in degrees
    ENDO,
    BARREL_ROLL,
    PUT_BACK,      // on the road, somewhere else
    SHORTCUT,      // `strength` is the part of the race that he has skipped by now: 0.01, 0.025 or 0.05
    FINISH,
    DRAMATIC_FINISH,  // among the first three while his bike tumbles; FINISH comes before it
    WRECKED,       // his bike is beyond repair: he is out of the race
    // The fights. `weapon` and `move` are what it was done with. `other` did it.
    ATTACK_SWING,  // `rider` lets go: his arm comes down
    BLOW,          // it lands on a rider; `strength` is the health it takes, `knocks_out` whether that was all of it
    STUNNED,       // for `strength` seconds; the BLOW comes before it
    BLINDED,
    BIKE_KICKED,   // it lands on the bike; `strength` as in BIKES_TOUCH
    WHEEL_JAMMED,  // the weapon is in the front wheel; `strength` is how fast the bike was
    BLOW_ON_THING,  // `rider`'s own blow is stopped by a wall, an object or a vehicle
    WEAPON_STOLEN,  // out of his hand
    WEAPON_SELECTED,
    PICKED_UP,     // from the road: `pickup`
    // The police: `rider` is one of them.
    COP_COMES,     // the computer brings them to the roadside, where they wait, or by a mod's word to the road on patrol
    COP_NEAR,      // one of the computer's is within 3 m of `other`, whom they are after: in every step. Then the original has them shout
    COP_SHOUT,     // whoever presses the button, mostly a player
    SIREN_ON,      // of their bike: wantsSiren() in race/police.hpp
    SIREN_OFF,
    BUSTED,        // by `other`: he is out of the race
    TAGGED,        // he is it now
    // Cars that a mod has taken over (game/cars): `vehicle`, and nobody in `rider`. `strength` is in metres a second here: how much
    // speed it took. Each comes once a step at most, for the hardest one; what only scrapes along sends nothing.
    VEHICLE_HIT_THING,  // a wall, or something that stands around: `object_kind`
    VEHICLES_CRASH,     // `other_vehicle`: another free one, or one of the traffic
    VEHICLE_LANDS,      // hard, after a jump or as it rolls over
    TIRES_SLIDE,        // in every step in which they do: how fast, and on what `surface`
};
constexpr int RIDE_EVENT_KIND_COUNT = 62;

struct RideEvent {
    RideEventKind kind;
    RiderId rider = {};
    RiderId other = {};
    PersonId person = {};
    Vec3f place = {};
    Vec3f velocity = {};
    Vec3f normal = {};  // of the ground there, or of what was hit: towards `rider`
    Surface surface = Surface::NONE;
    float strength = 0;
    int object_kind = -1;  // in WorldMap::object_kinds
    VehicleId vehicle = {};
    VehicleId other_vehicle = {};  // that hit `vehicle`, or was hit by it
    ObjectId object = {};          // what a mod has put there, if it was that. `object_kind` is its kind then
    Weapon weapon = Weapon::NONE;
    AttackMove move = AttackMove::NONE;
    bool knocks_out = false;
    std::optional<PickupKind> pickup = {};
    bool is_silent = false;   // the original has a sound for this kind of event, but not for this one
    float body_strength = 0;  // BLOW_ON_THING: what `strength` is for the weapon, for the rider's own body
};

struct Ride {
    World& world;
    const TrackPath& path;  // the track's; empty if it has none
    Ground ground;
    StepLength length;
    HandlingRates handling;
    JumpRates jumps;
    std::vector<RideEvent>& events;

    Ride(World& race, const WorldMap& map, const StepLength& step_length, std::vector<RideEvent>& new_events)
        : world(race), path(pathOf(race)), ground{map, race.content.ride_tuning.surfaces}, length(step_length),
          handling(handlingRates(race.rules)), jumps(jumpRates(race.rules)), events(new_events) {}

    const RideTuning& tuning() const { return world.content.ride_tuning; }
    const LevelTuning& level() const { return tuning().levels[world.rules.level]; }
    // The row that whatever happens to this rider takes its numbers from.
    Random& randomOf(RiderId id) {
        Rider* const rider = world.rules.has_own_randoms ? world.riders.find(id) : nullptr;
        return rider != nullptr ? rider->random : world.random;
    }
    bool has(OriginalBug bug) const { return world.bugs.has(bug); }
    void send(const RideEvent& event) { events.push_back(event); }

private:
    static const TrackPath& pathOf(const World& world) {
        static const TrackPath NO_PATH;
        const TrackKind* const track = world.content.tracks.find(world.track);
        return track != nullptr && track->path ? *track->path : NO_PATH;
    }
};
