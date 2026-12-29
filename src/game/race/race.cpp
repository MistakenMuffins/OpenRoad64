#include "game/race/race.hpp"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <utility>

#include "game/core/angles.hpp"
#include "game/core/numbers.hpp"
#include "game/people/spawn.hpp"
#include "game/physics/rider_step.hpp"
#include "game/physics/weapons.hpp"
#include "game/race/pickups.hpp"
#include "game/race/police.hpp"
#include "game/race/racer_info.hpp"
#include "game/race/road_place.hpp"
#include "game/race/roam.hpp"
#include "game/race/rules.hpp"
#include "game/race/score.hpp"
#include "game/race/spawn_plan.hpp"
#include "game/riders/cpu_rider.hpp"
#include "game/things/seats.hpp"
#include "game/traffic/spawn.hpp"
#include "game/traffic/traffic.hpp"

namespace {

constexpr int RIDERS_PER_ROW = 3;
constexpr float COUNTDOWN_STEP = 0.85f;  // seconds
constexpr float CIRCUIT_GAP = 0.23f;     // part of a round
constexpr float SEARCH_ABOVE = 2;        // metres above the place that a mod gives, from where the ground is looked for

bool isPlayer(const Rider& rider) { return rider.control == RiderControl::PLAYER; }

// A new bike and a healthy rider, somewhere.
void setUpRider(Ride& ride, Rider& rider, RiderId id) {
    const World& world = ride.world;
    const BikeKind* const kind = world.content.bikes.find(rider.bike);
    if (kind == nullptr) {
        return;  // addRider doesn't let that happen
    }
    Bike& bike = rider.machine;
    bike.racer = id;
    rider.body.racer = id;
    if (world.rules.has_own_randoms) {
        rider.random.seed = RR_randNext(ride.world.random);
    }
    rider.body.seat = kind->tuning.is_cruiser ? SeatKind::CRUISER : SeatKind::SPORT;
    RR_bikeInit(ride, bike, *kind, rider.info.is_cop);
    RR_riderInit(rider.body);
    // Computer riders have stronger bikes, and so have players against each other.
    const float strength = !isPlayer(rider) ? 1.5f : playerCount(world) >= 2 ? 2.0f : 1.0f;
    bike.max_health *= strength;
    bike.health *= strength;
    if (rider.info.is_cop) {
        rider.gang = Gang::COPS;
    } else if (rider.gang == Gang::UNKNOWN || (rider.gang == Gang::COPS && isSomebodys(rider))) {
        rider.gang = kind->tuning.gang;  // also of a player who was the police in the last race
    }
    giveFirstWeapon(ride, rider);
    RR_riderReset(rider.body);
}

// He is in the race, at its beginning. The mode decides whether players are the police, for the computer's riders who they are.
void resetStanding(const Ride& ride, Rider& rider) {
    const bool is_cop = isSomebodys(rider) ? modeRules(ride.world).player_is_cop : rider.info.is_cop;
    rider.info = {};
    rider.info.is_cop = is_cop;
    rider.info.racing = !is_cop && !rider.is_beside_race;
    rider.path = {};
    rider.score = 0;
    rider.people_hit = 0;
    rider.rivals_downed = 0;
    rider.police_knocked_out = 0;
    rider.finish_step = 0;
    rider.finish_pose = -1;
    rider.gesture = {};
    rider.is_out = false;
    rider.cpu = {};
    rider.is_active = !is_cop || isSomebodys(rider);  // the computer's police comes later
    rider.police = {};
    rider.wish = StateOrder::NONE;
    rider.seat = {};
    RR_racerInfoReset(ride.path, rider.info);
}

// Where he begins in the order: a little behind each other, by rows.
float gridDist(int number) { return static_cast<float>(number / RIDERS_PER_ROW) * -3.25f; }

void placeRider(Ride& ride, Rider& rider, const Vec2f& pos, float heading, float speed, float from_height = LOWEST_GROUND) {
    RR_bikePlace(ride, rider.machine, pos, heading, speed, from_height);
    RR_bikeRiderGetOn(ride, rider);
    RR_racerPathInit(ride, rider);
    if (rider.control == RiderControl::COMPUTER) {
        CpuRider self(ride, rider);
        RR_cpuInit(self);
    }
}

// Where a mod wants them. They count as being beside the nearest place of the track. False if they join as everybody does.
bool placeWhereWished(Ride& ride, Rider& rider) {
    const JoinPlace wished = std::exchange(rider.join_place, {});
    const Vec2f pos = RR_vec3ToVec2(wished.pos);
    const std::optional<RoadPlace> beside = wished.is_set ? findRoadPlace(ride.path, pos) : std::nullopt;
    if (!beside) {
        return false;
    }
    rider.info.has_reached_path = true;
    RR_racerInfoMove(ride.path, rider.info, beside->node, beside->t);
    placeRider(ride, rider, pos, wished.heading, wished.speed, wished.pos.z + SEARCH_ABOVE);
    rider.path.seg = RR_pathSegOfNode(beside->node);
    rider.path.road_offset = beside->offset;
    trackPosOf(ride.world, rider).dist = RR_racerInfoDist(ride, rider);
    return true;
}

}  // namespace

