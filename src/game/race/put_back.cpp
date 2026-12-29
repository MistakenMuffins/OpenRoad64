#include "game/race/put_back.hpp"

#include <algorithm>
#include <cmath>

#include "game/cars/beside_road.hpp"
#include "game/core/angles.hpp"
#include "game/core/numbers.hpp"
#include "game/physics/bike_contacts.hpp"
#include "game/physics/rider_step.hpp"
#include "game/race/approach.hpp"
#include "game/race/racer_info.hpp"
#include "game/race/roam.hpp"
#include "game/race/rules.hpp"
#include "game/riders/cpu_rider.hpp"
#include "game/things/seats.hpp"

// --- Whether he has to be put back ---

namespace {

bool isInWater(const Bike& bike) {
    const auto is_wheel_on_ground = [&](WheelPlace place) { return bike.wheel[place].state != WheelState::AIR; };
    const auto is_wet = [&](BikePoint point) { return bike.obj[point].now.surface == Surface::WATER; };
    const bool front = is_wheel_on_ground(WheelPlace::FRONT);
    const bool rear = is_wheel_on_ground(WheelPlace::REAR);
    // All wheels that are on the ground are in it.
    if ((front || rear) && (!front || is_wet(BikePoint::FRONT_WHEEL)) && (!rear || is_wet(BikePoint::REAR_WHEEL))) {
        return true;
    }
    return bike.tumbling && bike.state != BikeState::AIRBORNE && is_wet(BikePoint::BODY);
}

bool needsRoad(const Ride& ride, const Rider& rider) {
    constexpr float MOST_CRASHED = 5;  // seconds, all of these
    constexpr float MOST_IN_AIR = 10;
    constexpr float MOST_OFF_PATH = 4;
    constexpr float DEEP_WATER = 0.75f;
    const World& world = ride.world;
    const Bike& bike = rider.machine;
    const bool is_player = rider.control == RiderControl::PLAYER;
    float off_path_time = 0;
    if (!modeRules(world).roams && rider.path.off_since > 0 && (!is_player || (playerCount(world) >= 2 && !isCircuit(world.rules.mode)))) {
        off_path_time = world.race.time - rider.path.off_since;
    }
    return rider.wish == StateOrder::PUT_BACK || (bike.crash_timer > MOST_CRASHED && !bike.extend_crash) || bike.airborne_timer > MOST_IN_AIR ||
           (is_player && (bike.off_world || rider.body.off_world)) || off_path_time > MOST_OFF_PATH || bike.water_depth > DEEP_WATER;
}

void leaveRaceWrecked(Ride& ride, Rider& rider) {
    RacerInfo& info = rider.info;
    // Of several players who are the police, one whose bike is broken is out, and the others go on. The original only has one, and
    // then the race is over anyway: see RR_raceIsOver.
    const bool is_one_of_several_cops =
        modeRules(ride.world).player_is_cop && info.is_cop && !info.wrecked && rider.control == RiderControl::PLAYER && playerCount(ride.world) >= 2;
    if (!info.racing && !is_one_of_several_cops && !(rider.is_beside_race && !info.wrecked)) {
        return;
    }
    info.racing = false;
    info.wrecked = true;
    rider.is_out = true;
    info.race_time += wholePart(ride.world.race.time * 100.0f);
    ride.send({.kind = RideEventKind::WRECKED, .rider = rider.machine.racer, .place = rider.machine.body.pos});
    if (rider.control == RiderControl::PLAYER && !info.is_cop && playersLeft(ride.world) == 0 && !goesOnWithoutPlayers(ride.world)) {
        ride.world.race.ends_phase = true;
    }
}

// The police have him: he lies there until he would be put back, and then the race is over. In the original's Big Game he pays now
// (RR_bustedEnter). Of several players, which the original never has together with police, all have to be out; and when somebody has
// finished, the race ends as it always does.
void endRaceBusted(Ride& ride, const Rider& rider) {
    World& world = ride.world;
    if (goesOnWithoutPlayers(world)) {
        return;
    }
    for (const auto [id, other] : world.riders) {
        if (other.control == RiderControl::PLAYER && (other.info.racing || other.info.finished)) {
            return;
        }
    }
    if (rider.control == RiderControl::PLAYER && world.race.phase == RacePhase::RACING) {
        world.race.ends_phase = true;
    }
}

}  // namespace

