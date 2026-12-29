#include "game/race/police.hpp"

#include <algorithm>
#include <cmath>
#include <optional>

#include "game/cars/beside_road.hpp"
#include "game/core/angles.hpp"
#include "game/core/numbers.hpp"
#include "game/physics/bike_contacts.hpp"
#include "game/physics/rider_step.hpp"
#include "game/race/patrol.hpp"
#include "game/race/race.hpp"
#include "game/race/racer_info.hpp"
#include "game/race/rules.hpp"
#include "game/race/score.hpp"
#include "game/race/spawn_plan.hpp"
#include "game/riders/cpu_rider.hpp"
#include "game/riders/pick.hpp"
#include "game/traffic/spawn.hpp"

namespace {

// On a circuit the way goes on after the end of the first round. The original has no police there.
int lapAt(const TrackPath& path, float dist) {
    if (path.start == 0 || !(path.lap_length > 0) || !(dist > path.path_length)) {
        return 0;
    }
    return static_cast<int>(std::ceil((dist - path.path_length) / path.lap_length));
}

float distInLap(const TrackPath& path, float dist) { return dist - static_cast<float>(lapAt(path, dist)) * path.lap_length; }

// In their lane, instead of at the roadside.
struct Riding {
    float speed = 0;
    bool is_backward = false;
};

bool place(Ride& ride, Rider& rider, float dist, const Riding* riding);

void comesOut(Ride& ride, Rider& cop) {
    cop.is_active = true;
    cop.police.chase_time = 0;
    ride.send({.kind = RideEventKind::COP_COMES, .rider = cop.machine.racer, .place = cop.machine.body.pos});
}

// Comes as if no mod had ever told them anything.
bool comeAsUsual(Ride& ride, Rider& cop, float dist) {
    if (!comeToRoadside(ride, cop, dist)) {
        return false;
    }
    forgetDuty(ride.world, cop);
    return true;
}

}  // namespace

bool isFree(const World& world, const Rider& rider) {
    const PoliceRules& rules = world.rules.police;
    const PoliceState& police = rider.police;
    if (police.is_called || (police.patrols && rider.is_active)) {
        return false;  // a mod's; whoever patrols comes back to it by themselves
    }
    const bool has_given_up = (rules.chase_seconds > 0 && police.chase_time >= rules.chase_seconds) || hasStopped(rider);
    return rider.info.is_cop && !rider.is_out &&
           (!rider.is_active || has_given_up || (rider.machine.tumbling && rider.machine.crash_timer > rules.back_after));
}

bool comeToRoadside(Ride& ride, Rider& cop, float dist) {
    if (!RR_racerPlaceRoadside(ride, cop, dist)) {
        return false;
    }
    cop.controls_filter = ControlsFilter::WAIT_FOR_LEADER;
    cop.machine.engine_off = true;
    comesOut(ride, cop);
    return true;
}

bool comeRiding(Ride& ride, Rider& cop, float dist, float speed, bool is_backward) {
    const Riding riding = {speed, is_backward};
    if (!place(ride, cop, dist, &riding)) {
        return false;
    }
    cop.controls_filter = ControlsFilter::NONE;
    cop.machine.engine_off = false;
    comesOut(ride, cop);
    return true;
}

// --- Along the track ---

void planPolice(Ride& ride) {
    constexpr float FIRST = 333;  // metres that the leading player has ridden, and up to SPREAD more
    constexpr float SPREAD = 150;
    World& world = ride.world;
    const float length = ride.path.path_length;
    const auto count = static_cast<unsigned>(wholePart(length * 0.001f * world.rules.police.per_km));
    world.race.police_plan = spreadOver(length, count, FIRST, SPREAD, world.random);
}

void spawnPolice(Ride& ride, float leader_dist) {
    RR_eventRepeat(ride.world.race.police_plan, leader_dist, [&] { RR_copSpawn(ride, ride.world.rules.police.ahead + leader_dist); });
}

void RR_copSpawn(Ride& ride, float dist) {
    for (auto [id, rider] : ride.world.riders) {
        if (isFree(ride.world, rider)) {
            comeAsUsual(ride, rider, dist);
            return;
        }
    }
}

bool RR_racerPlaceRoadside(Ride& ride, Rider& rider, float dist) { return place(ride, rider, dist, nullptr); }