// --- The phases ---

CountdownSign countdownSign(const World& world) {
    constexpr float FIRST = 0.01f;
    constexpr float SHOW_GO = 1.5f;
    const float time = world.phase_seconds;
    if (world.race.phase == RacePhase::RACING) {
        return time <= SHOW_GO ? CountdownSign::GO : CountdownSign::NONE;
    }
    if (world.race.phase == RacePhase::OVER || time <= FIRST) {
        return CountdownSign::NONE;
    }
    return time <= COUNTDOWN_STEP ? CountdownSign::THREE : time <= 2 * COUNTDOWN_STEP ? CountdownSign::TWO : CountdownSign::ONE;
}

// --- The grid ---

namespace {

// From the start, turned the way that the riders look.
Vec2f gridOffset(const TrackPath& path, int slot) {
    constexpr float SPACE_ACROSS = 2.5f;
    const Vec2f from_start = {static_cast<float>(slot / RIDERS_PER_ROW) * -TrackPath::ROW_LENGTH, SPACE_ACROSS - static_cast<float>(slot % RIDERS_PER_ROW) * SPACE_ACROSS};
    return RR_vec2Rotate(from_start, path.start_place.heading);
}

GridPlace gridPlaceAt(const TrackPath& path, const Vec2f& offset) {
    const TrackPlace& start = path.start_place;
    return {RR_vec2Add({start.x, start.y}, offset), start.heading};
}

}  // namespace

GridPlace gridPlace(const TrackPath& path, int slot) {
    const int row = slot / RIDERS_PER_ROW - TrackPath::ORIGINAL_ROWS;
    if (row < 0 || path.start_rows.empty()) {
        return gridPlaceAt(path, gridOffset(path, slot));
    }
    // Behind the original's rows along the road, and straight on where the road ends.
    const int last = static_cast<int>(path.start_rows.size()) - 1;
    const TrackPlace& middle = path.start_rows[static_cast<std::size_t>(std::min(row, last))];
    const Vec2f across = gridOffset(path, slot % RIDERS_PER_ROW);
    const float behind = static_cast<float>(std::max(row - last, 0)) * -TrackPath::ROW_LENGTH;
    const float turn = RR_angleWrap(middle.heading - path.start_place.heading);
    const Vec2f offset = RR_vec2Add(RR_vec2Rotate(across, turn), RR_vec2Rotate({behind, 0}, middle.heading));
    return {RR_vec2Add({middle.x, middle.y}, offset), middle.heading};
}