void RR_racerCheckRespawn(Ride& ride, Rider& rider) {
    constexpr float SINKING = 0.4f;  // a second
    constexpr float DROWNED = 1;
    Bike& bike = rider.machine;
    if (isInWater(bike)) {
        bike.water_depth += ride.length.seconds * SINKING;
    } else {
        bike.water_depth = 0;
    }
    if (bike.water_depth > DROWNED && !bike.tumbling) {
        RR_racerCrashCount(ride, bike);
        RR_bikeCrash(ride, bike);
    }
    if (!needsRoad(ride, rider)) {
        return;
    }
    if (modeRules(ride.world).roams) {
        if (rider.is_active && putBackOnNearestRoad(ride, rider) && rider.wish == StateOrder::PUT_BACK) {
            rider.wish = StateOrder::NONE;
        }
    } else if (rider.info.busted) {
        endRaceBusted(ride, rider);
    } else if (bike.health < 0) {
        leaveRaceWrecked(ride, rider);
    } else if (rider.info.racing || (rider.is_beside_race && !rider.info.wrecked)) {
        if (RR_racerPutBack(ride, rider, RR_racerPutBackDist(ride, rider), 0, false) && rider.wish == StateOrder::PUT_BACK) {
            rider.wish = StateOrder::NONE;
        }
    }
}

// --- Putting him back ---

float RR_racerPutBackDist(const Ride& ride, const Rider& rider) {
    const World& world = ride.world;
    if (rider.info.finished) {
        return 0;
    }
    if (hasOwnWay(rider.orders)) {
        // Whoever has something else to do than the race goes on where they are. Only if there is no place, a little further on.
        constexpr float WAITS = 6;    // seconds
        constexpr float FURTHER = 8;  // metres for each second after that
        return RR_maxF(rider.machine.crash_timer - WAITS, 0) * FURTHER;
    }
    const bool is_first = rider.order == 0 || (playerCount(world) >= 2 && rider.order == world.race.leader);
    return ride.level().top_speed * (is_first ? 0.1f : 0.45f) * rider.machine.crash_timer;
}

float RR_racerPutBackSpeed(const World& world, const Rider& rider) {
    constexpr float FOR_EACH_PLACE = 3.5f;
    constexpr float LAST_PLACE = 13;  // of the original's 14 riders
    const float speed = FOR_EACH_PLACE * static_cast<float>(rider.order);
    // Among more riders the last one is as fast as the original's last, and the others in between.
    const float last_place = static_cast<float>(world.race.order.size()) - 1;
    return last_place > LAST_PLACE ? speed * LAST_PLACE / last_place : speed;
}

