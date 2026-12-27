// Where the riders are on the track, who is put back on the road, and how the race goes on and ends: ours
// against the original's route.c, cpu.c, draft.c, race_setup.c and race_over.c and the end of its bike.c.
#include <algorithm>

#include "calls.hpp"
#include "game/race/police.hpp"
#include "game/race/put_back.hpp"
#include "game/race/race.hpp"
#include "game/race/racer_info.hpp"
#include "game/race/rules.hpp"

namespace {

constexpr int MAX_PLAYERS = 4;

bool oneIn(Random& random, int number) { return RR_randI(random, number) == 0; }
float between(Random& random, float low, float high) { return low + RR_randF(random, high - low); }

// Whose standing argument `argument` is.
Rider& ownerOfInfo(Call& call, int argument) {
    const u32 offset = call.raw(argument) - call.memory().global("g_racer_info");
    Rider* const rider = call.world().riders.find({offset / at::RacerInfo::SIZE, 1});
    if (offset % at::RacerInfo::SIZE != 0 || rider == nullptr) {
        call.skip("not a rider's standing");
    }
    return *rider;
}

// The original loads the world around a player before it puts him down, unless it has loaded some in this frame
// already. So for him the whole map is there.
Ride withWholeMap(Call& call, const Rider& rider, std::vector<RideEvent>& events) {
    const u32 view = rider.machine.racer.index;
    const bool loads = rider.control == RiderControl::PLAYER && call.memory().console().cpu.read16(call.memory().global("g_cells_load_ran") + 2 * view) == 0;
    return Ride(call.world(), loads ? call.memory().game().map : call.ride().ground.map, call.ride().length, events);
}

// --- Variations ---

void changeMode(Call& call) {
    constexpr GameMode MODES[] = {GameMode::THRASH, GameMode::ONE_LAP, GameMode::THREE_LAPS, GameMode::SEVEN_LAPS, GameMode::PED_HUNT, GameMode::DEATHMATCH, GameMode::TAG};
    call.world().rules.mode = MODES[RR_randI(call.world().random, std::size(MODES))];
}

void changePlayers(Call& call) {
    World& world = call.world();
    if (world.rules.mode == GameMode::COP) {
        return;  // the original only has it for one
    }
    const int players = 1 + RR_randI(world.random, MAX_PLAYERS);
    for (int i = 0; i < std::min(players, static_cast<int>(world.race.order.size())); i++) {
        Rider& rider = *world.riders.find({static_cast<u32>(i), 1});
        rider.control = RiderControl::PLAYER;
        rider.is_active = true;
    }
}

void moveTo(const TrackPath& path, Random& random, Rider& rider, GameMode mode) {
    RacerInfo& info = rider.info;
    const bool is_near_finish = oneIn(random, 3);
    const int node = is_near_finish ? path.end : 2 * RR_randI(random, path.end / 2 + 1);
    RR_racerInfoMove(path, info, node, is_near_finish ? path.finish_t + between(random, -0.1f, 0.1f) : between(random, -0.1f, 1.1f));
    info.lap = RR_randI(random, lapsAfterFirst(path, mode) + 2);
    rider.path.node = std::min(path.end, info.node + 2 * RR_randI(random, 2));
}

void changeRider(Call& call, Rider& rider) {
    Random& random = call.world().random;
    RacerInfo& info = rider.info;
    if (oneIn(random, 2)) {
        moveTo(call.ride().path, random, rider, call.world().rules.mode);
    }
    if (oneIn(random, 6)) {
        info.finished = info.racing;
        info.racing = false;
        info.is_cheater = info.finished && oneIn(random, 3);
    } else if (oneIn(random, 8)) {
        info.wrecked = info.racing;
        info.racing = false;
    }
    if (oneIn(random, 4)) {
        rider.path.off_since = between(random, -1, call.world().race.time);
        rider.path.off_ridden = rider.machine.odometer - RR_randF(random, 400);
    }
    if (oneIn(random, 4)) {
        info.off_track = !info.off_track;
        info.off_track_ridden = info.off_track ? rider.machine.odometer - RR_randF(random, 200) : -1;
        info.off_track_gain = RR_randF(random, 300);
    }
    if (oneIn(random, 4)) {
        rider.machine.tumbling = !rider.machine.tumbling;
    }
    rider.score = oneIn(random, 3) ? static_cast<std::uint32_t>(RR_randI(random, 9)) : rider.score;
}

// A race that somebody else could have ridden: everybody somewhere else, more players, another mode.
void changeRace(Call& call) {
    World& world = call.world();
    Random& random = world.random;
    const GameMode mode = world.rules.mode;
    if (oneIn(random, 2)) {
        changeMode(call);
    }
    // Without a finish the original looks for the leader among its racers 0 to 3. Never the police, as it has none in those
    // modes; ours leaves them out, so in a race with fewer riders than that, police and such a mode there is nothing to compare.
    const auto is_early_cop = [&](const TrackPos& place) { return place.rider.index < MAX_PLAYERS && world.riders.find(place.rider)->info.is_cop; };
    if (!hasFinish(world.rules.mode) && std::ranges::any_of(world.race.order, is_early_cop)) {
        world.rules.mode = mode;
    }
    if (oneIn(random, 2)) {
        changePlayers(call);
    }
    for (const TrackPos& place : world.race.order) {
        changeRider(call, *world.riders.find(place.rider));
    }
    if (oneIn(random, 10)) {
        // Nobody is left.
        for (const TrackPos& place : world.race.order) {
            RacerInfo& info = world.riders.find(place.rider)->info;
            info.finished = info.finished || info.racing;
            info.racing = false;
        }
    }
    world.race.best_score = RR_randI(random, 9);
    for (const TrackPos& place : world.race.order) {  // any other order by points
        Rider& rider = *world.riders.find(place.rider);
        Rider& other = *world.riders.find(world.race.order[static_cast<std::size_t>(RR_randI(random, static_cast<int>(world.race.order.size())))].rider);
        std::swap(rider.score_place, other.score_place);
    }
    world.race.is_over = oneIn(random, 6);
    world.race.over_time = world.race.is_over ? RR_randF(random, 12) : 0;
    world.race.last_finish_time = oneIn(random, 2) ? -1 : world.race.clock - RR_randF(random, 10);
}

// After it, as RR_raceTick would leave it.
void sortRace(Call& call) {
    World& world = call.world();
    RaceState& race = world.race;
    for (TrackPos& place : race.order) {
        place.dist = RR_racerInfoDist(call.ride(), *world.riders.find(place.rider));
    }
    std::ranges::stable_sort(race.order, std::greater(), &TrackPos::dist);
    for (std::size_t i = 0; i < race.order.size(); i++) {
        world.riders.find(race.order[i].rider)->order = static_cast<int>(i);
    }
    const int count = static_cast<int>(race.order.size());
    race.front = RR_randI(world.random, count);
    race.leader = RR_randI(world.random, count);
    race.mean_player = RR_randF(world.random, static_cast<float>(count - 1));
}

void changeAndSort(Call& call) {
    changeRace(call);
    sortRace(call);
}

void changeForPutBack(Call& call, Rider& rider) {
    Random& random = call.world().random;
    changeAndSort(call);
    Bike& bike = rider.machine;
    call.world().race.can_put_back = !oneIn(random, 8);
    bike.crash_timer = oneIn(random, 4) ? 0 : RR_randF(random, 8);
    rider.info.racing = !oneIn(random, 6) && !rider.info.is_cop;
    rider.info.wrecked = false;
    rider.info.finished = false;
    // Others close behind and ahead.
    for (const TrackPos& place : call.world().race.order) {
        Rider& other = *call.world().riders.find(place.rider);
        if (oneIn(random, 3)) {
            other.machine.body.speed = RR_randF(random, 60);
        }
        if (&other != &rider && oneIn(random, 3)) {
            RR_racerInfoMove(call.ride().path, other.info, rider.info.node, RR_rand01(random));
            other.info.lap = rider.info.lap;
        }
    }
    sortRace(call);
}

void changeForRespawn(Call& call, Rider& rider) {
    Random& random = call.world().random;
    changeForPutBack(call, rider);
    Bike& bike = rider.machine;
    if (oneIn(random, 2)) {
        // Wet.
        for (GroundPoint& point : bike.obj.values) {
            point.now.surface = oneIn(random, 4) ? Surface::GRASS : Surface::WATER;
        }
        bike.water_depth = RR_randF(random, 1.4f);
        for (BikeWheel& wheel : bike.wheel.values) {
            wheel.state = static_cast<WheelState>(RR_randI(random, 4));
        }
    }
    bike.airborne_timer = oneIn(random, 6) ? RR_randF(random, 14) : 0;
    bike.extend_crash = oneIn(random, 5);
    bike.health = oneIn(random, 5) ? -5.0f : bike.health;
    rider.body.off_world = oneIn(random, 12);
    bike.off_world = oneIn(random, 12);
}

// Close to a vehicle, which may drive or stand.
void changeForPutBackInTraffic(Call& call, Rider& rider) {
    World& world = call.world();
    Random& random = world.random;
    changeForPutBack(call, rider);
    for (auto [id, car] : world.vehicles) {
        if (oneIn(random, 2)) {
            RR_racerInfoMove(call.ride().path, rider.info, car.node, car.t + between(random, -0.2f, 0.2f));
            sortRace(call);
        }
        if (oneIn(random, 2)) {
            car.body.speed = RR_randF(random, 60);
        }
    }
}

// Somewhere beside the road, and lost now and then.
void changeForPath(Call& call, Rider& rider) {
    World& world = call.world();
    Random& random = world.random;
    if (oneIn(random, 3)) {
        changeMode(call);
    }
    if (oneIn(random, 3)) {
        changePlayers(call);
    }
    Body& body = rider.body.body;
    const float most = oneIn(random, 3) ? 120.0f : 25.0f;
    vary(random, rider.path.normal.x, 0.3f);
    body.pos.x += between(random, -most, most);
    body.pos.y += between(random, -most, most);
    if (oneIn(random, 5)) {
        vary(random, body.axes.x, 1);
    }
    if (oneIn(random, 3)) {
        rider.path.off_since = oneIn(random, 2) ? -1 : RR_randF(random, world.race.time);
        rider.path.off_ridden = rider.machine.odometer - RR_randF(random, 400);
        world.phase_steps = static_cast<u32>(RR_randI(random, 100));
    }
    if (oneIn(random, 3)) {
        rider.info.off_track = oneIn(random, 2);
        rider.info.off_track_ridden = rider.info.off_track ? rider.machine.odometer - RR_randF(random, 100) : -1;
        rider.info.off_track_gain = RR_randF(random, 300);
    }
    if (oneIn(random, 3)) {
        rider.info.skipped = RR_randF(random, finishDist(call.ride().path, world.rules.mode) * 0.06f);
    }
    if (oneIn(random, 4)) {
        // As if he had been elsewhere so far.
        const int back = 2 * RR_randI(random, 4);
        if (rider.info.node >= back) {
            RR_racerInfoMove(call.ride().path, rider.info, rider.info.node - back, RR_rand01(random));
        }
    }
}

// Anywhere along the track, and also a little beyond its end; there are no police on the original's circuits.
float anywhereOn(Call& call) {
    const TrackPath& path = call.ride().path;
    return RR_randF(call.world().random, path.path_length + (path.start != 0 ? 0.0f : 200.0f));
}

// Police that are out already, and some that have crashed for a while.
void changePolice(Call& call) {
    Random& random = call.world().random;
    for (auto [id, rider] : call.world().riders) {
        if (!rider.info.is_cop || rider.control == RiderControl::PLAYER) {
            continue;
        }
        rider.is_active = !oneIn(random, 3);
        rider.machine.tumbling = oneIn(random, 2);
        rider.machine.crash_timer = RR_randF(random, 10);
    }
    call.changeRealFirst(0, anywhereOn(call));
}

void changeForRoadside(Call& call, Rider& rider) {
    changePolice(call);
    rider.control = RiderControl::COMPUTER;
    call.changeReal(1, anywhereOn(call));
}

// Busted, and on the ground for some time: the race may be over for them. The original has the police only with one player, and
// there ours does the same. With more it would end for all.
void changeForBusted(Call& call, Rider& rider) {
    changeForRespawn(call, rider);
    Random& random = call.world().random;
    for (auto [id, other] : call.world().riders) {
        other.control = id.index == 0 ? RiderControl::PLAYER : RiderControl::COMPUTER;
    }
    rider.info.busted = !rider.info.is_cop;
    rider.info.racing = false;
    rider.is_out = rider.info.busted;
    rider.machine.crash_timer = RR_randF(random, 12);
    sortRace(call);
}

// --- The checks ---

template <typename Function>
CallCheck racerCheck(const char* name, Function ours, void (*change)(Call&, Rider&), int variations, int only_every) {
    return {.function = name,
            .ours = [ours](Call& call) { ours(call, call.racer(0)); },
            .variations = variations,
            .vary = [change](Call& call, Random& random) {
                call.world().random.seed = RR_randNext(random);
                change(call, call.racer(0));
            },
            .only_every = only_every};
}

template <typename Function>
CallCheck raceCheck(const char* name, Function ours, void (*change)(Call&), int variations, int only_every) {
    return {.function = name,
            .ours = ours,
            .variations = variations,
            .vary = [change](Call& call, Random& random) {
                call.world().random.seed = RR_randNext(random);
                change(call);
            },
            .only_every = only_every};
}

// The original would have to wait until a new vehicle or a person is loaded, so none come in these races: there are no
// models, and no room for more people.
void tickWithoutTraffic(Call& call) {
    constexpr int CROWD = 1000;
    World& world = call.world();
    std::vector<VehicleModel> models;
    SlotList<Person> people;
    for (int i = 0; i < CROWD; i++) {
        people.add({});
    }
    std::swap(models, world.content.vehicles);
    std::swap(people, world.people);
    RR_raceTick(call.ride());
    std::swap(people, world.people);
    std::swap(models, world.content.vehicles);
}

// `put(ride, rider)` may put him elsewhere, and only then it is known where.
template <class Put>
void putOnGround(Call& call, Rider& rider, Put put) {
    std::vector<RideEvent> events;
    Ride ride = withWholeMap(call, rider, events);
    const World before = call.world();
    put(ride, rider);
    if (&ride.ground.map == &call.ride().ground.map) {
        return;
    }
    // The original only loads if it doesn't have that place yet.
    const GameMemory::GroundState ground = call.memory().groundAt(rider.machine.body.pos);
    if (ground == GameMemory::GroundState::COMING) {
        call.skip("onto ground that is being loaded");  // it doesn't wait for that, and finds none
    }
    if (ground == GameMemory::GroundState::LOADED) {
        call.world() = before;
        put(call.ride(), call.racer(0));
    }
}

void putBack(Call& call, Rider& rider) {
    bool is_put_back = false;
    putOnGround(call, rider, [&](Ride& ride, Rider& which) { is_put_back = RR_racerPutBack(ride, which, call.real(1), call.real(2), call.integer(3) != 0); });
    call.result(is_put_back);
}

void checkRespawn(Call& call, Rider& rider) {
    putOnGround(call, rider, [](Ride& ride, Rider& which) { RR_racerCheckRespawn(ride, which); });
}

void rubberBand(Call& call, Rider& rider) {
    RR_racerRubberBand(call.ride(), rider);
}

void changeForRubberBand(Call& call, Rider& rider) {
    changeAndSort(call);
    Random& random = call.world().random;
    rider.control = oneIn(random, 4) ? rider.control : RiderControl::PLAYER;
    rider.machine.obj[BikePoint::REAR_WHEEL].now.surface = static_cast<Surface>(RR_randI(random, SURFACE_COUNT));
}

// With one of the original's bugs off: only what it is about may differ.
CallCheck without(OriginalBug bug, CallCheck check, std::vector<std::string> may_differ) {
    check.without = bug;
    check.may_differ = std::move(may_differ);
    return check;
}

// Onto one of the straights that the slow bug is about, if the track has any.
void moveToStraight(Call& call, Rider& rider) {
    const TrackPath& path = call.ride().path;
    changeForPutBack(call, rider);
    std::vector<int> straights;
    for (int node = 0; node <= path.end; node += 2) {
        const Bezier2 curve = path.nodeCurve(node);
        if (RR_bezier2Radius(curve, RR_bezier2ExtremeT(curve)) == 0) {
            straights.push_back(node);
        }
    }
    if (!straights.empty()) {
        RR_racerInfoMove(path, rider.info, straights[static_cast<std::size_t>(RR_randI(call.world().random, static_cast<int>(straights.size())))], 0.1f);
        call.world().race.can_put_back = true;
        sortRace(call);
    }
}

void checkWithoutBugs(std::vector<RaceSetup>& races, int& failed) {
    const CallCheck put_back = racerCheck("RR_racerPutBack", putBack, changeForPutBack, 40, 1);
    const std::vector<std::string> how_fast = {"vel", "speed", "omega", "rpm", "gear", "engine", "slip_angle"};
    // Whether he is put back at all, so everything about him.
    const std::vector<std::string> all_of_him = {" bike ", " rider ", " info ", " path ", " status ", " cpu ", "the random seed", "order[", "the result", "g_can_put_back"};
    const auto run = [&](const std::vector<CallCheck>& checks) { failed += runCallTest("race_calls_test, bugs off", checks, races); };
    run({without(OriginalBug::SLOW_PUT_BACK_ON_STRAIGHTS, racerCheck("RR_racerPutBack", putBack, moveToStraight, 40, 1), how_fast),
         without(OriginalBug::RUBBER_BAND_ALWAYS, racerCheck("RR_racerRubberBand", rubberBand, changeForRubberBand, 4, 23), {"speed_scale", "gravity_scale"}),
         without(OriginalBug::EXACT_SCORE_ENDS_RACE, raceCheck("RR_racePost", [](Call& call) { RR_racePost(call.ride()); }, changeAndSort, 8, 4), {"is_over"})});
    run({without(OriginalBug::PUT_BACK_BEFORE_OTHERS, put_back, all_of_him)});
    run({without(OriginalBug::LONG_WAIT_ON_BRIDGE, put_back, all_of_him)});
}

}  // namespace