// The computer has picked its riders before: see RR_cpuPickRiders.
void RR_raceGridSetup(Ride& ride) {
    constexpr int FROM_BACK = 5;  // so many begin at the back, the others in front of them
    World& world = ride.world;
    // Vehicles, people and objects that are already there stay: see addVehicle, addPerson and addObject.
    std::vector<VehicleId> traffic = std::move(world.race.traffic);
    const int vehicles_spawned = world.race.vehicles_spawned;
    const int people_spawned = world.race.people_spawned;
    const int objects_spawned = world.race.objects_spawned;
    world.race = {};
    world.race.traffic = std::move(traffic);
    world.race.vehicles_spawned = vehicles_spawned;
    world.race.people_spawned = people_spawned;
    world.race.objects_spawned = objects_spawned;
    world.race.is_set_up = true;
    if (world.rules.has_planned_vehicles) {
        world.race.vehicle_random.seed = RR_randNext(world.random);
    }
    for (auto [id, rider] : world.riders) {
        resetStanding(ride, rider);
        rider.order = static_cast<int>(world.race.order.size());
        rider.score_place = rider.order;
        rider.controls_filter = ControlsFilter::AT_START;
        world.race.order.push_back({id, gridDist(rider.order)});
    }
    world.race.everybodys_power = world.rules.everybodys_power;
    if (modeRules(world).is_tag && !world.race.order.empty()) {
        const auto number = static_cast<std::size_t>(RR_randI(world.random, static_cast<int>(world.race.order.size())));
        Rider* it = world.riders.find(world.race.order[number].rider);
        if (!it->info.racing && racersLeft(world) > 0) {
            it = nullptr;  // the original has no police there; once more, among those who race
            int left = RR_randI(world.random, racersLeft(world));
            for (auto [id, rider] : world.riders) {
                it = rider.info.racing && left-- == 0 ? &rider : it;
            }
        }
        it->info.is_it = true;
        world.race.everybodys_power = PowerUp::QUAD_DAMAGE;
    }
    // With numbers of its own that begin like the race's: the original chooses them earlier, while it loads.
    world.race.obstacles = chooseObstacles(ride.path, world.random);
    RR_pickupsPlace(ride);
    Vec2f offset;
    GridPlace grid;
    int front_slot = 0;
    // Players who are the police aren't among the racers, but they have a place too.
    int back_slot = activeCount(world) - 1;
    for (auto [id, rider] : world.riders) {
        setUpRider(ride, rider, id);
        if (rider.is_active) {
            const int slot = rider.order >= FROM_BACK ? front_slot++ : back_slot--;
            grid = gridPlace(ride.path, slot);
            offset = gridOffset(ride.path, slot);
        } else {
            // The police aren't there yet. The original puts them at the last one's place, turned once more.
            offset = RR_vec2Rotate(offset, ride.path.start_place.heading);
            grid = gridPlaceAt(ride.path, offset);
        }
        if (!placeWhereWished(ride, rider)) {
            placeRider(ride, rider, grid.place, grid.heading, 0);
        }
        rider.machine.engine_off = true;
    }
    placeFirstPeople(ride);
    if (modeRules(world).roams) {
        fillRoads(ride);
    }
}