namespace {

bool place(Ride& ride, Rider& rider, float dist, const Riding* riding) {
    constexpr float TOWARDS_ROAD = 0.17453292f;  // 10 degrees
    const TrackPath& path = ride.path;
    RacerInfo& info = rider.info;
    Bike& bike = rider.machine;
    const BikeKind* const kind = ride.world.content.bikes.find(rider.bike);
    if (kind == nullptr) {
        return false;
    }
    RR_riderReset(rider.body);
    RR_racerInfoReset(path, info);
    int node = 0;
    float t = 0;
    RR_racerInfoPlaceAt(path, distInLap(path, dist), info, node, t);
    RR_racerInfoAdvance(path, info, node, t);
    info.lap = hasFinish(ride.world.rules.mode) ? lapAt(path, dist) : 0;
    trackPosOf(ride.world, rider).dist = RR_racerInfoDist(ride, rider);
    const auto node_at = [&](int number) -> const PathNode& { return path.nodes[static_cast<std::size_t>(number)]; };
    const bool is_at_junction = node_at(node + 2).type != RoadNodeType::POINT && node_at(node).type != RoadNodeType::POINT;
    constexpr float ROOM = 5;  // metres before and behind them to a free car
    if (is_at_junction || (node_at(node + 1).flags & RoadNode::NO_PLACING) != 0 || isFreeCarOn(ride.world, path, {.dist = info.node_dist + t * info.node_length, .half_length = ROOM})) {
        return false;
    }
    const Bezier2 curve = path.nodeCurve(node);
    const Vec2f tangent = RR_bezier2Tangent(curve, t);
    const Vec2f normal = RR_bezier2Normal(curve, t);
    float offset = static_cast<float>(node_at(node).right_width) * 0.15f + 0.5f;
    if (riding != nullptr) {
        const float side = riding->is_backward ? -roadWidth(node_at(node).left_width) : roadWidth(node_at(node).right_width);
        offset = RR_clampF(side * 0.5f, -LANE_OFFSET, LANE_OFFSET);
    }
    Vec2f pos = RR_bezier2Point(curve, t);
    pos.x -= offset * normal.x;
    pos.y -= offset * normal.y;
    RR_bikeReset(ride, bike, *kind);
    const float along = RR_angleWrap(RR_atan2Fast(tangent.y, tangent.x));
    if (riding != nullptr) {
        RR_bikePlace(ride, bike, pos, riding->is_backward ? RR_angleWrap(along + PI) : along, riding->speed, roadSearchHeight(path, ride.ground, node, t));
    } else {
        RR_bikePlace(ride, bike, pos, RR_angleWrap(along + TOWARDS_ROAD), 0);
    }
    RR_bikeRiderGetOn(ride, rider);
    if (rider.control == RiderControl::COMPUTER) {
        CpuRider self(ride, rider);
        RR_cpuReset(self);
    }
    RR_racerPathReset(rider);
    rider.path.node = info.node;
    rider.path.seg = RR_pathSegOfNode(info.node);
    Vec2f out;
    RR_pathCross(path, RR_vec3ToVec2(bike.body.pos), rider.path.seg, rider.path.offset, rider.path.t, out, rider.path.normal);
    return true;
}

}  // namespace

// --- Players as the police ---

bool isPoliceBike(const TextId& bike) { return bike.text().starts_with("base:bike_police"); }

RiderFigure policeFigure(const RiderFigure& figure) {
    constexpr int MEN = 2;
    constexpr int WOMEN = 3;
    int number = 0;
    while (number < ORIGINAL_SKIN_COUNT - 1 && !(originalFigure(number) == figure)) {
        number++;
    }
    if (number >= FIRST_POLICE_SKIN) {
        return figure;
    }
    const int within = number % SKINS_PER_RANGE;
    return originalFigure(FIRST_POLICE_SKIN + (figure.is_woman ? MEN + within % WOMEN : within % MEN));
}

void dressPolice(const World& world, Rider& rider) {
    static const TextId SPORTS_BIKE = *TextId::parse("base:bike_police_sport");
    if (!modeRules(world).player_is_cop) {
        return;
    }
    if (!isPoliceBike(rider.bike) && world.content.bikes.find(SPORTS_BIKE) != nullptr) {
        rider.bike = SPORTS_BIKE;
    }
    rider.figure = policeFigure(rider.figure);
}

// --- Every step ---