int main() {
    const std::vector<CallCheck> checks = {
        {.function = "RR_racerInfoReset", .ours = [](Call& call) { RR_racerInfoReset(call.ride().path, ownerOfInfo(call, 0).info); }},
        {.function = "RR_racerInfoDist", .ours = [](Call& call) { call.result(RR_racerInfoDist(call.ride(), ownerOfInfo(call, 0))); }, .only_every = 29},
        {.function = "RR_racerInfoAdvance",
         .ours = [](Call& call) { call.result(RR_racerInfoAdvance(call.ride().path, ownerOfInfo(call, 1).info, call.integer(2), call.real(3))); },
         .only_every = 31},
        racerCheck("RR_racerFollowPath", [](Call& call, Rider& rider) { RR_racerFollowPath(call.ride(), rider); }, changeForPath, 8, 3),
        racerCheck("RR_racerTrackUpdate", [](Call& call, Rider& rider) { call.result(RR_racerTrackUpdate(call.ride(), rider)); }, changeForPath, 4, 11),
        racerCheck("RR_racerFindNode", [](Call& call, Rider& rider) { call.result(RR_racerFindNode(call.ride(), rider)); }, changeForPath, 20, 1),
        racerCheck("RR_racerLeavePath", [](Call& call, Rider& rider) { RR_racerLeavePath(call.world(), rider); }, changeForPath, 2, 1),
        racerCheck("RR_racerPathReset", [](Call&, Rider& rider) { RR_racerPathReset(rider); }, changeForPath, 2, 1),
        racerCheck("RR_racerWayBack", [](Call& call, Rider& rider) { RR_racerWayBack(call.ride(), rider); }, changeForPath, 4, 3),
        racerCheck("RR_racerWayAhead", [](Call& call, Rider& rider) { RR_racerWayAhead(call.ride(), rider); }, changeForPath, 4, 3),
        racerCheck("RR_racerPutBackDist", [](Call& call, Rider& rider) { call.result(RR_racerPutBackDist(call.ride(), rider)); }, changeForPutBack, 10, 1),
        racerCheck("RR_racerPutBackSpeed", [](Call& call, Rider& rider) { call.result(RR_racerPutBackSpeed(rider)); }, changeForPutBack, 2, 1),
        racerCheck("RR_racerPutBack", putBack, changeForPutBack, 40, 1),
        racerCheck("RR_racerCheckRespawn", checkRespawn, changeForRespawn, 4, 41),
        racerCheck("RR_racerRubberBand", rubberBand, changeForRubberBand, 4, 23),
        raceCheck("RR_copSpawn", [](Call& call) { RR_copSpawn(call.ride(), call.realFirst(0)); }, changePolice, 100, 1),
        raceCheck("RR_raceTick", tickWithoutTraffic, changeRace, 12, 4),
        raceCheck("RR_racePost", [](Call& call) { RR_racePost(call.ride()); }, changeAndSort, 8, 4),
        {.function = "RR_raceStart",
         .ours = [](Call& call) {
             // Only here does the original plan who comes at the finish. Before, its empty list looks as if they had come.
             call.ride().world.race.has_finish_people = false;
             RR_raceStart(call.ride());
         }},
        raceCheck("RR_raceIsOver", [](Call& call) { call.result(RR_raceIsOver(call.ride())); }, changeAndSort, 8, 4),
    };
    std::vector<RaceSetup> races(standardRaces().begin(), standardRaces().end());
    // The original has no police on circuits. Ours places them right after the first lap too.
    races.push_back({.name = "three laps", .track = 38, .level = RaceLevel::LEVEL_2, .mode = GameMode::THREE_LAPS, .bike = 4, .police = 0, .driver = Driver::WILD, .seed = 9});
    races.push_back({.name = "deathmatch", .track = 40, .level = RaceLevel::LEVEL_3, .mode = GameMode::DEATHMATCH, .bike = 5, .police = 0, .driver = Driver::WILD, .seed = 10});
    races.push_back({.name = "ped hunt", .track = 9, .level = RaceLevel::LEVEL_1, .mode = GameMode::PED_HUNT, .bike = 6, .driver = Driver::STEADY, .seed = 11});
    races.push_back({.name = "chase", .track = 12, .level = RaceLevel::LEVEL_2, .mode = GameMode::COP, .bike = 27, .driver = Driver::WILD, .seed = 12});
    races.push_back({.name = "alone", .track = 13, .level = RaceLevel::LEVEL_1, .bike = 2, .riders = 1, .police = 0, .driver = Driver::STEADY, .seed = 13});
    for (RaceSetup& race : races) {
        // RR_raceTick would have to wait until they are loaded.
        race.left_out = {"RR_trafficSpawn", "RR_propSpawn"};
    }
    int failed = runCallTest("race_calls_test", checks, races);
    std::vector<RaceSetup> with_traffic(standardRaces().begin(), standardRaces().end());
    for (RaceSetup& race : with_traffic) {
        race.traffic_per_km = 9;
        race.left_out = {"RR_copSpawn", "RR_propSpawn"};
    }
    failed += runCallTest("race_calls_test, with traffic", {
        racerCheck("RR_racerPutBack", putBack, changeForPutBackInTraffic, 100, 1),
        racerCheck("RR_racerCheckRespawn", checkRespawn, changeForRespawn, 4, 41),
    }, with_traffic);
    failed += runCallTest("race_calls_test, busted", {
        racerCheck("RR_racerCheckRespawn", checkRespawn, changeForBusted, 8, 41),
    }, races);
    // By itself, so that it gets variations of its own.
    failed += runCallTest("race_calls_test, the roadside", {
        racerCheck("RR_racerPlaceRoadside", [](Call& call, Rider& rider) { call.result(RR_racerPlaceRoadside(call.ride(), rider, call.real(1))); }, changeForRoadside, 300, 1),
    });
    checkWithoutBugs(races, failed);
    return failed == 0 ? 0 : 1;
}
