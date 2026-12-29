#include "game/race/patrol.hpp"

#include <algorithm>
#include <cmath>

#include "game/cars/beside_road.hpp"
#include "game/core/numbers.hpp"
#include "game/race/police.hpp"
#include "game/race/racer_info.hpp"
#include "game/race/rules.hpp"
#include "game/riders/pick.hpp"

namespace {

constexpr float PATROL_SPEED = 20;   // metres a second
constexpr float ROOM_AT_ENDS = 150;  // metres: before the ends of a road a patrol turns round
constexpr float STANDS = 1;          // metres a second: slower than that

// --- What the riding is told ---

void setTarget(Rider& cop, const Aim& target) {
    cop.orders.has_target = true;  // without a target: nobody
    cop.orders.target = target;
}

void setOff(Rider& cop) {
    cop.controls_filter = ControlsFilter::NONE;
    cop.machine.engine_off = false;
}

float patrolSpeed(const Rider& cop) { return cop.police.patrol_speed > 0 ? cop.police.patrol_speed : PATROL_SPEED; }

// The speed is one of the task and not an order, so that whatever else they are told to do isn't as slow.
void givePatrol(const World& world, Rider& cop, bool is_backward) {
    giveTask(world, cop, RideTask::PATROL, {}, 0, is_backward);
    cop.orders.task_state.speed = patrolSpeed(cop);
}

void beginPatrol(World& world, Rider& cop) {
    PoliceState& police = cop.police;
    police.duty = PoliceDuty::PATROL;
    police.chased = {};
    setOff(cop);
    setTarget(cop, {});
    givePatrol(world, cop, police.patrols_backward);
}

// Only with the brake, as when the usual ones give up.
void standThere(World& world, Rider& cop) {
    giveTask(world, cop, RideTask::NONE);
    cop.controls_filter = ControlsFilter::NO_CONTROLS;
    cop.machine.engine_off = true;
}

// After nobody, and they don't go back to a patrol either.
void beginWaiting(Rider& cop) {
    cop.police.duty = PoliceDuty::WAITING;
    cop.police.chased = {};
    cop.police.patrols = false;
    setTarget(cop, {});
}

// Beyond the finish the computer rides for nobody any more: patrols and chases end there.
bool canPatrol(const Rider& cop) { return cop.police.patrols && !cop.info.cop_finished; }
bool canChase(const Rider& cop) { return isComputersPolice(cop) && isOnRoad(cop) && !cop.info.cop_finished; }

void stopChase(World& world, Rider& cop, ChaseEnd how) {
    cop.police.last_end = how;
    if (canPatrol(cop)) {
        beginPatrol(world, cop);
        return;
    }
    beginWaiting(cop);
    standThere(world, cop);
}

// --- Which way to ride ---

// Where the road leads there, along the race.
Vec2f roadAhead(const TrackPath& path, const Rider& rider) {
    Vec2f way = RR_bezier2Tangent(path.nodeCurve(rider.info.node), RR_clampF(rider.info.t, 0, 1));
    RR_vec2Normalize(way);
    return way;
}

// Up to there patrols ride. None where the track goes round and round without a finish.
std::optional<float> endOfPatrols(const World& world, const TrackPath& path) {
    if (path.start == 0) {
        return path.path_length - ROOM_AT_ENDS;
    }
    return hasFinish(world.rules.mode) ? std::optional(finishDist(path, world.rules.mode) - ROOM_AT_ENDS) : std::nullopt;
}

// Does `task` in that direction, and first turns round if they look the other way. Whatever else a mod has them do meanwhile
// stays.
void rideOn(Ride& ride, Rider& cop, RideTask task, const Aim& aim, bool goes_backward) {
    constexpr float TURNED = 0.9f;        // the cosine of the angle to the road at which they have turned round
    constexpr float WRONG_WAY = -0.3f;    // and at which they have to
    const RiderOrders& orders = cop.orders;
    if (orders.task != RideTask::NONE && orders.task != RideTask::TURN_ROUND && orders.task != task) {
        return;
    }
    const float along = RR_vec2Dot(RR_vec3ToVec2(cop.machine.forward_axis), roadAhead(ride.path, cop)) * (goes_backward ? -1.0f : 1.0f);
    const bool is_right_way = along > (orders.task == RideTask::TURN_ROUND ? TURNED : WRONG_WAY);
    const RideTask next = is_right_way ? task : RideTask::TURN_ROUND;
    if (orders.task == next && orders.is_backward == goes_backward) {
        return;
    }
    // A turn is always to the other way than now, and what they did before goes on after it.
    const bool now_backward = is_right_way ? goes_backward : !goes_backward;
    if (task == RideTask::PATROL) {
        givePatrol(ride.world, cop, now_backward);
    } else {
        giveTask(ride.world, cop, task, aim, 0, now_backward);
    }
    if (!is_right_way) {
        giveTask(ride.world, cop, RideTask::TURN_ROUND, {}, 0, goes_backward);
    }
}

void patrolOn(Ride& ride, Rider& cop) {
    PoliceState& police = cop.police;
    if (!canPatrol(cop)) {
        beginWaiting(cop);
        standThere(ride.world, cop);
        return;
    }
    const float dist = trackPosOf(ride.world, cop).dist;
    if (police.patrols_backward) {
        police.patrols_backward = ride.path.start != 0 || !(dist < ROOM_AT_ENDS);
    } else {
        const std::optional<float> end = endOfPatrols(ride.world, ride.path);
        police.patrols_backward = end && dist > *end;
    }
    rideOn(ride, cop, RideTask::PATROL, {}, police.patrols_backward);
}

void chaseOn(Ride& ride, Rider& cop) {
    constexpr float LOOK_AHEAD = 1.5f;  // seconds
    constexpr float BESIDE = 5;         // metres: nearer than that nobody turns round
    World& world = ride.world;
    const Rider* const chased = world.riders.find(cop.police.chased);
    if (chased == nullptr || !chased->info.racing || cop.info.cop_finished) {
        stopChase(world, cop, chased != nullptr && chased->info.busted ? ChaseEnd::CAUGHT : ChaseEnd::LOST);
        return;
    }
    const float most = world.rules.police.chase_seconds;
    cop.police.chase_time += ride.length.seconds;
    if (most > 0 && cop.police.chase_time >= most) {
        stopChase(world, cop, ChaseEnd::GAVE_UP);
        return;
    }
    // Where that one will be in a moment: whoever comes towards them is soon behind.
    const float speed = RR_vec2Dot(RR_vec3ToVec2(chased->machine.body.vel), roadAhead(ride.path, *chased));
    const float gap = gapAlong(ride.path, trackPosOf(world, cop).dist, trackPosOf(world, *chased).dist) + LOOK_AHEAD * speed;
    const bool goes_backward = std::fabs(gap) > BESIDE ? gap < 0 : cop.orders.is_backward;
    rideOn(ride, cop, RideTask::CHASE, {.kind = AimKind::RIDER, .rider = cop.police.chased}, goes_backward);
}

// --- Coming to the road ---

// From where no player sees them come: as far ahead as the original's traffic comes, or a little behind.
bool isSeen(const World& world, const TrackPath& path, float dist) {
    constexpr float AHEAD = 300;
    constexpr float BEHIND = 60;
    for (const auto [id, rider] : world.riders) {
        if (!isSomebodys(rider) || !rider.is_active) {
            continue;
        }
        const float gap = gapAlong(path, trackPosOf(world, rider).dist, dist);
        if (gap > -BEHIND && gap < AHEAD) {
            return true;
        }
    }
    return false;
}

bool isRoadFree(const World& world, const TrackPath& path, const Rider& cop, float dist) {
    constexpr float RIDER_ROOM = 20;
    constexpr float VEHICLE_ROOM = 40;
    const bool is_rider_near = std::ranges::any_of(world.race.order, [&](const TrackPos& place) {
        const Rider* const other = world.riders.find(place.rider);
        return other != nullptr && other != &cop && other->is_active && std::fabs(gapAlong(path, dist, place.dist)) < RIDER_ROOM;
    });
    const bool is_vehicle_near = std::ranges::any_of(world.race.traffic, [&](VehicleId id) {
        const Vehicle* const vehicle = world.vehicles.find(id);
        const bool is_elsewhere = vehicle != nullptr && vehicle->is_free && !vehicle->state.beside.is_on_road;
        return vehicle != nullptr && !is_elsewhere && std::fabs(gapAlong(path, dist, vehicle->dist)) < VEHICLE_ROOM + vehicle->length;
    });
    return !is_rider_near && !is_vehicle_near;
}

// Whoever has crashed on patrol is there already, and must not vanish or come back before a player's eyes.
std::optional<float> freePlace(const Ride& ride, const Rider& cop) {
    constexpr float STEP = 10;
    constexpr int MOST_STEPS = 10;
    std::optional<float> seen;
    for (int i = 0; i <= MOST_STEPS; i++) {
        const std::optional<float> place = standingPlaceFrom(ride.path, cop.police.call_dist + STEP * static_cast<float>(i));
        if (!place || !isRoadFree(ride.world, ride.path, cop, *place)) {
            continue;
        }
        if (!isSeen(ride.world, ride.path, *place)) {
            return place;
        }
        seen = seen ? seen : place;
    }
    return cop.is_active ? std::nullopt : seen;
}

void comeIfPossible(Ride& ride, Rider& cop) {
    PoliceState& police = cop.police;
    if (police.duty != PoliceDuty::PATROL) {
        const std::optional<float> place = standingPlaceFrom(ride.path, police.call_dist);
        if (place && comeToRoadside(ride, cop, *place)) {
            police.is_called = false;
        }
        return;
    }
    const std::optional<float> place = freePlace(ride, cop);
    if (place && comeRiding(ride, cop, *place, patrolSpeed(cop), police.patrols_backward)) {
        police.is_called = false;
        beginPatrol(ride.world, cop);
    }
}

void lieThere(Ride& ride, Rider& cop) {
    PoliceState& police = cop.police;
    if (police.duty == PoliceDuty::CHASE) {
        police.last_end = ChaseEnd::CRASHED;
        police.duty = police.patrols ? PoliceDuty::PATROL : PoliceDuty::WAITING;
        police.chased = {};
        setTarget(cop, {});
        giveTask(ride.world, cop, RideTask::NONE);
    }
    const float own_dist = trackPosOf(ride.world, cop).dist;
    if (police.patrols && cop.machine.crash_timer > ride.world.rules.police.back_after && !isSeen(ride.world, ride.path, own_dist)) {
        police.is_called = true;
        police.call_dist = std::min(own_dist, endOfPatrols(ride.world, ride.path).value_or(own_dist));
    }
}

// Than those that whoever waits has.
bool hasOtherTask(const RiderOrders& orders) { return orders.task != RideTask::NONE && orders.task != RideTask::STOP; }

}  // namespace