namespace {

// From RR_sfxSiren in the decomp's src/audio/sfx.c.
void updateSiren(Ride& ride, Rider& cop) {
    PoliceState& police = cop.police;
    police.siren_time = std::max(police.siren_time - ride.length.seconds, 0.0f);
    const bool is_on = cop.is_active && cop.info.is_cop && wantsSiren(cop);
    if (is_on != police.is_siren_on) {
        police.is_siren_on = is_on;
        ride.send({.kind = is_on ? RideEventKind::SIREN_ON : RideEventKind::SIREN_OFF, .rider = cop.machine.racer, .place = cop.machine.body.pos});
    }
}

// From RR_sfxCopShout in the same file.
void tellIfNear(Ride& ride, const Rider& cop) {
    constexpr float NEAR = 3;
    const Rider* const target = ride.world.riders.find(cop.cpu.near_target);
    if (target != nullptr && !(RR_vec2Distance(RR_vec3ToVec2(target->machine.body.pos), RR_vec3ToVec2(cop.machine.body.pos)) > NEAR)) {
        ride.send({.kind = RideEventKind::COP_NEAR, .rider = cop.machine.racer, .other = target->machine.racer, .place = cop.machine.body.pos});
    }
}

void chaseOn(Ride& ride, Rider& cop) {
    const float most = ride.world.rules.police.chase_seconds;
    if (cop.controls_filter != ControlsFilter::NONE) {
        return;
    }
    cop.police.chase_time += ride.length.seconds;
    if (most > 0 && cop.police.chase_time >= most) {
        cop.controls_filter = ControlsFilter::NO_CONTROLS;  // only the brake
        cop.machine.engine_off = true;
    }
}

// The next one in the race, before or behind them.
Rider* nextRacer(World& world, const Rider& rider) {
    const std::vector<TrackPos>& order = world.race.order;
    const int count = static_cast<int>(order.size());
    for (int away = 1; away < count; away++) {
        for (const int place : {rider.order - away, rider.order + away}) {
            Rider* const other = place >= 0 && place < count ? world.riders.find(order[static_cast<std::size_t>(place)].rider) : nullptr;
            if (other != nullptr && other->info.racing) {
                return other;
            }
        }
    }
    return nullptr;
}

// The original has no police where points or a game of tag decide. Here they don't play along: their points would end the race,
// and nobody could get at one of them who is it but not out yet. Nor at somebody whom they have busted.
void keepOutOfGame(Ride& ride, Rider& rider) {
    if (isComputersPolice(rider)) {
        rider.score = 0;
    }
    if (rider.info.is_it && !rider.info.racing && !ride.world.race.is_over) {
        if (Rider* const next = nextRacer(ride.world, rider)) {
            passTag(ride, rider, *next);
        }
    }
}

}  // namespace

void stepPolice(Ride& ride) {
    for (auto [id, rider] : ride.world.riders) {
        if (isComputersPolice(rider)) {
            followDuty(ride, rider);
        }
        if (rider.is_active && isComputersPolice(rider) && !isCalm(rider)) {
            if (rider.police.duty == PoliceDuty::NONE) {
                chaseOn(ride, rider);
            }
            tellIfNear(ride, rider);
        }
        updateSiren(ride, rider);
        keepOutOfGame(ride, rider);
    }
}

void copShouts(Ride& ride, Rider& cop) {
    constexpr float SIREN_SECONDS = 5;
    constexpr float SHOUT_GAP = 3;  // the original lets them shout at most so often
    if (cop.police.siren_time <= SIREN_SECONDS - SHOUT_GAP) {
        cop.police.siren_time = SIREN_SECONDS;
    }
    ride.send({.kind = RideEventKind::COP_SHOUT, .rider = cop.body.racer, .place = cop.body.body.pos});
}

// --- By a call ---

std::optional<float> standingPlaceFrom(const TrackPath& path, float dist) {
    constexpr float STEP = 10;
    constexpr int MOST_STEPS = 50;
    for (int i = 0; i < MOST_STEPS; i++) {
        const float there = dist + STEP * static_cast<float>(i);
        if (RR_roadSpotFind(path, distInLap(path, there))) {
            return there;
        }
    }
    return std::nullopt;
}

RiderId addPolice(Ride& ride, float dist) {
    World& world = ride.world;
    if (ride.path.nodes.empty() || !world.race.is_set_up || !std::isfinite(dist)) {
        return {};
    }
    const std::optional<float> place = standingPlaceFrom(ride.path, std::max(dist, 0.0f));
    if (!place) {
        return {};
    }
    RiderId id;
    for (auto [other, rider] : world.riders) {
        if (isComputersPolice(rider) && isFree(world, rider)) {
            id = other;
            break;
        }
    }
    if (!id) {
        id = addPoliceRider(world);
        letNewRidersIn(ride);
    }
    Rider* const cop = world.riders.find(id);
    return cop != nullptr && comeAsUsual(ride, *cop, *place) ? id : RiderId();
}

void removePolice(World& world, RiderId id) {
    Rider* const cop = world.riders.find(id);
    const TrackKind* const track = world.content.tracks.find(world.track);
    if (cop == nullptr || !isComputersPolice(*cop) || track == nullptr || !track->path) {
        return;
    }
    // Back to the beginning, where those are who haven't come yet: so nobody takes them for the next rider.
    cop->is_active = false;
    cop->police.chase_time = 0;
    forgetDuty(world, *cop);
    RR_racerInfoReset(*track->path, cop->info);
}