namespace {

constexpr float RACER_GAP = 10;   // behind the one ahead
constexpr float FINISH_GAP = 20;  // before the finish

// The next rider ahead whom he would pass. The distances count from his node, which is at `node_start`.
struct NextAhead {
    float speed = 200;
    float behind_dist;  // just behind him
};

NextAhead nextAhead(const World& world, const Rider& rider, float node_start, float dist, bool is_late) {
    constexpr float BESIDE_ROAD = 8;
    const bool has_several_players = playerCount(world) >= 2;
    NextAhead next{.behind_dist = dist};
    for (int i = rider.order - 1; i >= 0; i--) {
        const TrackPos& place = world.race.order[static_cast<std::size_t>(i)];
        const Rider* const ahead = world.riders.find(place.rider);
        if (ahead == nullptr) {
            continue;
        }
        // Players may pass the computer's riders; alone, anybody may who has waited long enough.
        const bool is_in_the_way = ahead->control == RiderControl::PLAYER || (has_several_players ? rider.control == RiderControl::COMPUTER : !is_late);
        if (!is_in_the_way || !(place.dist - RACER_GAP < node_start + dist) || ahead->machine.tumbling) {
            continue;
        }
        if (!has_several_players || std::fabs(ahead->path.road_offset) < BESIDE_ROAD) {
            next.speed = ahead->machine.body.speed;
        }
        next.behind_dist = place.dist - RACER_GAP - node_start;
        break;
    }
    return next;
}

bool isRoomBehind(const Ride& ride, const Rider& rider, float race_dist) {
    const std::vector<TrackPos>& order = ride.world.race.order;
    const int count = static_cast<int>(order.size());
    // ORIGINAL BUG: nobody's number is that high, so the rider behind isn't looked at.
    const bool has_one_behind = ride.has(OriginalBug::PUT_BACK_BEFORE_OTHERS) ? rider.order > count - 1 : rider.order < count - 1;
    if (!has_one_behind) {
        return true;
    }
    const TrackPos& behind = order[static_cast<std::size_t>(rider.order) + 1];
    const Rider* const other = ride.world.riders.find(behind.rider);
    return other == nullptr || !(race_dist < behind.dist + other->machine.body.speed * 0.75f + 4.0f);
}

// Not just before or behind a vehicle, nor where a police car will be soon.
bool isClearOfTraffic(const World& world, float race_dist, float speed) {
    constexpr float GAP = 18;
    const std::vector<VehicleId>& traffic = world.race.traffic;
    for (std::size_t i = traffic.size(); i-- > 0;) {
        const Vehicle& vehicle = *world.vehicles.find(traffic[i]);
        if (vehicle.is_free) {
            continue;  // isClearOfFreeCars()
        }
        if (vehicle.dist > race_dist + speed * 0.75f) {
            break;
        }
        const float ahead = vehicle.mode == DriveMode::OVERTAKE ? vehicle.body.speed * 0.75f : GAP;
        if (race_dist < vehicle.dist + ahead && race_dist > vehicle.dist - GAP) {
            return false;
        }
    }
    return true;
}

// Not from the original: whether a free car is in the way there. One that stands doesn't go away, and the place moves on past it.
bool isClearOfFreeCars(const World& world, const TrackPath& path, float& race_dist) {
    constexpr float GAP = 18;
    constexpr float SOON = 1;    // seconds
    constexpr float STANDS = 3;  // metres a second
    constexpr float BESIDE = 5;  // metres from the middle of the road, where they are put
    const auto is_there = [&](float seconds) { return isFreeCarOn(world, path, {.dist = race_dist, .half_length = GAP, .half_width = BESIDE}, seconds); };
    for (std::size_t tries = 0; tries <= world.race.traffic.size() && is_there(0); tries++) {
        const auto stands_there = [&](VehicleId id) {
            const Vehicle& car = *world.vehicles.find(id);
            return car.is_free && car.state.beside.is_on_road && car.body.speed < STANDS && std::fabs(car.offset) < BESIDE + car.state.beside.half_width &&
                   std::fabs(gapAlong(path, race_dist, car.dist)) < GAP + car.state.beside.half_length;
        };
        const auto standing = std::ranges::find_if(world.race.traffic, stands_there);
        if (standing == world.race.traffic.end()) {
            return false;
        }
        const Vehicle& car = *world.vehicles.find(*standing);
        race_dist += gapAlong(path, race_dist, car.dist) + car.state.beside.half_length + GAP + 1;
    }
    return !is_there(SOON);
}

// How fast a bike holds the road in the curve's bend.
float bendSpeed(const Ride& ride, const Bezier2& curve) {
    constexpr float NO_LIMIT = 200;
    const float radius = RR_bezier2Radius(curve, RR_bezier2ExtremeT(curve));
    // ORIGINAL BUG: on a straight the radius is 0, and so is the limit.
    if (radius == 0 && !ride.has(OriginalBug::SLOW_PUT_BACK_ON_STRAIGHTS)) {
        return NO_LIMIT;
    }
    return std::sqrt(ride.tuning().gravity * std::fabs(radius));
}

}  // namespace