// --- For mods ---

RiderId callPolice(World& world, const PoliceCall& call) {
    constexpr float FINISH_GAP = 50;
    const TrackKind* const track = world.content.tracks.find(world.track);
    if (track == nullptr || !track->path || track->path->nodes.empty() || !world.race.is_set_up || !(std::fabs(call.dist) <= FARTHEST_ORDER)) {
        return {};
    }
    const float dist = std::max(call.dist, 0.0f);
    const bool is_beyond_finish = hasFinish(world.rules.mode) && dist > finishDist(*track->path, world.rules.mode) - FINISH_GAP;
    if (is_beyond_finish || !standingPlaceFrom(*track->path, dist)) {
        return {};
    }
    RiderId id;
    for (const auto [other, rider] : world.riders) {
        const bool fits = (!call.profile || rider.character.profile == *call.profile) && (!call.bike || rider.bike == *call.bike);
        if (isComputersPolice(rider) && isFree(world, rider) && fits) {
            id = other;
            break;
        }
    }
    if (!id) {
        id = call.profile ? addPoliceRider(world, *call.profile) : addPoliceRider(world);
    }
    Rider* const cop = world.riders.find(id);
    if (cop == nullptr) {
        return {};
    }
    if (call.bike) {
        cop->bike = *call.bike;  // of a new one, or it was that already
    }
    forgetDuty(world, *cop);
    PoliceState& police = cop->police;
    police.duty = call.duty;
    police.patrols = call.duty == PoliceDuty::PATROL;
    police.patrols_backward = call.is_backward;
    police.patrol_speed = call.speed;
    police.is_called = true;
    police.call_dist = dist;
    return id;
}

