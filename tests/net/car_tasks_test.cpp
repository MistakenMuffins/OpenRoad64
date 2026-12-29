// The driver of free cars: does it keep its lane, find its way, turn round, catch somebody and get past what stands in its way? On all of
// the ROM's tracks, with a small car, a pickup, a police car and a long truck. It also says how much of a step a hundred of them cost.
#include "session.hpp"

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <format>
#include <limits>
#include <mutex>
#include <thread>

#include "../assets/read_file.hpp"
#include "../road_input.hpp"
#include "assets/asset_names.hpp"
#include "assets/assets.hpp"
#include "game/cars/car_driver.hpp"
#include "game/cars/car_tuning.hpp"
#include "game/cars/free_cars.hpp"
#include "game/people/spawn.hpp"
#include "game/race/race_content.hpp"
#include "game/race/race_step.hpp"
#include "game/race/road_map.hpp"
#include "game/riders/pick.hpp"
#include "game/traffic/spawn.hpp"
#include "net/world_parts.hpp"
#include "worlds/added_world.hpp"
#include "worlds/road_maker.hpp"

namespace {

constexpr int SMALL_CAR = 3, PICKUP = 20, POLICE_CAR = 29, LONG_TRUCK = 41;
constexpr std::array<int, 4> MODELS = {SMALL_CAR, PICKUP, POLICE_CAR, LONG_TRUCK};

struct Setting {
    const Content& content;
    const WorldMap& map;
};

// A race with one player who stands at the start, and no other traffic.
World emptyRace(const Content& content, const TextId& track, int rate = 25, int computer_riders = 0) {
    World world;
    world.content = content;
    world.rules.steps_per_second = rate;
    world.rules.vehicles_per_km = 0;
    world.rules.people_per_km = 0;
    world.rules.police.per_km = 0;
    world.rules.police.most_riders = 0;
    world.rules.computer_riders.count = computer_riders;
    startRace(world, track);
    addRider(world, "Ann", content.bikes[0].id, RiderControl::PLAYER);
    if (computer_riders > 0) {
        addComputerRiders(world);
    }
    return world;
}

const TrackPath& pathOf(const World& world) { return *world.content.tracks.find(world.track)->path; }

// Until `goes_on` says no. How many seconds that took. The player rides along the race's road, no faster than `player_speed`.
template <typename GoesOn>
float runWhile(World& world, const WorldMap& map, float seconds, const GoesOn& goes_on, float player_speed = 0) {
    std::vector<RideEvent> events;
    const int steps = static_cast<int>(seconds * static_cast<float>(world.rules.steps_per_second));
    for (int i = 0; i < steps; i++) {
        std::vector<RiderInput> inputs(world.riders.slotCount());
        for (const auto [id, rider] : world.riders) {
            if (player_speed > 0 && rider.control == RiderControl::PLAYER) {
                inputs[id.index] = roadInput(world, rider, 3);
                inputs[id.index].throttle = rider.machine.body.speed < player_speed ? inputs[id.index].throttle : 0;
            }
        }
        events.clear();
        stepRace(world, map, inputs, events);
        tidyWorld(world);
        if (!goes_on()) {
            return static_cast<float>(i + 1) / static_cast<float>(world.rules.steps_per_second);
        }
    }
    return seconds;
}
void run(World& world, const WorldMap& map, float seconds) {
    runWhile(world, map, seconds, [] { return true; });
}

VehicleId addCar(World& world, int model, float dist, float dir = 1) {
    const VehicleId id = addVehicle(world, pathOf(world), model, dist, dir);
    takeOver(world, *world.vehicles.find(id));
    return id;
}

Vec2f posOf(const Vehicle& car) { return RR_vec3ToVec2(car.body.pos_next); }

struct RoadView {
    float offset;  // to the right of the middle, as it drives
    RoadSides sides;
};
RoadView viewOf(const World& world, const Vehicle& car) {
    const RoadMap& roads = *world.content.road_map;
    const CarWay& way = car.state.way;
    // In the step after it was put back it has none yet.
    const MapPlace place = way.curve == NO_CURVE ? roads.nearest(posOf(car)) : MapPlace{way.curve, way.t};
    const Vec2f along = roads.alongAt(place, way.is_against);
    const Vec2f to = RR_vec2Sub(posOf(car), roads.middleAt(place));
    return {to.x * along.y - to.y * along.x, roads.sidesAt(place, way.is_against)};
}

// Calls it for each number up to `count`, six at once: the tests share the PC.
template <typename Job>
void inParallel(std::size_t count, const Job& job) {
    constexpr int THREADS = 6;
    std::atomic<std::size_t> next = 0;
    std::vector<std::jthread> threads;
    for (int i = 0; i < THREADS; i++) {
        threads.emplace_back([&] {
            const ConsoleFloats floats;
            for (std::size_t number = next++; number < count; number = next++) {
                job(number);
            }
        });
    }
}

std::vector<TextId> trackIds(const Content& content) {
    std::vector<TextId> ids;
    for (const auto& [id, kind] : content.tracks) {
        ids.push_back(id);
    }
    return ids;
}

double percent(double part, double all) { return all > 0 ? 100 * part / all : 0; }

// --- The roads ---

// Which roads hang together, found without the search for trips: the least road of its group for each one.
std::vector<int> groupsOf(const RoadMap& roads) {
    std::vector<int> groups;
    for (int road = 0; road < roads.endCount() / 2; road++) {
        groups.push_back(road);
    }
    for (bool has_changed = true; has_changed;) {
        has_changed = false;
        for (int end = 0; end < roads.endCount(); end++) {
            for (const RoadExit& exit : roads.exits(end)) {
                int& own = groups[static_cast<std::size_t>(end / 2)];
                int& other = groups[static_cast<std::size_t>(exit.end / 2)];
                has_changed = has_changed || own != other;
                own = other = RR_minI(own, other);
            }
        }
    }
    return groups;
}

void testRoutes(const Setting& setting) {
    const RoadMap& roads = *setting.content.road_map;
    Random random;
    random.seed = 7;
    const std::vector<int> groups = groupsOf(roads);
    int found = 0, right = 0;
    constexpr int COUNT = 2000;
    for (int i = 0; i < COUNT; i++) {
        const MapPlace from = {RR_randI(random, roads.curveCount()), RR_rand01(random)};
        const MapPlace to = {RR_randI(random, roads.curveCount()), RR_rand01(random)};
        const bool is_against = RR_randI(random, 2) == 1;
        const RoadTrip trip = roads.findTrip(from, is_against, to);
        found += trip.is_found ? 1 : 0;
        // Each road begins at a junction that the one before it comes to, and going there road by road gets nearer each time.
        const auto group_of = [&](const MapPlace& place) { return groups[static_cast<std::size_t>(roads.curve(place.curve).road)]; };
        bool is_right = trip.dist >= 0 && trip.is_found == (group_of(from) == group_of(to));
        int end = RoadMap::endAhead(roads.curve(from.curve).road, trip.turns_round ? !is_against : is_against);
        for (const int next : trip.ends) {
            if (next == NO_END) {
                break;
            }
            is_right = is_right && std::ranges::any_of(roads.exits(end), [&](const RoadExit& exit) { return exit.end == next && !exit.is_sharp; });
            const RoadTrip rest = roads.findTrip(roads.placeAt(next), RoadMap::isAgainst(next), to);
            is_right = is_right && rest.is_found && rest.dist < trip.dist + 0.1f;
            end = next ^ 1;
        }
        right += is_right ? 1 : 0;
    }
    check(right == COUNT && found > COUNT / 2, std::format("{} of {} trips between any two places are found, and {} are right: the others are between roads that nothing joins", found, COUNT, right));

    int same = 0;
    constexpr int PLACES = 500;
    for (int i = 0; i < PLACES; i++) {
        const Vec2f pos = RR_vec2Add(roads.middleAt({RR_randI(random, roads.curveCount()), RR_rand01(random)}), {RR_rand01(random) * 400 - 200, RR_rand01(random) * 400 - 200});
        float nearest = std::numeric_limits<float>::max();
        for (int curve = 0; curve < roads.curveCount(); curve++) {
            float dist = 0;
            roads.nearestOn(curve, pos, dist);
            nearest = RR_minF(nearest, dist);
        }
        same += std::fabs(RR_vec2Distance(roads.middleAt(roads.nearest(pos)), pos) - nearest) < 0.01f ? 1 : 0;
    }
    check(same == PLACES, std::format("the quick search finds the same nearest road as looking at all of them, {} of {} times", same, PLACES));
}

// --- Alone on the road ---

void testDrives(const Setting& setting) {
    const std::vector<TextId> tracks = trackIds(setting.content);
    for (const int rate : {17, 25, 60}) {
        double all = 0, in_lane = 0, off_road = 0, metres = 0;
        std::mutex mutex;
        inParallel(tracks.size(), [&](std::size_t number) {
            World world = emptyRace(setting.content, tracks[number], rate);
            const VehicleId id = addCar(world, MODELS[number % MODELS.size()], pathOf(world).path_length * 0.3f, number % 3 == 0 ? -1.0f : 1.0f);
            double own_all = 0, own_lane = 0, own_off = 0, own_metres = 0;
            runWhile(world, setting.map, 60, [&] {
                const Vehicle& car = *world.vehicles.find(id);
                const RoadView view = viewOf(world, car);
                own_all += 1;
                own_lane += std::fabs(view.offset - view.sides.lane) < 1 ? 1 : 0;
                own_off += view.offset > view.sides.right || view.offset < -view.sides.left ? 1 : 0;
                own_metres += static_cast<double>(car.body.speed) / rate;
                return true;
            });
            const std::scoped_lock lock(mutex);
            all += own_all, in_lane += own_lane, off_road += own_off, metres += own_metres;
        });
        check(percent(in_lane, all) > 85 && percent(off_road, all) < 1,
              std::format("{} steps a second: {:.1f} % of the time in its lane, {:.2f} % off the road, {:.0f} m in a minute", rate, percent(in_lane, all), percent(off_road, all),
                          metres / static_cast<double>(tracks.size())));
    }
}

void testTurns(const Setting& setting) {
    const std::vector<TextId> tracks = trackIds(setting.content);
    std::atomic<int> turned = 0;
    std::atomic<int> tenths = 0;
    inParallel(tracks.size(), [&](std::size_t number) {
        World world = emptyRace(setting.content, tracks[number]);
        const VehicleId id = addCar(world, MODELS[number % MODELS.size()], pathOf(world).path_length * 0.4f);
        run(world, setting.map, 4);
        Vehicle& car = *world.vehicles.find(id);
        const Vec2f before = RR_vec3ToVec2(car.body.axes_next.x);
        const int road = world.content.road_map->curve(car.state.way.curve).road;
        giveTask(world, car, CarTask::TURN_ROUND);
        tenths += static_cast<int>(10 * runWhile(world, setting.map, 45, [&] { return world.vehicles.find(id)->orders.task == CarTask::TURN_ROUND; }));
        const Vehicle& after = *world.vehicles.find(id);
        const bool is_same_road = world.content.road_map->curve(after.state.way.curve).road == road;
        turned += after.orders.task == CarTask::DRIVE && after.state.way.tries == 0 && (!is_same_road || RR_vec2Dot(before, RR_vec3ToVec2(after.body.axes_next.x)) < 0.3f) ? 1 : 0;
    });
    const int count = static_cast<int>(tracks.size());
    check(turned >= count - 1, std::format("{} of {} turn round, in {:.1f} s, and then drive on", turned.load(), count, tenths / 10.0 / count));
}

void testGoesThere(const Setting& setting) {
    const std::vector<TextId> tracks = trackIds(setting.content);
    const RoadMap& roads = *setting.content.road_map;
    std::atomic<int> tried = 0, reached = 0;
    inParallel(tracks.size(), [&](std::size_t number) {
        World world = emptyRace(setting.content, tracks[number]);
        const VehicleId id = addCar(world, MODELS[number % MODELS.size()], pathOf(world).path_length * 0.4f);
        Vehicle& car = *world.vehicles.find(id);
        Random random;
        random.seed = static_cast<std::uint32_t>(number) + 1;
        const MapPlace from = roads.nearest(posOf(car));
        for (int i = 0; i < 200; i++) {
            const MapPlace to = {RR_randI(random, roads.curveCount()), RR_rand01(random)};
            const RoadTrip trip = roads.findTrip(from, false, to);
            if (!trip.is_found || trip.dist < 200 || trip.dist > 3000) {
                continue;
            }
            const Vec2f place = roads.middleAt(to);
            giveTask(world, car, CarTask::GO_TO, {.kind = AimKind::PLACE, .place = {place.x, place.y, 0}});
            runWhile(world, setting.map, 300, [&] { return !world.vehicles.find(id)->state.way.is_done; });
            const Vehicle& there = *world.vehicles.find(id);
            tried++;
            reached += there.state.way.is_done && RR_vec2Distance(posOf(there), place) < 10 ? 1 : 0;
            return;
        }
    });
    check(reached >= tried - 2 && tried > 40, std::format("{} of {} get to a place up to 3 km away and stop there", reached.load(), tried.load()));
}

void testLeavesTheRoad(const Setting& setting) {
    const std::vector<TextId> tracks = trackIds(setting.content);
    std::atomic<int> stopped = 0, back = 0;
    inParallel(tracks.size(), [&](std::size_t number) {
        World world = emptyRace(setting.content, tracks[number]);
        const VehicleId id = addCar(world, MODELS[number % MODELS.size()], pathOf(world).path_length * 0.3f);
        run(world, setting.map, 4);
        giveTask(world, *world.vehicles.find(id), CarTask::PULL_OVER);
        runWhile(world, setting.map, 40, [&] { return !world.vehicles.find(id)->state.way.is_done; });
        const RoadView view = viewOf(world, *world.vehicles.find(id));
        stopped += world.vehicles.find(id)->state.way.is_done && view.offset > view.sides.right * 0.4f ? 1 : 0;
        giveBack(world, *world.vehicles.find(id));
        runWhile(world, setting.map, 60, [&] {
            const Vehicle& car = *world.vehicles.find(id);
            return car.is_free && !car.state.way.is_done;
        });
        const Vehicle& car = *world.vehicles.find(id);
        back += !car.is_free || car.state.way.is_done ? 1 : 0;
    });
    const int count = static_cast<int>(tracks.size());
    check(stopped == count && back >= count - 2, std::format("{} of {} stop at the roadside, and {} get back to a lane of the race's road", stopped.load(), count, back.load()));
}

// --- With others ---

// A player at the start and a police car 30 m behind them or beside them. Flat out a bike is as fast as the car and loses less in bends, so
// that is only told.
void testChases(const Setting& setting) {
    const std::vector<TextId> tracks = trackIds(setting.content);
    constexpr std::array<float, 3> PLAYER_SPEEDS = {0, 30, 1000};
    std::array<std::atomic<int>, 3> reached = {};
    inParallel(tracks.size() * PLAYER_SPEEDS.size(), [&](std::size_t number) {
        const std::size_t kind = number % PLAYER_SPEEDS.size();
        World world = emptyRace(setting.content, tracks[number / PLAYER_SPEEDS.size()]);
        const RiderId player = (*world.riders.begin()).id;
        const VehicleId id = addCar(world, POLICE_CAR, 30);
        giveTask(world, *world.vehicles.find(id), CarTask::CHASE, {.kind = AimKind::RIDER, .rider = player});
        bool is_reached = false;
        runWhile(world, setting.map, 60, [&] { return !(is_reached = is_reached || world.vehicles.find(id)->state.way.is_done); }, PLAYER_SPEEDS[kind]);
        reached[kind] += is_reached ? 1 : 0;
    });
    const int count = static_cast<int>(tracks.size());
    check(reached[0] > count * 9 / 10 && reached[1] > count * 3 / 4,
          std::format("within a minute a chase gets to a player who stands on {} of {} tracks, to one who rides at 30 m/s on {}, and to one who rides flat out on {}", reached[0].load(), count,
                      reached[1].load(), reached[2].load()));
}

bool isTouching(const Vehicle& a, const Vehicle& b) {
    const Vec2f way = RR_vec2Sub(posOf(b), posOf(a));
    const Vec2f along = RR_vec3ToVec2(a.body.axes_next.x);
    const float side = std::fabs(way.x * along.y - way.y * along.x);
    return std::fabs(RR_vec2Dot(way, along)) < (a.length + b.length) * 0.5f && side < (a.width + b.width) * 0.5f;
}

// A car that stands in its lane: it drives round it. One that minds nobody doesn't.
void testGetsPast(const Setting& setting) {
    const std::vector<TextId> tracks = trackIds(setting.content);
    std::atomic<int> past = 0, hits = 0, careless_hits = 0;
    inParallel(tracks.size() * 2, [&](std::size_t number) {
        const bool is_careless = number % 2 == 1;
        World world = emptyRace(setting.content, tracks[number / 2]);
        const float dist = pathOf(world).path_length * 0.35f;
        const VehicleId standing = addCar(world, PICKUP, dist + 120);
        giveTask(world, *world.vehicles.find(standing), CarTask::NONE);
        const VehicleId id = addCar(world, MODELS[number / 2 % MODELS.size()], dist);
        world.vehicles.find(id)->orders.minds_others = !is_careless;
        bool has_hit = false;
        float farthest = 0;
        const Vec2f from = posOf(*world.vehicles.find(id));
        runWhile(world, setting.map, 40, [&] {
            const Vehicle& car = *world.vehicles.find(id);
            has_hit = has_hit || isTouching(car, *world.vehicles.find(standing));
            farthest = RR_maxF(farthest, RR_vec2Distance(posOf(car), from));
            return true;
        });
        if (is_careless) {
            careless_hits += has_hit ? 1 : 0;
        } else {
            hits += has_hit ? 1 : 0;
            past += farthest > 160 ? 1 : 0;
        }
    });
    const int count = static_cast<int>(tracks.size());
    check(past > count * 9 / 10 && hits < count / 10 && careless_hits > count / 2,
          std::format("{} of {} get past a car that stands in their lane, {} touch it; of those who mind nobody {} do", past.load(), count, hits.load(), careless_hits.load()));
}

// The same with a player on a bike that stands exactly where the car was told to drive, and with somebody on foot in its lane.
void testSparesPeople(const Setting& setting) {
    const std::vector<TextId> tracks = trackIds(setting.content);
    std::array<std::atomic<int>, 2> past = {}, hits = {};
    inParallel(tracks.size() * 2, [&](std::size_t number) {
        const bool is_on_foot = number % 2 == 1;
        World world = emptyRace(setting.content, tracks[number / 2]);
        run(world, setting.map, 1);  // only then the player is in their place
        const RiderId player = (*world.riders.begin()).id;
        const int model = MODELS[number / 2 % MODELS.size()];
        VehicleId id;
        PersonId person;
        if (is_on_foot) {
            const float dist = pathOf(world).path_length * 0.35f;
            const VehicleId marker = addVehicle(world, pathOf(world), PICKUP, dist + 100, 1);
            const Vec3f place = world.vehicles.find(marker)->body.pos_next;
            removeVehicle(world, marker);
            person = addPerson(world, place, 0, 0);
            id = addCar(world, model, dist);
        } else {
            const RacerInfo& info = world.riders.find(player)->info;
            id = addCar(world, model, info.node_dist + info.t * info.node_length + 120, -1);
            // The road's middle at the player, as this car sees it.
            const RoadMap& roads = *world.content.road_map;
            const Vec2f pos = RR_vec3ToVec2(world.riders.find(player)->machine.body.pos);
            const MapPlace place = roads.nearest(pos);
            Vec2f along = roads.alongAt(place, false);
            if (RR_vec2Dot(along, RR_vec3ToVec2(world.vehicles.find(id)->body.axes_next.x)) < 0) {
                along = {-along.x, -along.y};
            }
            const Vec2f to = RR_vec2Sub(pos, roads.middleAt(place));
            CarOrders& orders = world.vehicles.find(id)->orders;
            orders.has_offset = true;
            orders.offset = to.x * along.y - to.y * along.x;
        }
        const auto pos_of_them = [&] { return is_on_foot ? RR_vec3ToVec2(world.people.find(person)->body.pos) : RR_vec3ToVec2(world.riders.find(player)->machine.body.pos); };
        bool has_hit = false;
        float farthest = 0;
        const Vec2f from = posOf(*world.vehicles.find(id));
        runWhile(world, setting.map, 30, [&] {
            const Vehicle& car = *world.vehicles.find(id);
            farthest = RR_maxF(farthest, RR_vec2Distance(posOf(car), from));
            if (is_on_foot && world.people.find(person) == nullptr) {
                return true;
            }
            const Vec2f way = RR_vec2Sub(pos_of_them(), posOf(car));
            const Vec2f along = RR_vec3ToVec2(car.body.axes_next.x);
            has_hit = has_hit || (std::fabs(RR_vec2Dot(way, along)) < car.length * 0.5f && std::fabs(way.x * along.y - way.y * along.x) < car.width * 0.5f);
            return true;
        });
        past[number % 2] += farthest > 130 ? 1 : 0;
        hits[number % 2] += has_hit ? 1 : 0;
    });
    const int count = static_cast<int>(tracks.size());
    check(past[0] > count * 9 / 10 && hits[0] < count / 10, std::format("{} of {} get past a player who stands in their way, {} touch them", past[0].load(), count, hits[0].load()));
    check(past[1] > count * 9 / 10 && hits[1] < count / 10, std::format("{} of {} get past somebody on foot in their lane, {} touch them", past[1].load(), count, hits[1].load()));
}

void testFollowsAndFlees(const Setting& setting) {
    World world = emptyRace(setting.content, baseId(TRACK_BAYSIDE));
    const VehicleId ahead = addCar(world, SMALL_CAR, 400);
    world.vehicles.find(ahead)->orders.speed = 18;
    const VehicleId id = addCar(world, PICKUP, 300);
    giveTask(world, *world.vehicles.find(id), CarTask::FOLLOW, {.kind = AimKind::VEHICLE, .vehicle = ahead}, 20);
    run(world, setting.map, 30);
    const auto gap = [&] { return RR_vec2Distance(posOf(*world.vehicles.find(id)), posOf(*world.vehicles.find(ahead))); };
    check(world.vehicles.find(id)->state.way.is_done && std::fabs(gap() - 20) < 6, std::format("one follows another car {:.0f} m behind it, 20 were asked for", static_cast<double>(gap())));
    giveTask(world, *world.vehicles.find(id), CarTask::FLEE, {.kind = AimKind::VEHICLE, .vehicle = ahead}, 150);
    run(world, setting.map, 40);
    check(gap() > 140, std::format("and flees from it: {:.0f} m", static_cast<double>(gap())));
}

void testOrders(const Setting& setting) {
    World world = emptyRace(setting.content, baseId(TRACK_BAYSIDE));
    const VehicleId id = addCar(world, SMALL_CAR, 300);
    CarOrders& orders = world.vehicles.find(id)->orders;
    orders.has_offset = true;
    orders.offset = -2;
    orders.speed = 12;
    run(world, setting.map, 10);
    const float offset = viewOf(world, *world.vehicles.find(id)).offset;
    const float speed = world.vehicles.find(id)->body.speed;
    orders.most_speed = 6;
    run(world, setting.map, 5);
    const float limited = world.vehicles.find(id)->body.speed;
    check(std::fabs(offset + 2) < 0.7f && std::fabs(speed - 12) < 1 && std::fabs(limited - 6) < 1,
          std::format("orders: {:.1f} m beside the middle, {:.1f} m/s, and no more than {:.1f}", static_cast<double>(offset), static_cast<double>(speed), static_cast<double>(limited)));
}

// Many cars together, and the same from another PC's copy in the middle of it.
void testCrowd(const Setting& setting) {
    World world = emptyRace(setting.content, baseId(TRACK_BAYSIDE));
    const Random before = world.random;
    std::vector<VehicleId> cars;
    for (int i = 0; i < 100; i++) {
        cars.push_back(addCar(world, MODELS[static_cast<std::size_t>(i) % MODELS.size()], 100 + static_cast<float>(i) * 35, i % 2 == 0 ? 1.0f : -1.0f));
    }
    const RiderId player = (*world.riders.begin()).id;
    for (std::size_t i = 0; i < cars.size(); i++) {
        const CarTask task = static_cast<CarTask>(1 + i % (CAR_TASK_COUNT - 1));
        const Vec2f place = pathOf(world).nodes[20].pos;
        const Aim aim = task == CarTask::GO_TO ? Aim{.kind = AimKind::PLACE, .place = {place.x, place.y, 0}} : Aim{.kind = AimKind::RIDER, .rider = player};
        giveTask(world, *world.vehicles.find(cars[i]), task, aim);
    }
    run(world, setting.map, 10);
    expect(isWhole(world, setting.map), "another PC takes a race with cars that do every task");
    World copy = world;
    const auto start = std::chrono::steady_clock::now();
    run(world, setting.map, 20);
    const std::chrono::duration<double, std::micro> time = std::chrono::steady_clock::now() - start;
    run(copy, setting.map, 20);
    expect(partsOf(copy) == partsOf(world) && isWhole(world, setting.map), "and has the same one afterwards");
    expect(world.random.seed == before.seed, "no car draws a number of the race's chance");
    std::printf("  a hundred cars that do every task: %.0f microseconds a step\n", time.count() / 500);
}

// --- From other PCs ---

void testHostile(const Setting& setting) {
    World world = emptyRace(setting.content, baseId(TRACK_BAYSIDE));
    const VehicleId id = addCar(world, SMALL_CAR, 300);
    run(world, setting.map, 1);
    expect(isWhole(world, setting.map), "a race with a free car is taken");
    const auto refuses = [&](const auto& spoil) {
        World spoiled = world;
        spoil(spoiled.vehicles.find(id)->state.way);
        return !isWhole(spoiled, setting.map);
    };
    const RoadMap& roads = *world.content.road_map;
    const float nan = std::numeric_limits<float>::quiet_NaN();
    expect(refuses([&](CarWay& way) { way.curve = roads.curveCount(); }) && refuses([](CarWay& way) { way.curve = -2; }), "not on a road that there isn't");
    expect(refuses([&](CarWay& way) { way.aim_curve = roads.curveCount(); }) && refuses([&](CarWay& way) { way.road_curve = 1 << 30; }), "nor to one");
    expect(refuses([&](CarWay& way) { way.next_ends[2] = roads.endCount(); }) && refuses([](CarWay& way) { way.next_ends[0] = -5; }), "nor over one");
    expect(refuses([&](CarWay& way) { way.t = nan; }) && refuses([](CarWay& way) { way.aim_t = 1.5f; }) && refuses([](CarWay& way) { way.road_t = -1; }), "nor beside a curve's ends");
    expect(refuses([&](CarWay& way) { way.move_time = nan; }) && refuses([](CarWay& way) { way.stuck_time = -1; }) && refuses([&](CarWay& way) { way.road_height = nan; }), "nor without a time or a height");
    expect(refuses([](CarWay& way) { way.tries = -1; }) && refuses([](CarWay& way) { way.move_side = 5; }) && refuses([](CarWay& way) { way.next_distance = -1; }), "nor with odd numbers");

    // Any place that there is may come from there, however little it fits to where the car is.
    Random random;
    random.seed = 3;
    int taken = 0, whole = 0;
    for (int i = 0; i < 60; i++) {
        World odd = world;
        Vehicle& car = *odd.vehicles.find(id);
        CarWay& way = car.state.way;
        way.curve = RR_randI(random, roads.curveCount());
        way.aim_curve = RR_randI(random, roads.curveCount());
        way.road_curve = RR_randI(random, roads.curveCount());
        way.next_ends = {RR_randI(random, roads.endCount()), RR_randI(random, roads.endCount()), RR_randI(random, roads.endCount())};
        way.move = static_cast<CarMove>(RR_randI(random, CAR_MOVE_COUNT));
        way.tries = RR_randI(random, 10);
        car.orders.task = static_cast<CarTask>(RR_randI(random, CAR_TASK_COUNT));
        if (isWhole(odd, setting.map)) {
            taken++;
            run(odd, setting.map, 4);
            whole += isWhole(odd, setting.map) ? 1 : 0;
        }
    }
    check(taken > 30 && whole == taken, std::format("{} of {} cars with an odd way drive on", whole, taken));

    // Another world came in the middle of the race, with fewer roads or none.
    World without = world;
    without.content.road_map = nullptr;
    run(without, setting.map, 8);
    check(without.vehicles.find(id)->body.speed < 0.1f && isWhole(without, setting.map), "without roads it stops");
}

// --- A road that a mod has drawn ---

void testNewRoad() {
    WorldMap map = madeUpMap();
    WorldFile file;
    WorldRoad drawn;
    drawn.name = "New road";
    drawn.is_race = true;
    for (const Vec2f& place : {Vec2f{190, -1500}, Vec2f{170, -1200}, Vec2f{195, -900}, Vec2f{180, -500}}) {
        drawn.points.push_back({{place.x, place.y, made_up::hillHeight(place.y)}, 0});
    }
    file.roads.push_back(drawn);
    Mod mod = testMod("my_mod", 1, "");
    mod.files[WORLD_FILE] = writeWorld(file);
    ContentList<Track> tracks;
    const std::vector<Mod> mods = {mod};
    addWorlds(map, tracks, worldsOf(mods));
    expect(tracks.size() == 1, "a race over the drawn road");
    if (tracks.size() != 1) {
        return;
    }
    Content content = madeUpContent();
    content.vehicles.push_back({.width = 2.4f, .length = 5});
    takeWorld(content, map, tracks);
    World world = emptyRace(content, (*tracks.begin()).id);
    const VehicleId id = addVehicle(world, pathOf(world), 0, 100, 1);
    takeOver(world, *world.vehicles.find(id));
    const Vec2f from = posOf(*world.vehicles.find(id));
    int steps = 0, in_lane = 0;
    runWhile(world, map, 20, [&] {
        const RoadView view = viewOf(world, *world.vehicles.find(id));
        steps++;
        in_lane += std::fabs(view.offset - view.sides.lane) < 1 ? 1 : 0;
        return true;
    });
    const float gone = RR_vec2Distance(posOf(*world.vehicles.find(id)), from);
    check(gone > 200 && in_lane > steps * 8 / 10, std::format("on a road that a mod has drawn it goes {:.0f} m, {:.0f} % of the time in its lane", static_cast<double>(gone), percent(in_lane, steps)));
}

}  // namespace

int main(int argument_count, char** arguments) {
    startTests(argument_count, arguments);
    testNewRoad();
    if (std::string(TEST_ROM).empty()) {
        std::puts("skipped: no ROM");
        return finishTest("car_tasks_test");
    }
    const std::optional<Assets> assets = loadAssets(readWholeFile(TEST_ROM));
    expect(assets.has_value(), "the ROM gives its assets");
    if (assets) {
        const Content content = raceContent(*assets);
        const Setting setting = {content, assets->world};
        testRoutes(setting);
        testDrives(setting);
        testTurns(setting);
        testGoesThere(setting);
        testLeavesTheRoad(setting);
        testChases(setting);
        testGetsPast(setting);
        testSparesPeople(setting);
        testFollowsAndFlees(setting);
        testOrders(setting);
        testCrowd(setting);
        testHostile(setting);
    }
    return finishTest("car_tasks_test");
}