// Left out: that the original loads the world there.
bool RR_racerPutBack(Ride& ride, Rider& rider, float dist, float range, bool keep) {
    constexpr float LATE = 6;     // seconds since the crash
    constexpr float FORCE = 6.5f;  // from then on it doesn't matter what is there
    constexpr float SLOWEST = 6.8f;
    World& world = ride.world;
    const TrackPath& path = ride.path;
    RacerInfo& info = rider.info;
    Bike& bike = rider.machine;
    const BikeKind* const kind = world.content.bikes.find(rider.bike);
    if (info.busted || info.wrecked || !world.race.can_put_back || kind == nullptr || isSeated(rider)) {
        return false;
    }
    const float put_back_speed = RR_racerPutBackSpeed(world, rider);
    const float node_start = trackPosOf(world, rider).dist - RR_clampF(info.t, 0, 1) * info.node_length;
    const bool is_late = bike.crash_timer > LATE;
    const bool is_forced = bike.crash_timer > FORCE;
    bool is_checked = true;
    const float min_dist = RR_clampF(info.t, 0, 1) * info.node_length + range;
    dist += min_dist;
    const float last_dist = finishDist(path, world.rules.mode) - FINISH_GAP;
    if (node_start + dist > last_dist) {
        dist = last_dist - node_start;
        if (dist < min_dist) {
            dist = min_dist;
        }
        is_checked = false;
    }
    const NextAhead next = nextAhead(world, rider, node_start, dist, is_late);
    if (!keep) {
        dist = next.behind_dist;
    }
    if (dist < min_dist || !hasFinish(world.rules.mode)) {
        dist = min_dist;
    }

    float race_dist = node_start + dist;
    bool is_free_of_cars = isClearOfFreeCars(world, path, race_dist);
    if (race_dist != node_start + dist) {
        // Not past the finish: there they wait.
        is_free_of_cars = is_free_of_cars && race_dist < last_dist;
        dist = race_dist < last_dist ? race_dist - node_start : dist;
    }
    if (is_checked && !is_forced && !(is_free_of_cars && isRoomBehind(ride, rider, node_start + dist) && isClearOfTraffic(world, node_start + dist, put_back_speed))) {
        return false;
    }
    int node = 0;
    float t = 0;
    // Those who crash on their way to the start go on there.
    const bool comes_from_approach = isOnApproach(ride, rider);
    const std::optional<ApproachPlace> approach = comes_from_approach ? approachBefore(ride, -(node_start + dist)) : std::nullopt;
    if (!approach) {
        RR_racerInfoPlaceAt(path, comes_from_approach ? RR_maxF(node_start + dist, 0) : dist, info, node, t);
    }
    // ORIGINAL BUG: it only knows the lowest ground, so nobody is put on the big bridge.
    const bool is_on_bridge = !ride.has(OriginalBug::LONG_WAIT_ON_BRIDGE) && path.is_bridge[static_cast<std::size_t>(node / 2)] != 0;
    const auto node_at = [&](int number) -> const PathNode& { return path.nodes[static_cast<std::size_t>(number)]; };
    if (is_checked && !approach && !isCircuit(world.rules.mode)) {
        const bool is_at_junction = node_at(node + 2).type != RoadNodeType::POINT && node_at(node).type != RoadNodeType::POINT;
        if ((!is_forced && is_at_junction) || ((node_at(node + 1).flags & RoadNode::NO_PLACING) != 0 && !is_on_bridge)) {
            return false;
        }
    }

    world.race.can_put_back = false;
    const Bezier2 curve = approach ? approach->curve : path.nodeCurve(node);
    if (approach) {
        t = approach->t;
    }
    const Vec2f pos = RR_bezier2Point(curve, t);
    const float speed = RR_minF(bendSpeed(ride, curve), next.speed);
    if (approach) {
        trackPosOf(world, rider).dist = -approach->behind;
    } else {
        RR_racerInfoAdvance(path, info, node, t);
        trackPosOf(world, rider).dist = RR_racerInfoDist(ride, rider);
    }
    info.off_track = false;
    info.off_track_ridden = -1;
    info.off_track_gain = 0;
    const Vec2f tangent = RR_bezier2Tangent(curve, t);
    RR_riderReset(rider.body);
    RR_bikeReset(ride, bike, *kind);
    float yaw = RR_angleWrap(RR_atan2Fast(tangent.y, tangent.x));
    if (ridesBackward(rider.orders)) {
        yaw = RR_angleWrap(yaw + PI);
    }
    const float from_height = is_on_bridge ? roadSearchHeight(path, ride.ground, node, t) : LOWEST_GROUND;
    RR_bikePlace(ride, bike, pos, yaw, RR_maxF(SLOWEST, RR_minF(put_back_speed, speed)), from_height);
    RR_bikeRiderGetOn(ride, rider);
    if (rider.control == RiderControl::COMPUTER) {
        CpuRider self(ride, rider);
        RR_cpuReset(self);
    }
    RR_racerPathReset(rider);
    rider.path.node = info.node;
    rider.path.seg = RR_pathSegOfNode(info.node);
    crossPath(ride, rider, RR_vec3ToVec2(bike.body.pos), rider.path.seg, rider.path.offset, rider.path.t, rider.path.normal);
    // The camera has to jump with him.
    ride.send({.kind = RideEventKind::PUT_BACK, .rider = bike.racer, .place = bike.body.pos, .velocity = bike.body.vel});
    return true;
}

// --- Helping those who are behind ---