bool startChase(World& world, Rider& cop, RiderId rider) {
    const Rider* const wanted = world.riders.find(rider);
    if (!canChase(cop) || wanted == nullptr || !wanted->info.racing) {
        return false;
    }
    // A script may say it again in each step: then their time begins anew, and they ride on.
    const bool is_new = cop.police.duty != PoliceDuty::CHASE || !(cop.police.chased == rider);
    cop.police.duty = PoliceDuty::CHASE;
    cop.police.chased = rider;
    cop.police.chase_time = 0;
    setOff(cop);
    setTarget(cop, {.kind = AimKind::RIDER, .rider = rider});
    if (is_new) {
        giveTask(world, cop, RideTask::NONE, {}, 0, cop.orders.is_backward);  // the next step knows the way: chaseOn()
    }
    return true;
}

bool startChase(World& world, Rider& cop) {
    if (!canChase(cop)) {
        return false;
    }
    if (cop.police.duty == PoliceDuty::NONE && cop.controls_filter == ControlsFilter::NONE) {
        return true;  // a script may say it again in each step
    }
    const SirenChoice siren = cop.police.siren;
    forgetDuty(world, cop);
    cop.police.siren = siren;
    cop.police.chase_time = 0;
    setOff(cop);
    return true;
}

void endChase(World& world, Rider& cop) {
    PoliceState& police = cop.police;
    if (!isComputersPolice(cop) || !isOnRoad(cop) || isCalm(cop)) {
        return;
    }
    police.last_end = ChaseEnd::CALLED_OFF;
    police.chase_time = 0;
    if (canPatrol(cop)) {
        beginPatrol(world, cop);
        return;
    }
    beginWaiting(cop);
    const bool stands_already = cop.controls_filter != ControlsFilter::NONE;
    giveTask(world, cop, stands_already ? RideTask::NONE : RideTask::STOP, {}, 0, cop.orders.is_backward);
}