namespace {

// The last one who still rides for a place, or null.
const Rider* lastRacing(const World& world) {
    const std::vector<TrackPos>& order = world.race.order;
    for (std::size_t i = order.size(); i-- > 0;) {
        const Rider* const rider = world.riders.find(order[i].rider);
        if (rider != nullptr && rider->info.racing) {
            return rider;
        }
    }
    return nullptr;
}

// A free roam has no last one: near somebody who rides there already.
std::optional<RoamPlace> joinPlaceInRoam(const Ride& ride, RiderId id) {
    for (const TrackPos& place : ride.world.race.order) {
        const Rider* const other = ride.world.riders.find(place.rider);
        if (other != nullptr && place.rider != id && other->is_active && isPlayer(*other)) {
            const Vec2f to_left = other->path.normal_ahead;
            return freeLaneNear(ride, id, other->machine.body.pos, {to_left.y, -to_left.x});
        }
    }
    return std::nullopt;
}

// The original has nothing like this.
void joinRace(Ride& ride, Rider& rider, RiderId id) {
    constexpr float BESIDE = 3.5f;
    constexpr float ROAD_HALF = 4;
    constexpr float SLOWEST = 6.8f;  // as when somebody is put back
    World& world = ride.world;
    RaceState& race = world.race;
    const Rider* const last = lastRacing(world);
    const int number = static_cast<int>(race.order.size());
    const float dist = last != nullptr ? trackPosOf(world, *last).dist : gridDist(number);
    const PoliceState police = rider.police;  // a mod may have called them already: callPolice()
    resetStanding(ride, rider);
    rider.police = police;
    setUpRider(ride, rider, id);
    rider.order = number;
    rider.score_place = std::numeric_limits<int>::max();  // after everybody else, until the next step counts them
    race.order.push_back({id, dist});
    if (!rider.is_active) {
        const GridPlace grid = gridPlace(ride.path, number);  // out of sight, until they are called
        placeRider(ride, rider, grid.place, grid.heading, 0);
        rider.machine.engine_off = true;
        rider.controls_filter = ControlsFilter::NONE;
        return;
    }
    if (rider.join_place.is_set) {
        const bool is_waiting = race.phase == RacePhase::COUNTDOWN;
        rider.info.lap = last != nullptr && !rider.is_beside_race ? last->info.lap : 0;
        rider.machine.engine_off = is_waiting;
        rider.controls_filter = is_waiting ? ControlsFilter::AT_START : ControlsFilter::NONE;
        if (placeWhereWished(ride, rider)) {
            return;
        }
    }
    if (modeRules(world).roams && race.phase != RacePhase::COUNTDOWN && isSomebodys(rider)) {  // a mod's rider only knows the way from the start
        if (const std::optional<RoamPlace> place = joinPlaceInRoam(ride, id)) {
            rider.controls_filter = ControlsFilter::NONE;
            placeRider(ride, rider, RR_vec3ToVec2(place->pos), place->heading, SLOWEST, place->pos.z + SEARCH_ABOVE);
            return;
        }
    }
    if (race.phase == RacePhase::COUNTDOWN || last == nullptr || modeRules(world).roams) {
        const bool is_waiting = race.phase == RacePhase::COUNTDOWN;
        const GridPlace grid = gridPlace(ride.path, is_waiting ? number : 0);
        placeRider(ride, rider, grid.place, grid.heading, 0);
        rider.machine.engine_off = is_waiting;
        rider.controls_filter = is_waiting ? ControlsFilter::AT_START : ControlsFilter::NONE;
        return;
    }
    rider.controls_filter = ControlsFilter::NONE;
    rider.info.node = last->info.node;
    rider.info.t = RR_clampF(last->info.t, 0, 1);
    rider.info.node_length = last->info.node_length;
    rider.info.node_dist = last->info.node_dist;
    rider.info.lap = last->info.lap;
    const Bezier2 curve = ride.path.nodeCurve(rider.info.node);
    const Vec2f to_left = RR_bezier2Normal(curve, rider.info.t);
    // To the right of the middle, as PathPos::road_offset.
    const float other_offset = RR_clampF(last->path.road_offset, -ROAD_HALF, ROAD_HALF);
    const float offset = other_offset > 0 ? other_offset - BESIDE : other_offset + BESIDE;
    const Vec2f middle = RR_bezier2Point(curve, rider.info.t);
    const Vec2f place = {middle.x - to_left.x * offset, middle.y - to_left.y * offset};
    const float heading = RR_angleWrap(RR_atan2Fast(-to_left.x, to_left.y));
    const float speed = last->machine.tumbling ? SLOWEST : RR_maxF(SLOWEST, last->machine.body.speed);
    placeRider(ride, rider, place, heading, speed, roadSearchHeight(ride.path, ride.ground, rider.info.node, rider.info.t));
    rider.path.seg = RR_pathSegOfNode(rider.info.node);
}

// Takes those who are gone out of the order and lets the new ones join.
void updateMembers(Ride& ride) {
    World& world = ride.world;
    std::vector<TrackPos>& order = world.race.order;
    if (std::erase_if(order, [&](const TrackPos& place) { return world.riders.find(place.rider) == nullptr; }) > 0) {
        for (std::size_t i = 0; i < order.size(); i++) {
            world.riders.find(order[i].rider)->order = static_cast<int>(i);
        }
        // After the race nobody looks for the first ones anew.
        const int last = std::max(static_cast<int>(order.size()) - 1, 0);
        world.race.front = std::min(world.race.front, last);
        world.race.leader = std::min(world.race.leader, last);
    }
    letNewRidersIn(ride);
}

}  // namespace

void letNewRidersIn(Ride& ride) {
    for (auto [id, rider] : ride.world.riders) {
        if (std::ranges::none_of(ride.world.race.order, [&](const TrackPos& place) { return place.rider == id; })) {
            const Seat seat = rider.seat;  // a mod may have given them one already
            joinRace(ride, rider, id);
            if (rider.is_active && (seat.vehicle || seat.object)) {
                keepSeat(ride.world, rider, seat);
            }
        }
    }
}