void RR_racerCatchUp(Ride& ride, Rider& rider) {
    constexpr float MOST_BEHIND = 500;
    constexpr float PUT_BEHIND = 200;
    constexpr float RANGE = 20;
    constexpr float COST = 19;
    const World& world = ride.world;
    // Players who are the police aren't brought to those whom they chase.
    if (!world.rules.catches_up || isCircuit(world.rules.mode) || modeRules(world).player_is_cop || modeRules(world).roams) {
        return;
    }
    if (isOnApproach(ride, rider)) {
        return;  // on the way to the start everybody is as far behind as his place on the grid
    }
    const float lead = world.race.order[static_cast<std::size_t>(world.race.leader)].dist;
    if (MOST_BEHIND < lead - trackPosOf(world, rider).dist && RR_racerPutBack(ride, rider, lead - PUT_BEHIND - rider.info.node_dist, RANGE, true)) {
        rider.machine.health -= COST;
        if (rider.machine.health <= 0) {
            rider.machine.health = 1;
        }
    }
}

namespace {

// How far he is behind; below 0: ahead.
float gapToOthers(const Ride& ride, const Rider& rider) {
    const World& world = ride.world;
    const RaceState& race = world.race;
    // When a player ahead has just finished, the average place is beyond the last rider for one step. The original has
    // places without a rider there.
    constexpr float NO_RIDER = -999;
    const auto dist_at = [&](int number) {
        const auto place = static_cast<std::size_t>(number);
        return place < race.order.size() ? race.order[place].dist : NO_RIDER;
    };
    const float dist = trackPosOf(world, rider).dist;
    if (hasFinish(world.rules.mode)) {
        if (rider.path.off_since >= 0) {
            // His own distance stands still while he is off the path.
            return rider.order != race.front ? dist_at(race.front) - (dist + (rider.machine.odometer - rider.path.off_ridden)) : 0;
        }
        return dist_at(wholePart(race.mean_player)) - dist;
    }
    // The shorter way round.
    const float round = ride.path.path_length;
    float gap = dist_at(race.leader) - dist;
    if (gap < round * -0.23f) {
        gap += round;
    }
    if (gap > round * 0.77f) {
        gap -= round;
    }
    return gap;
}

// Alone among computer riders: whether he rides at such a speed that those ahead of him needn't wait or hurry.
bool ridesAsUsual(const Ride& ride, const Rider& player) {
    const float low = ride.level().top_speed * 0.8125f;
    const float high = ride.level().top_speed * 0.875f;
    const float speed = player.machine.body.speed;
    // ORIGINAL BUG: the two bounds are the wrong way round, so it is never true.
    return ride.has(OriginalBug::RUBBER_BAND_ALWAYS) ? speed < low && speed > high : speed > low && speed < high;
}

}  // namespace

namespace {

// How fast its wheels roll for what the engine turns, and how firmly it stands on the road.
void setScales(const Ride& ride, Bike& bike, float scale) {
    bike.speed_scale = scale * bike.values.top_speed;
    bike.gravity_scale = ride.level().grip * scale * scale * bike.values.gravity;
}

}  // namespace

void RR_racerRubberBand(const Ride& ride, Rider& rider) {
    constexpr float MOST_BY_GAP = 0.15f;
    constexpr float BY_ORDER = 0.012f;  // for each place, with 8 riders
    const World& world = ride.world;
    const RaceState& race = world.race;
    Bike& bike = rider.machine;
    const float rolling = 1.0f - ride.tuning().surfaces[bike.obj[BikePoint::REAR_WHEEL].now.surface].roll_drag;
    const Rider* const player = firstPlayer(world);
    if (ridesBackward(rider.orders) || modeRules(world).roams) {
        // The further they get, the further they are behind: that is no reason to help them. And who only roams isn't behind anybody.
        setScales(ride, bike, rolling);
        return;
    }
    if (playerCount(world) == 1 && rider.order <= wholePart(race.mean_player) && ridesAsUsual(ride, *player)) {
        setScales(ride, bike, rolling);
        return;
    }
    float gap = gapToOthers(ride, rider);
    float scale = 1;
    if (hasFinish(world.rules.mode)) {
        const int racers_left = racersLeft(world);
        if (racers_left > 0) {
            scale += 8.0f / static_cast<float>(racers_left) * BY_ORDER * (static_cast<float>(rider.order) - race.mean_player);
        }
    } else {
        gap *= 2;
    }
    float full_gap = ride.level().rubber_band_gap;
    if (rider.control == RiderControl::COMPUTER) {
        full_gap *= paceStyleOf(world, rider).rubber_band_scale;
    }
    scale += (gap > 0 ? RR_clampF(gap / full_gap, 0, 1) : RR_clampF(gap / full_gap, -1, 0)) * MOST_BY_GAP;
    scale = RR_clampF(scale, 0.75f, 1.25f) * rolling;
    setScales(ride, bike, scale);
}