RiderId chasedBy(const World& world, const Rider& cop) {
    if (!canChase(cop)) {
        return {};
    }
    if (cop.police.duty != PoliceDuty::NONE) {
        return cop.police.chased;
    }
    const RaceState& race = world.race;
    const auto front = static_cast<std::size_t>(race.front);
    const Rider* const first = front < race.order.size() ? world.riders.find(race.order[front].rider) : nullptr;
    const bool is_out = cop.controls_filter == ControlsFilter::NONE && race.phase == RacePhase::RACING;
    return is_out && first != nullptr && first->info.racing ? first->machine.racer : RiderId();
}

// --- Every step ---

void followDuty(Ride& ride, Rider& cop) {
    if (ride.path.nodes.empty()) {
        return;
    }
    if (cop.police.is_called) {
        comeIfPossible(ride, cop);
        return;
    }
    if (cop.police.duty == PoliceDuty::NONE || !cop.is_active) {
        return;
    }
    if (!cop.orders.has_target) {
        // A mod has taken its own back, or that one is gone.
        setTarget(cop, cop.police.duty == PoliceDuty::CHASE ? Aim{.kind = AimKind::RIDER, .rider = cop.police.chased} : Aim());
    }
    if (cop.machine.tumbling) {
        lieThere(ride, cop);
    } else if (cop.police.duty == PoliceDuty::CHASE) {
        chaseOn(ride, cop);
    } else if (cop.police.duty == PoliceDuty::PATROL) {
        patrolOn(ride, cop);
    } else if (cop.controls_filter == ControlsFilter::NONE && cop.machine.body.speed < STANDS && !hasOtherTask(cop.orders)) {
        standThere(ride.world, cop);  // endChase() had them stop
    }
}

void forgetDuty(World& world, Rider& cop) {
    const PoliceState before = cop.police;
    PoliceState& now = cop.police;
    now = {};
    now.chase_time = before.chase_time;
    now.siren_time = before.siren_time;
    now.is_siren_on = before.is_siren_on;
    if (before.duty != PoliceDuty::NONE) {
        cop.orders.has_target = false;
        cop.orders.target = {};
        giveTask(world, cop, RideTask::NONE);
    }
}