// --- Start and end ---

void beginRaceStep(Ride& ride) {
    World& world = ride.world;
    RaceState& race = world.race;
    if (ride.path.nodes.empty()) {
        return;  // a track without a way through it
    }
    if (!race.is_set_up) {
        world.phase_seconds = 0;
        world.phase_steps = 0;
        RR_raceGridSetup(ride);
    } else {
        world.phase_seconds += ride.length.seconds;
        race.clock += ride.length.seconds;
        updateMembers(ride);
    }
    if (race.ends_phase) {
        race.ends_phase = false;
        world.phase_seconds = 0;
        world.phase_steps = 0;
        if (race.phase == RacePhase::COUNTDOWN) {
            race.phase = RacePhase::RACING;
            RR_raceStart(ride);
        } else {
            race.phase = RacePhase::OVER;
            RR_raceFinish(ride);
        }
    }
    for (auto [id, rider] : world.riders) {
        if (rider.wish == StateOrder::BUST) {
            rider.wish = StateOrder::NONE;
            bustByMod(ride, rider);
        }
    }
    if (race.phase != RacePhase::OVER) {
        RR_raceTick(ride);
    }
}

void endRaceStep(Ride& ride) {
    if (ride.path.nodes.empty()) {
        return;
    }
    // Without anybody it waits for the next one who joins, instead of being over.
    const RaceState& race = ride.world.race;
    if (race.phase == RacePhase::RACING && !race.order.empty()) {
        RR_racePost(ride);
    }
    ride.world.phase_steps++;
}

// What comes along the track is planned for the whole race. In this order, as each kind takes a random number.
void RR_raceStart(Ride& ride) {
    ride.world.race.time = 0;
    for (auto [id, rider] : ride.world.riders) {
        if (rider.controls_filter == ControlsFilter::WAIT_FOR_LEADER) {
            continue;  // police who were called before the start; the original has none by then
        }
        rider.controls_filter = ControlsFilter::NONE;
        rider.machine.engine_off = false;
    }
    if (modeRules(ride.world).roams) {
        return;  // they come around each player: spawnRoaming()
    }
    planPolice(ride);
    planPeople(ride);
    planPickups(ride);
    planTraffic(ride);
}

void RR_raceFinish(Ride& ride) {
    if (!modeRules(ride.world).player_is_cop) {
        return;
    }
    for (auto [id, rider] : ride.world.riders) {
        if (isPlayer(rider)) {
            rider.controls_filter = ControlsFilter::NO_CONTROLS;
        }
    }
}

// --- Every step ---

namespace {

class RaceTick {
public:
    explicit RaceTick(Ride& ride) : m_ride(ride), m_world(ride.world), m_race(ride.world.race), m_finish(finishDist(ride.path, ride.world.rules.mode)) {}

    void run() {
        RR_trafficSort(m_world);
        if (modeRules(m_world).roams) {
            spawnRoaming(m_ride);  // nobody has a place or a distance
            return;
        }
        if (hasScore(m_world.rules.mode) && !m_race.is_over) {
            sortByScore();
        }
        for (TrackPos& place : m_race.order) {
            place.dist = RR_racerInfoDist(m_ride, at(place));
        }
        sortByDist();
        if (!m_race.order.empty()) {
            const float leader_dist = m_race.order[static_cast<std::size_t>(m_race.leader)].dist;
            spawnPeopleAtFinish(m_ride, firstRacerDist(), leader_dist);
            spawnPickups(m_ride, leader_dist);
            spawnPeople(m_ride, leader_dist);
            spawnTraffic(m_ride, leader_dist);
            spawnPolice(m_ride, leader_dist);
        }
        updateArrows();
        updatePlaces();
        updateFront();
    }

private:
    Rider& at(const TrackPos& place) { return *m_world.riders.find(place.rider); }
    Rider& at(int number) { return at(m_race.order[static_cast<std::size_t>(number)]); }
    float distAt(int number) const { return m_race.order[static_cast<std::size_t>(number)].dist; }
    int count() const { return static_cast<int>(m_race.order.size()); }
    // Of the first who isn't the police, also if they have finished.
    float firstRacerDist() {
        const auto first = std::ranges::find_if(m_race.order, [&](const TrackPos& place) { return !at(place).info.is_cop && !at(place).is_beside_race; });
        return first != m_race.order.end() ? first->dist : -NO_GAP;
    }

