// What mods can have the computer's police on bikes do: patrol the road, wait whoever passes, chase one rider, and give up again.
// The original's only know how to wait until somebody has passed, and then to be after everybody.
//
// A mod's word is in PoliceState, and followDuty() makes of it what the riding needs: tasks and a target in RiderOrders. How
// they turn round, patrol and chase is in riders/tasks.hpp. Police cars are in traffic/traffic.hpp.
#pragma once

#include <optional>

#include "game/physics/ride.hpp"

// --- For mods, between two steps ---

struct PoliceCall {
    float dist = 0;  // metres along the track
    PoliceDuty duty = PoliceDuty::NONE;  // NONE: as usual at the roadside. WAITING or PATROL
    float speed = 0;                     // of a patrol; 0: as usual
    bool is_backward = false;            // the same
    std::optional<TextId> profile = {};  // a certain rider, or a certain bike
    std::optional<TextId> bike = {};
};
// One comes with the next step. On patrol they come riding, at the first place from there on that is free of traffic and that no
// player can see, or else is only free; as long as there is none they wait for it. Nobody, if there is no such place on the
// track, or nobody in the tables.
RiderId callPolice(World& world, const PoliceCall& call);

// From now on they are after that one and nobody else, for PoliceRules::chase_seconds. False if it can't be: they aren't out or
// have crashed, or that one is out of the race.
bool startChase(World& world, Rider& cop, RiderId rider);
// From now on they are as the usual ones: in the race, after everybody. Whoever rides the other way turns round first. False if they
// aren't out or have crashed.
bool startChase(World& world, Rider& cop);
// Whatever they do, they are after nobody any more. Whoever patrols goes back to it, the others stop at the roadside and wait.
void endChase(World& world, Rider& cop);

// --- How they stand ---

// They have come, and haven't crashed. Whoever was called again somewhere else, after they had stopped, doesn't count any more.
inline bool isOnRoad(const Rider& cop) { return cop.is_active && !cop.machine.tumbling && !cop.police.is_called; }

// Whom one is after now. The usual ones are after everybody: then the first who is still in the race.
RiderId chasedBy(const World& world, const Rider& cop);
// Has given up, and stands where they are until they come again somewhere else.
inline bool hasStopped(const Rider& cop) { return cop.police.duty == PoliceDuty::WAITING && cop.controls_filter == ControlsFilter::NO_CONTROLS; }

// --- Every step ---

// From stepPolice(), for each of the computer's. Nothing happens for those whom no mod has told anything.
void followDuty(Ride& ride, Rider& cop);
// As if no mod had ever told them anything.
void forgetDuty(World& world, Rider& cop);