    // The first in front; those who have finished keep their place. Neighbours change places until nobody has to,
    // as only that gives the original's order around those who don't move.
    void sortByDist() {
        std::vector<TrackPos>& order = m_race.order;
        bool has_swapped = true;
        for (int i = 0; has_swapped && i < count() - 1; i++) {
            has_swapped = false;
            for (int j = count() - 2; j >= i; j--) {
                const auto first = static_cast<std::size_t>(j);
                if (order[first].dist < order[first + 1].dist && !at(j).info.finished) {
                    std::swap(order[first], order[first + 1]);
                    has_swapped = true;
                }
            }
        }
    }

    void sortByScore() {
        std::vector<Rider*> riders;
        for (const TrackPos& place : m_race.order) {
            riders.push_back(&at(place));
        }
        std::ranges::stable_sort(riders, {}, [](const Rider* rider) { return std::pair(-static_cast<std::int64_t>(rider->score), rider->score_place); });
        for (std::size_t i = 0; i < riders.size(); i++) {
            riders[i]->score_place = static_cast<int>(i);
        }
        m_race.best_score = riders.empty() ? 0 : static_cast<int>(riders.front()->score);
    }

    void updateArrows() {
        for (auto [id, rider] : m_world.riders) {
            if (!isPlayer(rider)) {
                continue;
            }
            if (rider.path.off_since >= 0) {
                RR_racerWayBack(m_ride, rider);
            } else if (rider.info.off_track) {
                RR_racerWayAhead(m_ride, rider);
            }
        }
    }

    void updatePlaces() {
        int finished = 0;
        int cheaters = 0;
        for (const TrackPos& place : m_race.order) {
            const RacerInfo& info = at(place).info;
            finished += info.finished ? 1 : 0;
            cheaters += info.finished && info.is_cheater ? 1 : 0;
        }
        m_race.front = -1;
        m_race.leader = -1;
        m_race.mean_player = 0;
        for (int i = 0; i < count(); i++) {
            Rider& rider = at(i);
            RacerInfo& info = rider.info;
            if (info.finished || info.cop_finished) {
                continue;
            }
            if (info.racing && m_race.front == -1) {
                m_race.front = i;
            }
            if (info.racing && isPlayer(rider)) {
                m_race.leader = m_race.leader == -1 ? i : m_race.leader;
                m_race.mean_player += static_cast<float>(i);
            }
            updateGaps(i, info);
            rider.order = i;
            rider.place = static_cast<std::uint32_t>(finished - cheaters) + 1;
            if (info.racing) {
                finished++;
                const bool has_wish = rider.wish == StateOrder::FINISH;
                if (has_wish || m_race.is_over || (distAt(i) >= m_finish && info.lap > lapsAfterFirst(m_ride.path, m_world.rules.mode))) {
                    finish(i, rider);
                }
            } else if (distAt(i) >= m_finish) {
                info.cop_finished = true;
            }
        }
    }

    void updateGaps(int number, RacerInfo& info) {
        const auto rider_at = [&](int other) { return m_race.order[static_cast<std::size_t>(other)].rider; };
        const bool has_ahead = number > 0;
        const bool has_behind = number < count() - 1;
        if (has_ahead) {
            info.ahead_gap = distAt(number - 1) - distAt(number);
            info.ahead = rider_at(number - 1);
        }
        // The first one's `ahead` and the last one's `behind` stay as they were, as in the original. But who is alone
        // has nobody behind him.
        if (has_behind) {
            info.behind_gap = distAt(number + 1) - distAt(number);
            info.behind = rider_at(number + 1);
        } else if (!has_ahead) {
            info.behind_gap = NO_GAP;
            info.behind = {};
        }
        const bool is_ahead_nearer = has_ahead && (!has_behind || info.ahead_gap < -info.behind_gap);
        info.nearest_gap = is_ahead_nearer ? info.ahead_gap : info.behind_gap;
        info.nearest = is_ahead_nearer ? info.ahead : info.behind;
    }

    void finish(int number, Rider& rider) {
        constexpr std::uint32_t QUALIFYING_PLACES = 3;
        RacerInfo& info = rider.info;
        info.finished = true;
        info.racing = false;
        const bool is_wished = std::exchange(rider.wish, StateOrder::NONE) == StateOrder::FINISH;
        rider.finish_step = m_world.step;
        rider.controls_filter = ControlsFilter::ROLL_OUT;
        rider.machine.engine_off = true;
        m_race.last_finish_time = m_race.clock;
        rider.finish_pose = finishPose(rider);
        constexpr int FINISHES = 2;  // the original picks one of two
        const bool is_dazed = rider.machine.tumbling || rider.body.blind_time != 0 || rider.body.stun_time != 0;  // then the original's comes later
        if (rider.finish_pose >= 0 && !is_dazed && startFromGroup(m_world, rider, m_ride.randomOf(rider.machine.racer), RIDER_FINISHES, FINISHES, GestureUse::FINISH)) {
            rider.finish_pose = -1;
        }
        info.race_time += wholePart((is_wished ? m_race.time : finishTime(number)) * 100.0f);
        const RideEvent event{.kind = RideEventKind::FINISH, .rider = rider.machine.racer, .place = rider.machine.body.pos, .velocity = rider.machine.body.vel};
        m_ride.send(event);
        if (rider.machine.tumbling && rider.place <= QUALIFYING_PLACES) {
            RideEvent dramatic = event;
            dramatic.kind = RideEventKind::DRAMATIC_FINISH;
            m_ride.send(dramatic);
        }
    }

    // How he celebrates: the first ones and the last ones do.
    int finishPose(const Rider& rider) {
        constexpr int NONE = -1;
        constexpr int FRONT = 1;  // and 2
        constexpr int LAST = 4;   // and 5
        const int players = playerCount(m_world);
        const int racers_left = racersLeft(m_world);
        const int finished = finishedCount(m_world);
        int pose = NONE;
        if (players >= 2) {
            if (finished == 1 || playersLeft(m_world) == players - 1) {
                pose = FRONT;
            }
        } else if (rider.order < 2) {
            pose = RR_randI(m_ride.randomOf(rider.machine.racer), 2) + FRONT;
        }
        const bool is_last = finished >= 2 && racers_left == 0;
        if (is_last || (racers_left == 1 && finished >= 6)) {
            pose = RR_randI(m_ride.randomOf(rider.machine.racer), 2) + LAST;
        }
        return pose;
    }

    // When in this step he passed the line, taken that he rides at 100 metres a second.
    float finishTime(int number) const {
        const float step = m_ride.length.seconds;
        float since = (distAt(number) - m_finish) * 0.01f;
        if (number == 0) {
            since += 0.01f;
        }
        if (since > step) {
            since = step;
        }
        return m_race.time + (step - since);
    }

    void updateFront() {
        if (m_race.front == -1) {
            m_race.front = 0;
        }
        if (m_race.leader == -1) {
            m_race.leader = m_race.front;
        }
        const int players_left = playersLeft(m_world);
        m_race.mean_player = players_left > 0 ? m_race.mean_player / static_cast<float>(players_left) : 0;
        if (!hasFinish(m_world.rules.mode)) {
            findCircuitLeader();
        }
    }

    // From one to the other, forwards round the circuit.
    float wayRound(int from, int to) const {
        const float dist = distAt(to) - distAt(from);
        return dist < 0 ? dist + m_ride.path.path_length : dist;
    }

    // Round and round without a finish: the leader is the first of the players who has a large gap before him, the
    // front the last one in the row ahead of him without such a gap.
    void findCircuitLeader() {
        const float large_gap = m_ride.path.path_length * CIRCUIT_GAP;
        const std::vector<int> firsts = firstRiders();
        m_race.leader = firsts.size() == 1 ? firsts[0] : 0;
        for (std::size_t i = 0; i < firsts.size(); i++) {
            if (wayRound(firsts[i], firsts[(i + 1) % firsts.size()]) > large_gap) {
                m_race.leader = firsts[i];
                break;
            }
        }
        for (int i = 0; i < count(); i++) {
            const int other = (m_race.leader + i) % count();
            if (at(other).info.is_cop || at(other).is_beside_race) {
                continue;  // perhaps not even out yet. The original has none in such a race
            }
            if (!(wayRound(m_race.leader, other) < large_gap)) {
                break;
            }
            m_race.front = other;
        }
    }

    // The players, and others if there are fewer than four: the original's racers 0 to 3. Their numbers in the order. Not the
    // police and whom they have busted, whom the original doesn't have there.
    std::vector<int> firstRiders() const {
        constexpr std::size_t LEAST = 4;
        const auto is_in_race = [&](RiderId id) { return std::ranges::find(m_race.order, id, &TrackPos::rider) != m_race.order.end(); };
        std::vector<int> numbers;
        for (const auto [id, rider] : m_world.riders) {
            if (isPlayer(rider) && !rider.info.busted && is_in_race(id)) {
                numbers.push_back(rider.order);
            }
        }
        for (const auto [id, rider] : m_world.riders) {
            if (!isPlayer(rider) && !rider.info.is_cop && !rider.is_beside_race && !rider.info.busted && numbers.size() < LEAST && is_in_race(id)) {
                numbers.push_back(rider.order);
            }
        }
        return numbers;
    }

    Ride& m_ride;
    World& m_world;
    RaceState& m_race;
    float m_finish;
};

}  // namespace

void RR_raceTick(Ride& ride) {
    RaceState& race = ride.world.race;
    if (race.phase == RacePhase::COUNTDOWN && 3 * COUNTDOWN_STEP < ride.world.phase_seconds) {
        race.ends_phase = true;
    }
    if (!race.order.empty()) {
        RaceTick(ride).run();
    }
}

void RR_racePost(Ride& ride) {
    constexpr float ALL_ARE_IN = 2;  // seconds
    constexpr float PLAYERS_ARE_IN = 8;
    RaceState& race = ride.world.race;
    race.time += ride.length.seconds;
    if (!race.is_over) {
        race.is_over = RR_raceIsOver(ride);
        return;
    }
    race.over_time += ride.length.seconds;
    if ((racersLeft(ride.world) == 0 && race.over_time > ALL_ARE_IN) || (playersLeft(ride.world) == 0 && race.over_time > PLAYERS_ARE_IN)) {
        race.ends_phase = true;
    }
}

namespace {

// The original looks at its only player.
bool areAllCopsOut(const World& world) {
    int players = 0;
    int out = 0;
    for (const auto [id, rider] : world.riders) {
        if (isPlayer(rider)) {
            players++;
            out += rider.machine.health <= 0 || rider.is_out ? 1 : 0;
        }
    }
    return players > 0 && out == players;
}

}  // namespace

bool RR_raceIsOver(const Ride& ride) {
    constexpr float LEFT_FOR_OTHERS = 5;  // seconds after the last one who finished
    const World& world = ride.world;
    const RaceState& race = world.race;
    const ModeRules& mode = modeRules(world);
    if (mode.roams) {
        return false;  // it lasts until they leave it
    }
    if (mode.player_is_cop) {
        return racersLeft(world) == 0 || finishedCount(world) > 0 || areAllCopsOut(world);
    }
    const bool is_without_players = goesOnWithoutPlayers(world);
    if (is_without_players && racersLeft(world) == 0) {
        return true;
    }
    if (mode.is_tag && racersLeft(world) < 2 && bustedCount(world) > 0) {
        return true;  // the police, which the original doesn't have there, have left nobody to play with
    }
    if (mode.goal_score > 0) {
        // ORIGINAL BUG: two points in one step can jump over the goal, and then the race never ends.
        return ride.has(OriginalBug::EXACT_SCORE_ENDS_RACE) ? race.best_score == mode.goal_score : race.best_score >= mode.goal_score;
    }
    if (mode.first_finish_ends) {
        return finishedCount(world) > 0;
    }
    if (racersLeft(world) == 0) {
        return true;
    }
    if (playersLeft(world) > 0) {
        return false;
    }
    return (playerCount(world) >= 2 && !is_without_players) || (race.last_finish_time > 0 && race.last_finish_time + LEFT_FOR_OTHERS < race.clock);
}
