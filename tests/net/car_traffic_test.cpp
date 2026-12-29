// Free cars and everybody else on the road: cars are taken over from the traffic and given back without a jump, the traffic, the
// computer's riders and the police get on with free ones that stand about or come towards them, and the traffic follows its orders.
// On the ROM's roads, and online. Needs the ROM.
//
// The cars here are driven by the test itself, so that it doesn't matter how game/cars/car_driver.cpp does it.
#include "session.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <format>
#include <functional>
#include <limits>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <thread>

#include "../assets/read_file.hpp"
#include "../road_input.hpp"
#include "assets/asset_names.hpp"
#include "assets/assets.hpp"
#include "game/cars/beside_road.hpp"
#include "game/cars/car_driver.hpp"
#include "game/cars/car_signals.hpp"
#include "game/cars/free_cars.hpp"
#include "game/core/angles.hpp"
#include "game/core/float_mode.hpp"
#include "game/race/live_changes.hpp"
#include "game/race/police_watch.hpp"
#include "game/race/race.hpp"
#include "game/race/race_content.hpp"
#include "game/race/race_step.hpp"
#include "game/race/rules.hpp"
#include "game/riders/pick.hpp"
#include "game/riders/way.hpp"
#include "game/traffic/spawn.hpp"
#include "game/traffic/traffic.hpp"
#include "net/world_parts.hpp"
#include "replay/replay.hpp"

namespace {

constexpr int TAXI = 3;
constexpr int POLICE_CAR = 29;

const TrackPath& pathOf(const World& world) { return *world.content.tracks.find(world.track)->path; }

std::vector<TextId> tracksOf(const Content& content) {
    std::vector<TextId> tracks;
    for (const auto& [id, track] : content.tracks) {
        if (track.path) {
            tracks.push_back(id);
        }
    }
    return tracks;
}

// Does something for each number, several at once.
void forEach(std::size_t count, const std::function<void(std::size_t)>& work) {
    std::atomic<std::size_t> next = 0;
    std::vector<std::jthread> threads;
    for (int i = 0; i < 6; i++) {
        threads.emplace_back([&] {
            const ConsoleFloats float_mode;
            for (std::size_t number = next++; number < count; number = next++) {
                work(number);
            }
        });
    }
}

// Without traffic of its own. One player stands at the start.
World emptyRace(const Content& content, const TextId& track, int steps_per_second = 25, int riders = 0) {
    World world;
    world.content = content;
    world.rules.steps_per_second = steps_per_second;
    world.rules.vehicles_per_km = 0;
    world.rules.police.per_km = 0;
    world.rules.police.most_riders = 0;
    world.rules.computer_riders.count = riders;
    world.rules.mode = content.tracks.find(track)->path->start != 0 ? GameMode::ONE_LAP : GameMode::THRASH;
    startRace(world, track);
    if (riders > 0) {
        addComputerRiders(world);
    } else {
        addRider(world, "Ann", content.bikes[0].id, RiderControl::PLAYER);
    }
    return world;
}

std::vector<RideEvent> step(World& world, const WorldMap& map) {
    std::vector<RideEvent> events;
    stepRace(world, map, std::vector<RiderInput>(world.riders.slotCount()), events);
    tidyWorld(world);
    return events;
}
void run(World& world, const WorldMap& map, float seconds) {
    for (int i = 0; i < static_cast<int>(seconds * static_cast<float>(world.rules.steps_per_second)); i++) {
        step(world, map);
    }
}

// A driver who keeps to that place across the road, seen as the car drives, `backward` against the race.
void steerAlong(const World& world, Vehicle& car, bool is_backward, float offset, float speed) {
    const Body& body = car.body;
    const Vec2f own = RR_vec3ToVec2(body.pos_next);
    const RoadAhead road(pathOf(world), {car.node, RR_clampF(car.t, 0, 1)}, is_backward, 60);
    const float now = road.here().offsetOf(own);
    const Vec2f way = RR_vec2Sub(road.spotAt(8 + body.speed * 0.5f).at(now + RR_clampF(offset - now, -2, 2)), own);
    const float turn = RR_angleDiff(RR_atan2Fast(way.y, way.x), body.euler_next.z);
    car.orders.has_controls = true;
    car.orders.controls = {.steer = RR_clampF(-turn * 2, -1, 1), .throttle = body.speed < speed ? 1.0f : 0.0f, .brake = body.speed > speed + 1 ? 0.5f : 0.0f};
}
float laneOf(const World& world, const Vehicle& car);
// In place of CarTask::REJOIN. A car whose controls somebody has doesn't come back by itself, so it is given back again in each step.
void bringBack(const World& world, Vehicle& car, float speed) {
    giveBack(world, car);
    if (car.is_free) {
        steerAlong(world, car, car.dir < 0, laneOf(world, car), speed);
    }
}
float laneOf(const World& world, const Vehicle& car) {
    return usualOffset(pathOf(world).nodes[static_cast<std::size_t>(car.node)], car, DriveMode::LANE) * car.dir;
}

// How a car moves from one step to the next.
struct Move {
    float jump = 0;   // metres away from where its speed takes it
    float up = 0;
    float turn = 0;   // radians
    float speed = 0;  // metres a second

    void takeMost(const Move& other) {
        jump = std::max(jump, other.jump);
        up = std::max(up, other.up);
        turn = std::max(turn, other.turn);
        speed = std::max(speed, other.speed);
    }
};
Move moveOf(const Body& before, const Body& now, float seconds) {
    const Vec3f way = RR_vec3Sub(now.pos_next, before.pos_next);
    const Vec3f ahead = RR_vec3Scale(before.axes_next.x, before.speed * seconds);
    return {.jump = RR_vec2Distance(RR_vec3ToVec2(way), RR_vec3ToVec2(ahead)),
            .up = std::fabs(way.z - ahead.z),
            .turn = std::fabs(RR_angleDiff(RR_atan2Fast(now.axes_next.x.y, now.axes_next.x.x), RR_atan2Fast(before.axes_next.x.y, before.axes_next.x.x))),
            .speed = std::fabs(now.speed - before.speed)};
}
std::string text(const Move& move) { return std::format("{:.2f} m, {:.2f} m up, {:.3f} rad, {:.2f} m/s", move.jump, move.up, move.turn, move.speed); }

// --- Taking over and giving back ---

// All over each track, in both directions.
void fillRoad(World& world, float space) {
    const TrackPath& path = pathOf(world);
    int number = 0;
    for (float dist = 60; dist < path.path_length - 150; dist += space) {
        number++;
        addVehicle(world, path, number % 44, dist, number % 2 == 0 ? 1.0f : -1.0f);
    }
}

// Whoever is given back in the same moment drives on as if nothing had been.
void testNothingHappens(const Content& content, const WorldMap& map) {
    const std::vector<TextId> tracks = tracksOf(content);
    std::mutex mutex;
    int cars = 0, at_once = 0;
    float farthest = 0;
    forEach(tracks.size() * 3, [&](std::size_t number) {
        constexpr int RATES[] = {17, 25, 60};
        World world = emptyRace(content, tracks[number / 3], RATES[number % 3]);
        fillRoad(world, 90);
        int own_cars = 0, own_at_once = 0;
        float own_farthest = 0;
        for (int i = 0; i < 6; i++) {
            run(world, map, 2);
            World other = world;
            for (auto [id, car] : other.vehicles) {
                own_cars++;
                takeOver(other, car);
                giveBack(other, car);
                own_at_once += car.is_free ? 0 : 1;
            }
            if (std::ranges::any_of(other.race.traffic, [&](VehicleId id) { return other.vehicles.find(id)->is_free; })) {
                continue;  // whoever is on their way back is in the way of the others
            }
            World alone = world;
            run(other, map, 3);
            run(alone, map, 3);
            for (const auto [id, car] : alone.vehicles) {
                const Vehicle* const same = other.vehicles.find(id);
                if (same != nullptr && !same->is_free) {
                    own_farthest = std::max(own_farthest, RR_vec3Distance(same->body.pos, car.body.pos));
                }
            }
        }
        const std::lock_guard lock(mutex);
        cars += own_cars;
        at_once += own_at_once;
        farthest = std::max(farthest, own_farthest);
    });
    check(at_once > cars * 99 / 100 && farthest < 0.1f, std::format("{} of {} cars that are taken over and given back in the same moment are back at once, and 3 s later at most {:.3f} m from where they would be", at_once, cars, farthest));
}

// Taken over, driven by the test for a while, and given back.
void testThereAndBack(const Content& content, const WorldMap& map) {
    const std::vector<TextId> tracks = tracksOf(content);
    std::mutex mutex;
    Move usual, taking, returning;
    int cars = 0, back = 0;
    float longest = 0;
    forEach(tracks.size() * 3, [&](std::size_t number) {
        constexpr int RATES[] = {17, 25, 60};
        const int rate = RATES[number % 3];
        const float seconds = 1.0f / static_cast<float>(rate);
        World world = emptyRace(content, tracks[number / 3], rate);
        fillRoad(world, 200);
        run(world, map, 4);
        std::map<std::uint32_t, Body> before;
        std::map<std::uint32_t, bool> was_free;
        std::map<std::uint32_t, float> time_back;
        Move own_usual, own_taking, own_returning;
        const std::set<std::uint32_t> chosen = [&] {
            std::set<std::uint32_t> all;
            for (const auto [id, car] : world.vehicles) {
                if (car.number % 3 != 0) {
                    all.insert(id.index);
                }
            }
            return all;
        }();
        const int own_cars = static_cast<int>(chosen.size());
        const int steps = 22 * rate;
        for (int i = 0; i < steps; i++) {
            for (auto [id, car] : world.vehicles) {
                before[id.index] = car.body;
                was_free[id.index] = car.is_free;
                if (!chosen.contains(id.index)) {
                    continue;
                }
                if (i == rate) {
                    takeOver(world, car);
                }
                // Half of them drive a little beside their lane meanwhile, so that they have to come back to it.
                const float beside = car.number % 2 == 0 ? -2.5f : 0;
                if (i >= 7 * rate) {
                    bringBack(world, car, 22);
                } else if (car.is_free) {
                    steerAlong(world, car, car.dir < 0, laneOf(world, car) + beside, 22);
                }
            }
            step(world, map);
            for (const auto [id, car] : world.vehicles) {
                const Move move = moveOf(before[id.index], car.body, seconds);
                const bool changes = was_free[id.index] != car.is_free;
                if (!chosen.contains(id.index)) {
                    own_usual.takeMost(move);
                } else if (i == rate) {
                    own_taking.takeMost(move);
                } else if (i > 7 * rate && !car.is_free && !time_back.contains(id.index)) {
                    if (!changes) {
                        own_returning.takeMost(move);  // the first step as one of the traffic
                        time_back[id.index] = static_cast<float>(i - 7 * rate) * seconds;
                    }
                }
            }
        }
        const std::lock_guard lock(mutex);
        usual.takeMost(own_usual);
        taking.takeMost(own_taking);
        returning.takeMost(own_returning);
        cars += own_cars;
        back += static_cast<int>(time_back.size());
        for (const auto& [id, time] : time_back) {
            longest = std::max(longest, time);
        }
    });
    std::printf("      at most in a step: the traffic %s\n      in the first step free %s\n      in the first step back %s\n", text(usual).c_str(), text(taking).c_str(), text(returning).c_str());
    check(back > cars * 97 / 100, std::format("{} of {} cars that were driven elsewhere for 6 s are back in the traffic, after {:.1f} s at most", back, cars, longest));
    check(taking.jump < 0.45f && returning.jump < 0.45f && taking.turn < 0.1f && returning.turn < 0.1f && taking.speed < 1.5f && returning.speed < 1.5f && returning.up < 0.45f && taking.up < 0.45f, "without a jump, a turn or another speed");
}

// --- The traffic and free cars ---

void turnCar(Vehicle& car, float angle) {
    Body& body = car.body;
    body.euler_next.z = body.euler.z = RR_angleWrap(body.euler_next.z + angle);
    body.quat_next = body.quat = RR_eulerToQuat(body.euler_next);
    body.axes_next = body.axes = RR_quatToAxes(body.quat_next);
}
void standStill(World& world, Vehicle& car) {
    takeOver(world, car);
    car.body.speed = car.body.speed_next = 0;
    car.body.vel = car.body.vel_next = {};
    car.orders.has_controls = true;
    car.orders.controls = {.brake = 1};
}

enum class InWay { STANDS, ACROSS, COMES, LEADS_SLOWLY };

// One car of the traffic drives towards a free one, which is 260 metres before it.
void testTrafficBrakes(const Content& content, const WorldMap& map) {
    constexpr const char* NAMES[] = {"stands in its lane", "stands across the road", "comes towards it in its lane", "drives slowly before it"};
    const std::vector<TextId> tracks = tracksOf(content);
    struct Result {
        int tries = 0, touches = 0;
        int other_levels = 0, slowed = 0;    // one of the two is on a bridge, and the other one below it
        int came_up = 0;    // the original's traffic was below the road, and came up from there right before the free car
        float hardest = 0;  // metres a second as they touch
    };
    std::array<Result, 4> results;
    std::mutex mutex;
    forEach(tracks.size() * 24, [&](std::size_t number) {
        const auto kind = static_cast<InWay>(number % 4);
        const float dir = number / 4 % 2 == 0 ? 1.0f : -1.0f;
        constexpr int RATES[] = {17, 25, 60};
        const int rate = RATES[number / 24 % 3];
        World world = emptyRace(content, tracks[number / 24], rate);
        const TrackPath& path = pathOf(world);
        const float place = path.path_length * (0.3f + 0.2f * static_cast<float>(number / 8 % 3));
        const float from = place - dir * 260;
        for (float dist = 0; dist < 300; dist += 5) {  // at junctions it stops anyway
            int node = 0;
            float t = 0;
            RacerInfo start;
            RR_racerInfoReset(path, start);
            RR_racerInfoPlaceAt(path, from + dir * dist, start, node, t);
            if (path.nodes[static_cast<std::size_t>(node)].type != RoadNodeType::POINT || path.nodes[static_cast<std::size_t>(node + 2)].type != RoadNodeType::POINT) {
                return;
            }
        }
        const VehicleId free_id = addVehicle(world, path, TAXI, place, kind == InWay::COMES ? -dir : dir);
        const VehicleId id = addVehicle(world, path, 5, from, dir);
        Vehicle& free = *world.vehicles.find(free_id);
        standStill(world, free);
        if (kind == InWay::ACROSS) {
            turnCar(free, 1.5f);
        }
        Result own = {.tries = 1};
        bool has_touched = false;
        float least_height = 1000;  // between them, as they come near
        float slowest = 1000;  // on the way to one on another level
        float height_near = 0;  // the most between them once it is too late to brake
        for (int i = 0; i < 25 * rate; i++) {
            Vehicle& now = *world.vehicles.find(free_id);
            const Vehicle& car = *world.vehicles.find(id);
            if (kind == InWay::COMES || kind == InWay::LEADS_SLOWLY) {
                const float lane = laneOf(world, car) * car.dir * now.dir;
                const float gap = std::fabs(gapAlong(path, now.dist, car.dist));
                steerAlong(world, now, now.dir < 0, kind == InWay::COMES && now.dir == car.dir ? -lane : lane, kind == InWay::COMES ? (gap < 25 ? 0.0f : 12.0f) : 8.0f);
            }
            step(world, map);
            const float gap = std::fabs(gapAlong(path, car.dist, now.dist)) - car.length * 0.5f - now.state.beside.half_length;
            if (gapAlong(path, car.dist, now.dist) * dir > 0) {
                slowest = std::min(slowest, car.body.speed);
            }
            if (gap < 80) {
                least_height = std::min(least_height, std::fabs(car.body.pos.z - now.body.pos.z));
            }
            if (gap > 0 && gap < 20) {
                height_near = std::max(height_near, std::fabs(car.body.pos.z - now.body.pos.z));
            }
            if (!has_touched && gap < 0 && std::fabs(car.body.pos.z - now.body.pos.z) < 3 && std::fabs(car.offset - now.offset) < car.width * 0.5f + now.state.beside.half_width) {
                has_touched = true;
                own.touches = 1;
                own.hardest = car.body.speed;
            }
        }
        const std::lock_guard lock(mutex);
        Result& all = results[static_cast<std::size_t>(kind)];
        if (least_height > 8 && least_height < 1000) {
            all.other_levels++;
            all.slowed += slowest < 25 ? 1 : 0;
            return;
        }
        if (height_near > OTHER_LEVEL) {
            all.came_up++;
            return;
        }
        all.tries++;
        all.touches += own.touches;
        all.hardest = std::max(all.hardest, own.hardest);
    });
    int other_levels = 0, slowed = 0, came_up = 0;
    for (std::size_t i = 0; i < results.size(); i++) {
        const Result& result = results[i];
        // Whoever comes towards them drives up to them once they stand.
        check(result.tries > 250 && (result.touches < result.tries / 50 || NAMES[i] == NAMES[2]) && result.hardest < 9,
              std::format("one of the traffic brakes for a free car that {}: {} tries, {} touch, at {:.1f} m/s at most", NAMES[i], result.tries, result.touches, result.hardest));
        other_levels += result.other_levels;
        slowed += result.slowed;
        came_up += result.came_up;
    }
    check(other_levels > 0 && slowed == 0, std::format("but {} on another level don't stop it", other_levels));
    std::printf("      not judged: %d where it drove more than %.1f m above or below the free car until just before it\n", came_up, static_cast<double>(OTHER_LEVEL));
}

// A police car that chases takes no notice of junctions. But a free car can stand across one.
void testPoliceAtJunctions(const Content& content, const WorldMap& map) {
    constexpr float FAST = 2;  // metres a second
    const std::vector<TextId> tracks = tracksOf(content);
    std::atomic<int> tries = 0, hits = 0;
    forEach(tracks.size(), [&](std::size_t number) {
        World start = emptyRace(content, tracks[number]);
        run(start, map, 1);
        const TrackPath& path = pathOf(start);
        float dist = 0;
        for (int node = 0; node < path.nodeCount() - 8; node += 2) {
            const float length = RR_bezier2LengthRough(path.nodeCurve(node));
            const float middle = dist + length * 0.5f;
            dist += length;
            if (path.nodes[static_cast<std::size_t>(node)].type == RoadNodeType::POINT || middle < 400) {
                continue;
            }
            World world = start;
            const VehicleId free_id = addVehicle(world, path, TAXI, middle, 1);
            standStill(world, *world.vehicles.find(free_id));
            turnCar(*world.vehicles.find(free_id), 1.5f);
            const VehicleId police_id = addVehicle(world, path, POLICE_CAR, middle - 200, 1);
            world.vehicles.find(police_id)->mode = world.vehicles.find(police_id)->new_mode = DriveMode::OVERTAKE;
            bool was_on_other_level = false, has_hit = false;
            for (int i = 0; i < 16 * 25 && !has_hit; i++) {
                step(world, map);
                const Vehicle& police = *world.vehicles.find(police_id);
                const Vehicle& free = *world.vehicles.find(free_id);
                const float gap = std::fabs(police.dist - free.dist);
                const float height = std::fabs(police.body.pos.z - free.body.pos.z);
                was_on_other_level = was_on_other_level || (gap < 40 && height > OTHER_LEVEL);
                has_hit = police.body.speed > FAST && height < 3 && gap < police.length * 0.5f + free.state.beside.half_length &&
                          std::fabs(police.offset - free.offset) < police.width * 0.5f + free.state.beside.half_width;
            }
            if (!was_on_other_level) {
                tries++;
                hits += has_hit ? 1 : 0;
            }
        }
    });
    check(tries > 150 && hits < tries / 30, std::format("a police car in a chase brakes for a free car across a junction: {} of {} hit it", hits.load(), tries.load()));
}

// Whoever has a car's controls keeps it, whatever others have told it before. And nobody is given back where the traffic stands for good.
void testWhoseItIs(const Content& content, const WorldMap& map) {
    World world = emptyRace(content, baseId(TRACK_BAYSIDE));
    world.rules.police.car_chase_seconds = 2;
    run(world, map, 5);
    Vehicle& car = *world.vehicles.find(addVehicle(world, pathOf(world), TAXI, 600, 1));
    Vehicle& police = *world.vehicles.find(addVehicle(world, pathOf(world), POLICE_CAR, 900, -1));
    run(world, map, 0.2f);
    takeOver(world, car);
    turnCar(car, 0.5f);
    giveBack(world, car);
    turnCar(car, -0.5f);
    startChase(world, police, firstPlayer(world)->machine.racer);
    for (Vehicle* const one : {&car, &police}) {
        one->orders.has_controls = true;
        one->orders.controls = {.brake = 1};
        one->body.vel = one->body.vel_next = {};
        one->body.speed = one->body.speed_next = 0;
    }
    run(world, map, 3);
    check(car.is_free && car.orders.has_controls && police.is_free && police.orders.has_controls && !wantsSiren(police), "a car whose controls somebody has isn't taken from them, on its way back or after a chase");
    car.orders.has_controls = false;
    run(world, map, 3);  // its own driver may have to go to its lane first
    check(!car.is_free, "without them it comes back");

    Vehicle& first = *world.vehicles.find(addVehicle(world, pathOf(world), TAXI, 8, 1));
    run(world, map, 0.04f);
    takeOver(world, first);
    bool was_stopped = false;
    for (int i = 0; i < 20 * 25; i++) {
        bringBack(world, first, 15);
        was_stopped = was_stopped || (!first.is_free && first.body.speed == 0);
        step(world, map);
    }
    check(!first.is_free && !was_stopped && first.dist > 200, std::format("one that is given back right at the start drives on, {:.0f} m by now", first.dist));
}

// The traffic never changes a free car, not even a police car that sends all others to the edge of the road.
void testLeftAlone(const Content& content, const WorldMap& map) {
    const auto drive = [&](bool has_police) {
        World world = emptyRace(content, baseId(TRACK_BAYSIDE));
        run(world, map, 5);
        const float front = world.race.order[static_cast<std::size_t>(world.race.front)].dist;
        const VehicleId free = addVehicle(world, pathOf(world), TAXI, front + 60, 1);
        const VehicleId other = addVehicle(world, pathOf(world), TAXI, front + 110, 1);
        takeOver(world, *world.vehicles.find(free));
        if (has_police) {
            const VehicleId police = addVehicle(world, pathOf(world), POLICE_CAR, front + 5, 1);
            world.vehicles.find(police)->chase_time = 60;
        }
        for (int i = 0; i < 8 * 25; i++) {
            steerAlong(world, *world.vehicles.find(free), false, laneOf(world, *world.vehicles.find(free)), 10);
            step(world, map);
        }
        return std::pair{*world.vehicles.find(free), *world.vehicles.find(other)};
    };
    const auto [alone, other_alone] = drive(false);
    const auto [overtaken, other_overtaken] = drive(true);
    check(other_alone.mode == DriveMode::LANE && other_overtaken.mode == DriveMode::EDGE, "a police car in a chase sends the traffic to the edge");
    check(overtaken.mode == alone.mode && overtaken.new_mode == alone.new_mode && overtaken.body.speed == alone.body.speed && RR_vec3Distance(overtaken.body.pos, alone.body.pos) == 0,
          "but not a free car, which drives as if nobody were there");
}

// Whoever has crashed isn't put back into a free car.
void testPutBack(const Content& content, const WorldMap& map) {
    const auto crash = [&](std::optional<float> car_dist) {
        World world = emptyRace(content, baseId(TRACK_BAYSIDE));
        run(world, map, 5);
        if (car_dist) {
            standStill(world, *world.vehicles.find(addVehicle(world, pathOf(world), TAXI, *car_dist, 1)));
            step(world, map);
        }
        Rider& rider = *firstPlayer(world);
        rider.machine.crash_timer = 6;
        for (int i = 0; i < 5 * 25 && firstPlayer(world)->machine.crash_timer > 0; i++) {
            step(world, map);
        }
        expect(firstPlayer(world)->machine.crash_timer == 0, "they are put back");
        return trackPosOf(world, *firstPlayer(world)).dist;
    };
    const float usual = crash({});
    const float moved = crash(usual + 3);
    check(moved > usual + 15 && moved < usual + 45, std::format("somebody is put back {:.0f} m further on, past the free car that stands there", moved - usual));
}

// Some track of a mod may have no path at all. Without riders, as those can't ride there yet.
void testNoPath(const Content& content, const WorldMap& map) {
    World world;
    world.content = content;
    world.content.tracks.find(baseId(TRACK_BAYSIDE))->path = nullptr;
    world.rules.steps_per_second = 25;
    startRace(world, baseId(TRACK_BAYSIDE));
    const World usual = emptyRace(content, baseId(TRACK_BAYSIDE));
    const Vec3f place = firstPlayer(usual)->machine.body.pos;
    const VehicleId id = addFreeCar(world, POLICE_CAR, place, 0);
    run(world, map, 1);
    startChase(world, *world.vehicles.find(id), {0, 1});
    run(world, map, 1);
    endChase(*world.vehicles.find(id));
    run(world, map, 1);
    giveBack(world, *world.vehicles.find(id));
    run(world, map, 2);
    const Vehicle* const car = world.vehicles.find(id);
    check(car != nullptr && isWhole(car->state) && std::isfinite(car->body.pos.x) && std::isfinite(car->body.pos.z), "without a path a free car stays where it is, whatever it is told");
}

// What another PC may send, and what it may not.
void testHostile(const Content& content, const WorldMap& map) {
    World start = emptyRace(content, baseId(TRACK_BAYSIDE));
    run(start, map, 1);
    for (int i = 0; i < 12; i++) {
        const VehicleId id = addVehicle(start, pathOf(start), i % 2 == 0 ? POLICE_CAR : TAXI, 200 + static_cast<float>(i) * 40, i % 3 == 0 ? 1.0f : -1.0f);
        takeOver(start, *start.vehicles.find(id));
    }
    run(start, map, 1);
    expect(isWhole(start, map), "a race with free cars is whole");
    bool is_refused = true;
    for (const float bad : {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(), -1e9f}) {
        for (float CarBeside::* const member : {&CarBeside::height, &CarBeside::along_speed, &CarBeside::side_speed, &CarBeside::half_length, &CarBeside::half_width}) {
            World world = start;
            world.vehicles.find(world.race.traffic[0])->state.beside.*member = bad;
            is_refused = is_refused && !isWhole(world, map);
        }
        World world = start;
        world.vehicles.find(world.race.traffic[0])->state.duty.waited = bad;
        is_refused = is_refused && !isWhole(world, map);
    }
    check(is_refused, "a number that is none, endless or far too small is refused");
    Random random{5};
    int out = 0;
    for (int round = 0; round < 60; round++) {
        World world = start;
        for (auto [id, car] : world.vehicles) {
            car.is_free = RR_randI(random, 2) == 0;
            car.chase = static_cast<CarChase>(RR_randI(random, CAR_CHASE_COUNT));
            car.chased = {static_cast<std::uint32_t>(RR_randI(random, 12)), 1};
            car.chase_time = RR_randF(random, 5);
            car.signals.siren = static_cast<SirenChoice>(RR_randI(random, 3));
            car.orders.task = static_cast<CarTask>(RR_randI(random, 4));
            car.orders.minds_riders = static_cast<MindsRiders>(RR_randI(random, MINDS_RIDERS_COUNT));
            car.state.duty = {.is_chasing = RR_randI(random, 2) == 0, .goes_back = RR_randI(random, 2) == 0, .waited = RR_randF(random, 10)};
            car.state.beside.is_at_road = RR_randI(random, 2) == 0;
            car.state.beside.along_speed = RR_randF(random, 100) - 50;
            car.state.beside.half_length = RR_randF(random, 100);
        }
        out += isWhole(world, map) ? 0 : 1;
        run(world, map, 4);
        out += isWhole(world, map) ? 0 : 1;
    }
    check(out == 0, "and whatever else a hostile PC could send is driven with");
}

// --- Orders for one that stays in the traffic ---

// Moves a rider there, as they stand.
void putRider(Rider& rider, const Vec3f& place) {
    const Vec3f way = RR_vec3Sub(place, rider.machine.body.pos_next);
    for (Body* const body : {&rider.machine.body, &rider.body.body}) {
        body->pos = RR_vec3Add(body->pos, way);
        body->pos_next = RR_vec3Add(body->pos_next, way);
        body->vel = body->vel_next = {};
    }
}

void testOrders(const Content& content, const WorldMap& map) {
    constexpr float FROM = 900;
    const World start = [&] {
        World world = emptyRace(content, baseId(TRACK_BAYSIDE));
        run(world, map, 5);
        return world;
    }();
    // What is told to a car, and where and how fast it is after some time.
    const auto drive = [&](float dir, float seconds, const std::function<void(World&, Vehicle&)>& tell) {
        World world = start;
        const VehicleId id = addVehicle(world, pathOf(world), TAXI, FROM, dir);
        tell(world, *world.vehicles.find(id));
        run(world, map, seconds);
        return *world.vehicles.find(id);
    };
    const Vehicle usual = drive(1, 8, [](World&, Vehicle&) {});
    const Vehicle slow = drive(1, 8, [](World&, Vehicle& car) { car.orders.speed = 12; });
    const Vehicle fast = drive(1, 8, [](World&, Vehicle& car) { car.orders.speed = 45; });
    const Vehicle limited = drive(1, 8, [](World&, Vehicle& car) {
        car.orders.speed = 45;
        car.orders.most_speed = 20;
    });
    check(std::fabs(usual.body.speed - 30 * usual.speed_scale) < 0.1f && std::fabs(slow.body.speed - 12) < 0.1f && std::fabs(fast.body.speed - 45) < 0.1f && std::fabs(limited.body.speed - 20) < 0.1f,
          std::format("traffic drives as fast as it is told: {:.0f}, {:.0f}, {:.0f} and {:.0f} m/s", usual.body.speed, slow.body.speed, fast.body.speed, limited.body.speed));
    for (const float dir : {1.0f, -1.0f}) {
        const Vehicle left = drive(dir, 8, [](World&, Vehicle& car) {
            car.orders.has_offset = true;
            car.orders.offset = -2;
        });
        check(std::fabs(left.offset * dir + 2) < 0.5f && !left.is_free, std::format("and where it is told: {:.1f} m to its right", left.offset * dir));
    }

    // Behind another one that stands.
    const auto behindOther = [&](bool minds_others) {
        World world = start;
        const VehicleId other = addVehicle(world, pathOf(world), TAXI, FROM + 150, 1);
        world.vehicles.find(other)->orders.most_speed = 0.001f;
        world.vehicles.find(other)->body.speed = 0;
        const VehicleId id = addVehicle(world, pathOf(world), TAXI, FROM, 1);
        world.vehicles.find(id)->orders.minds_others = minds_others;
        run(world, map, 12);
        return world.vehicles.find(id)->dist - world.vehicles.find(other)->dist;
    };
    check(behindOther(true) < 0 && behindOther(false) > 50, "one that minds nobody drives through whoever stands there");

    // A rider stands in its lane.
    float nearest = 0;  // that the car's middle came to them
    const auto beforeRider = [&](float dir, const std::function<void(World&, Vehicle&)>& tell) {
        World world = start;
        const VehicleId marker = addVehicle(world, pathOf(world), TAXI, FROM + dir * 150, dir);
        run(world, map, 0.2f);
        const Vec3f place = world.vehicles.find(marker)->body.pos_next;
        removeVehicle(world, marker);
        const VehicleId id = addVehicle(world, pathOf(world), TAXI, FROM, dir);
        tell(world, *world.vehicles.find(id));
        nearest = 1000;
        for (int i = 0; i < 11 * 25; i++) {
            putRider(*firstPlayer(world), {place.x, place.y, place.z + 0.6f});  // they would roll down a slope
            step(world, map);
            nearest = std::min(nearest, RR_vec3Distance(world.vehicles.find(id)->body.pos, place));
        }
        const Vehicle& car = *world.vehicles.find(id);
        const Vec3f way = RR_vec3Sub(place, car.body.pos);
        return RR_vec3Dot(way, car.body.axes.x);
    };
    for (const float dir : {1.0f, -1.0f}) {
        const float usually = beforeRider(dir, [](World&, Vehicle&) {});
        const float ordered = beforeRider(dir, [](World&, Vehicle& car) { car.orders.minds_riders = MindsRiders::YES; });
        const float by_rule = beforeRider(dir, [](World& world, Vehicle&) { world.rules.traffic_minds_riders = true; });
        const float excepted = beforeRider(dir, [](World& world, Vehicle& car) {
            world.rules.traffic_minds_riders = true;
            car.orders.minds_riders = MindsRiders::NO;
        });
        check(usually < 0 && excepted < 0 && ordered > 3 && ordered < 12 && by_rule > 3 && by_rule < 12,
              std::format("it waits {:.1f} m before a rider if it is told to, or {:.1f} m if all are; else it drives on", ordered, by_rule));
        const float free = beforeRider(dir, [](World& world, Vehicle& car) {
            takeOver(world, car);
            car.orders.minds_riders = MindsRiders::YES;
        });
        check(free > 2 || nearest > 2.2f, std::format("a free one waits too, or drives round them: never nearer than {:.1f} m", nearest));
    }
}

// --- Police cars ---

struct PoliceCarRace {
    World world;
    const WorldMap& map;
    VehicleId id;
    RiderId player;
    PoliceWatch watch;
    std::vector<PoliceEvent> events;

    PoliceCarRace(const Content& content, const WorldMap& world_map, float dist, float dir, float chase_seconds = 8) : world(emptyRace(content, baseId(TRACK_BAYSIDE))), map(world_map) {
        world.rules.police.car_chase_seconds = chase_seconds;
        ::run(world, map, 5);
        id = addVehicle(world, pathOf(world), POLICE_CAR, dist, dir);
        player = firstPlayer(world)->machine.racer;
        watch.startRace();
    }
    Vehicle& car() { return *world.vehicles.find(id); }
    // The test drives it to its lane if it is on its way back.
    void run(float seconds) {
        for (int i = 0; i < static_cast<int>(seconds * 25); i++) {
            if (world.vehicles.find(id) != nullptr && car().is_free && car().orders.task == CarTask::REJOIN) {
                bringBack(world, car(), 15);
            }
            step(world, map);
            const std::vector<PoliceEvent> all = watch.step(world);
            std::ranges::copy_if(all, std::back_inserter(events), [](const PoliceEvent& event) { return event.kind != PoliceEventKind::SIGHT; });
        }
    }
    // One chase, which has ended like that.
    bool wasOneChase(ChaseEnd end) const { return events.size() == 2 && events[0].kind == PoliceEventKind::CHASE_START && events[1].kind == PoliceEventKind::CHASE_END && events[1].end == end; }
    bool isTraffic() { return !car().is_free && car().mode == DriveMode::LANE && !wantsSiren(car()) && !chasedBy(world, car()); }
};

void testPoliceCars(const Content& content, const WorldMap& map) {
    const auto begin = [&](float dist, float dir) {
        PoliceCarRace race(content, map, dist, dir);
        race.run(1);
        expect(!wantsSiren(race.car()) && startChase(race.world, race.car(), race.player), "a police car can be sent after somebody");
        return race;
    };
    {
        PoliceCarRace race = begin(900, -1);
        const bool is_free = race.car().is_free;
        race.run(2);
        check(is_free && race.car().is_free && wantsSiren(race.car()) && race.car().orders.task == CarTask::CHASE && chasedBy(race.world, race.car()) == race.player, "one that comes the other way is taken over for it, with its siren");
        race.run(8);
        check(race.isTraffic() && race.wasOneChase(ChaseEnd::GAVE_UP), "after its time it gives up and is one of the traffic again");
    }
    {
        PoliceCarRace race = begin(500, 1);
        const bool was_free = race.car().is_free;
        race.run(6);
        check(!was_free && race.car().is_free && wantsSiren(race.car()), "one that drives along turns round for a rider who stays behind it, a little later");
        endChase(race.car());
        race.run(3);
        check(race.isTraffic() && race.wasOneChase(ChaseEnd::CALLED_OFF), "called off it goes back");
    }
    {
        PoliceCarRace race = begin(900, -1);
        race.run(1);
        RacerInfo& info = race.world.riders.find(race.player)->info;
        info.racing = false;
        info.busted = true;
        race.run(3);
        check(race.isTraffic() && race.wasOneChase(ChaseEnd::CAUGHT), "so it does when they have been caught");
    }
    {
        PoliceCarRace race = begin(900, -1);
        race.run(1);
        addRider(race.world, "Bob", content.bikes[0].id, RiderControl::PLAYER);
        race.run(1);
        race.world.riders.remove(race.player);
        race.run(3);
        check(race.isTraffic() && race.wasOneChase(ChaseEnd::LOST), "or have left the race");
    }
    {
        PoliceCarRace race = begin(900, -1);
        race.run(1);
        takeOver(race.world, race.car());
        race.run(3);
        check(race.car().is_free && race.car().orders.task == CarTask::DRIVE && !wantsSiren(race.car()) && race.wasOneChase(ChaseEnd::CALLED_OFF), "one that a mod takes over then is the mod's");
        startChase(race.world, race.car(), race.player);
        race.run(9);
        check(race.car().is_free && race.car().orders.task == CarTask::DRIVE && race.events.size() == 4 && race.events.back().end == ChaseEnd::GAVE_UP, "and stays free after another chase");
    }
    {
        PoliceCarRace race = begin(900, -1);
        race.run(1);
        giveTask(race.world, race.car(), CarTask::PULL_OVER);
        race.run(3);
        check(race.car().is_free && race.car().orders.task == CarTask::PULL_OVER && race.wasOneChase(ChaseEnd::CALLED_OFF), "another task ends the chase as well");
    }
    {
        // One that no mod has told anything.
        PoliceCarRace race(content, map, 5, 1);
        race.car().chase_time = 60;
        race.car().body.speed = 0;  // it can't drive on so near to the start
        race.run(0.4f);
        const bool has_chased = wantsSiren(race.car()) && race.events.size() == 1;
        takeOver(race.world, race.car());
        race.run(0.2f);
        check(has_chased && race.wasOneChase(ChaseEnd::CALLED_OFF) && !wantsSiren(race.car()), "taking over a usual one ends its chase");
        race.car().body.vel = {};
        giveBack(race.world, race.car());
        const bool was_at_once = !race.car().is_free;
        race.run(0.2f);
        check(was_at_once && race.events.size() == 3 && race.events.back().kind == PoliceEventKind::CHASE_START, "and given back it goes on with it");
    }
    {
        PoliceCarRace race(content, map, 300, 1);
        race.car().signals.siren = SirenChoice::ON;
        const bool is_on = wantsSiren(race.car());
        race.car().signals.siren = SirenChoice::OFF;
        race.car().mode = DriveMode::OVERTAKE;
        check(is_on && !wantsSiren(race.car()), "a siren can be switched");
    }
}

// --- How long they stay ---

void testStaying(const Content& content, const WorldMap& map) {
    World world = emptyRace(content, baseId(TRACK_BAYSIDE));
    run(world, map, 1);
    const auto add = [&](float dist) {
        const VehicleId id = addVehicle(world, pathOf(world), TAXI, dist, 1);
        world.vehicles.find(id)->is_kept = false;
        return id;
    };
    const float far_away = pathOf(world).path_length * 0.7f;
    const VehicleId traffic = add(far_away), free = add(far_away + 50), given_back = add(far_away + 100), on_its_way = add(far_away + 150);
    for (const VehicleId id : {free, given_back, on_its_way}) {
        standStill(world, *world.vehicles.find(id));
    }
    giveBack(world, *world.vehicles.find(given_back));
    turnCar(*world.vehicles.find(on_its_way), 1.5f);
    giveBack(world, *world.vehicles.find(on_its_way));
    const bool is_on_way = world.vehicles.find(on_its_way)->is_free;
    run(world, map, 1);
    const auto is_there = [&](VehicleId id) { return world.vehicles.find(id) != nullptr; };
    check(is_on_way && !is_there(traffic) && is_there(free) && !is_there(given_back) && !is_there(on_its_way), "far from every player a free car stays; the traffic goes, and so does who was given back");
    setTraffic(world, 9);
    run(world, map, 2);
    check(is_there(free) && isWhole(world, map), "other traffic in the middle of the race doesn't touch it");
    clearVehicles(world);
    run(world, map, 1);
    check(world.vehicles.empty(), "without any vehicles it is gone too");
    addFreeCar(world, TAXI, {0, 0, 0}, 0);
    startRace(world, textId("base:track_coastal_tour"));
    check(world.vehicles.empty() && world.race.traffic.empty(), "another race begins without it");
}

// --- Everything at once ---

// What a mod could do in each step, a little of everything. Goes only by the World.
void doAnything(World& world) {
    const Rider* const first = firstPlayer(world);
    if (first == nullptr || world.race.phase != RacePhase::RACING || world.step % 10 != 0) {
        return;
    }
    const float ahead = trackPosOf(world, *first).dist;
    if (world.step % 100 == 0 && world.vehicles.size() < 24) {
        const std::uint32_t number = world.step / 100;
        addVehicle(world, pathOf(world), number % 3 == 0 ? POLICE_CAR : static_cast<int>(number % 44), ahead + 150, number % 2 == 0 ? 1.0f : -1.0f);
    }
    std::vector<VehicleId> leaving;
    for (auto [id, car] : world.vehicles) {
        switch ((world.step / 10 + static_cast<std::uint32_t>(car.number) * 7) % 40) {
            case 0: takeOver(world, car); break;
            case 5: car.orders.has_controls = car.is_free; car.orders.controls = {.steer = 0.7f, .throttle = 0.6f}; break;
            case 10: car.orders.has_controls = false; break;
            case 15: giveBack(world, car); break;
            case 20: car.orders.has_offset = !car.orders.has_offset; car.orders.offset = -3; break;
            case 24: car.orders.minds_riders = car.number % 2 == 0 ? MindsRiders::YES : MindsRiders::USUAL; break;
            case 27: startChase(world, car, first->machine.racer); break;
            case 33: endChase(car); break;
            case 36: world.rules.traffic_minds_riders = !world.rules.traffic_minds_riders; break;
            case 39:
                if (std::fabs(car.dist - ahead) > 400) {
                    leaving.push_back(id);
                }
                break;
            default: break;
        }
    }
    for (const VehicleId id : leaving) {
        removeVehicle(world, id);
    }
}

void testReplay(const Content& content, const WorldMap& map) {
    World world = emptyRace(content, baseId(TRACK_BAYSIDE), 25, 8);
    addRider(world, "Ann", content.bikes[0].id, RiderControl::PLAYER);
    world.rules.vehicles_per_km = 6;
    ReplayRecorder recorder;
    WorldParts before = partsOf(world);
    bool is_whole = true;
    int free = 0;
    for (int i = 0; i < 25 * 60; i++) {
        doAnything(world);
        std::vector<PartKey> changed;
        const WorldParts now = partsOf(world);
        for (const auto& [key, part] : now) {
            const auto old = before.find(key);
            if (old == before.end() || old->second != part) {
                changed.push_back(key);
            }
        }
        for (const auto& [key, part] : before) {
            if (!now.contains(key)) {
                changed.push_back(key);
            }
        }
        for (const auto [id, car] : world.vehicles) {
            free += car.is_free ? 1 : 0;
        }
        const std::vector<RiderInput> inputs(world.riders.slotCount());
        recorder.beginStep(world, inputs, changed, false);
        std::vector<RideEvent> events;
        stepRace(world, map, inputs, events);
        recorder.endStep(events);
        before = partsOf(world);
        is_whole = is_whole && (i % 20 != 0 || isWhole(world, map));
    }
    expect(is_whole, "another PC would take this race at any time");
    const Replay replay = recorder.take();
    World shown;
    shown.content = content;
    // From the middle on, as somebody who jumps there.
    std::size_t from = replay.steps.size() / 2;
    while (!replay.steps[from].is_whole) {
        from++;
    }
    bool is_right = true;
    for (std::size_t i = from; i < replay.steps.size(); i++) {
        is_right = is_right && beginReplayStep(shown, map, replay.steps[i]);
        std::vector<RideEvent> events;
        stepRace(shown, map, replay.steps[i].inputs, events);
    }
    check(is_right && free > 500 && partsOf(shown) == before, "a replay with free cars goes as the race did");
}

void testOnline(const Content& content, const WorldMap& map, const char* title, BadNetworkSettings network) {
    std::printf("%s\n", title);
    auto plan = std::make_shared<ScriptPlan>();
    int free = 0, chases = 0;
    plan->on_step = [&](World& world) {
        doAnything(world);
        for (auto [id, rider] : world.riders) {
            rider.machine.health = rider.machine.max_health;
        }
        for (const auto [id, car] : world.vehicles) {
            free += car.is_free ? 1 : 0;
            chases += car.is_free && car.chase == CarChase::CHOSEN ? 1 : 0;
        }
    };
    HostSettings settings = raceSettings(5, baseId(TRACK_BAYSIDE));
    settings.content = content;
    settings.map = &map;
    settings.race.rules.vehicles_per_km = 6;
    settings.make_scripts = makeTestScripts(plan);
    Session session(std::move(settings), network);
    const auto join = [&](const char* name) {
        JoinSettings joining;
        joining.names = {name};
        joining.bike = content.bikes[0].id;
        joining.network = network;
        session.join(std::move(joining));
        session.idle(3);
    };
    const auto ride = [&](double seconds) {
        session.run(seconds, [&](TestClient& test_client, std::size_t player) {
            const Rider* const own = test_client.rider(player);
            return own != nullptr && own->is_active ? roadInput(test_client.client->world(), *own, 0) : RiderInput{};
        });
    };
    join("Ann");
    ride(30);
    join("Bob");  // in the middle of it
    ride(30);
    plan->on_step = {};
    ride(1);
    session.checkAgreement();
    check(free > 500 && chases > 50, std::format("with {} steps of free cars, {} of them in a chase", free, chases));
}

// A mod that drives every car itself tells all of them something else in each step. That is the most that free cars can cost, and with 60
// steps a second on a bad connection the clients once never caught up again.
void testControlsOnline(const Content& content, const WorldMap& map) {
    constexpr int CARS = 20;
    std::printf("Online, %d cars that a mod drives itself, on the same bad network\n", CARS);
    auto plan = std::make_shared<ScriptPlan>();
    plan->on_step = [&](World& world) {
        const Rider* const first = firstPlayer(world);
        if (first == nullptr || world.race.phase != RacePhase::RACING) {
            return;
        }
        for (int i = static_cast<int>(world.vehicles.size()); i < CARS; i++) {
            const VehicleId id = addVehicle(world, pathOf(world), i, trackPosOf(world, *first).dist + 60 + static_cast<float>(i) * 35, i % 2 == 0 ? 1.0f : -1.0f);
            takeOver(world, *world.vehicles.find(id));
        }
        for (auto [id, car] : world.vehicles) {
            const auto turn = static_cast<float>((world.step + static_cast<std::uint32_t>(car.number)) % 40);
            car.orders.has_controls = true;
            car.orders.controls = {.steer = turn / 80 - 0.25f, .throttle = 0.4f};
        }
    };
    HostSettings settings = raceSettings(5, baseId(TRACK_BAYSIDE));
    settings.content = content;
    settings.map = &map;
    settings.race.rules.steps_per_second = 60;
    settings.make_scripts = makeTestScripts(plan);
    Session session(std::move(settings), WORSE_NETWORK);
    JoinSettings joining;
    joining.bike = content.bikes[0].id;
    joining.network = WORSE_NETWORK;
    session.join(std::move(joining));
    session.idle(8);
    const std::uint64_t before = session.host().traffic()[0].bytes;
    session.idle(10);
    const double kilobytes = static_cast<double>(session.host().traffic()[0].bytes - before) / 10e3;
    plan->on_step = {};
    session.checkAgreement();
    check(kilobytes < 40, std::format("for {:.0f} kB a second", kilobytes));
}

// --- Riders ---

struct Meeting {
    int met = 0, hits = 0, crashes = 0;
    int finished = 0, riders = 0;
    float last_time = 0;
};

enum class Obstruction { TRAFFIC_COMES, FREE_COMES, FREE_COMES_WRONG_LANE, TRAFFIC_STANDS, FREE_STANDS, FREE_ACROSS, NOTHING };

// A race of the computer's riders with a car every so many metres.
Meeting meet(const Content& content, const WorldMap& map, const TextId& track, Obstruction kind, std::uint32_t seed) {
    World world = emptyRace(content, track, 25, 10);
    world.random.seed = seed;
    const TrackPath& path = pathOf(world);
    run(world, map, 1);
    const bool stands = kind == Obstruction::TRAFFIC_STANDS || kind == Obstruction::FREE_STANDS || kind == Obstruction::FREE_ACROSS;
    const bool is_free = kind != Obstruction::TRAFFIC_COMES && kind != Obstruction::TRAFFIC_STANDS;
    float next = 400;
    Meeting result;
    std::set<std::pair<std::uint32_t, int>> met, hit;
    for (int i = 0; i < 25 * 900; i++) {
        const float leader = world.race.order.empty() ? 0 : world.race.order.front().dist;
        if (kind != Obstruction::NOTHING && leader + 300 > next && next < path.path_length - 200) {
            const VehicleId id = addVehicle(world, path, TAXI, next, -1);
            Vehicle& car = *world.vehicles.find(id);
            next += 250;
            if (is_free) {
                takeOver(world, car);
            }
            if (stands) {
                car.body.speed = 0;
                car.body.vel = {};
                car.orders.most_speed = 0.001f;
                car.orders.task = CarTask::NONE;
                car.orders.has_controls = is_free;
                car.orders.controls = {.brake = 1};
            }
            if (kind == Obstruction::FREE_ACROSS) {
                turnCar(car, 1.5f);
            }
        }
        for (auto [id, car] : world.vehicles) {
            if (car.is_free && !stands) {
                steerAlong(world, car, true, laneOf(world, car) * (kind == Obstruction::FREE_COMES_WRONG_LANE ? -1.0f : 1.0f), 30);
            }
        }
        const std::vector<RideEvent> events = step(world, map);
        for (const RideEvent& event : events) {
            if (event.kind == RideEventKind::HIT_VEHICLE && hit.insert({event.rider.index, static_cast<int>(event.vehicle.index * 100000 + event.vehicle.generation)}).second) {
                result.hits++;
            }
            result.crashes += event.kind == RideEventKind::CRASH ? 1 : 0;
        }
        bool is_racing = false;
        for (const TrackPos& place : world.race.order) {
            const Rider& rider = *world.riders.find(place.rider);
            is_racing = is_racing || rider.info.racing;
            for (const auto [id, car] : world.vehicles) {
                if (rider.info.racing && std::fabs(car.dist - place.dist) < 20 && met.insert({place.rider.index, car.number}).second) {
                    result.met++;
                }
            }
        }
        result.last_time = static_cast<float>(i) / 25;
        if (!is_racing && i > 200) {
            break;
        }
    }
    for (const auto [id, rider] : world.riders) {
        result.riders++;
        result.finished += rider.info.finished ? 1 : 0;
    }
    return result;
}

void testRiders(const Content& content, const WorldMap& map) {
    constexpr const char* NAMES[] = {"traffic comes", "a free car comes", "a free car comes in the wrong lane", "traffic stands", "a free car stands", "a free car stands across", "nothing"};
    std::vector<TextId> tracks = tracksOf(content);
    std::erase_if(tracks, [&](const TextId& id) { return content.tracks.find(id)->path->start != 0; });
    std::vector<Meeting> all(std::size(NAMES));
    std::mutex mutex;
    const std::size_t runs = 18;
    forEach(runs * std::size(NAMES), [&](std::size_t number) {
        const std::size_t kind = number % std::size(NAMES), i = number / std::size(NAMES);
        const Meeting one = meet(content, map, tracks[i * 5 % tracks.size()], static_cast<Obstruction>(kind), static_cast<std::uint32_t>(i + 1));
        const std::lock_guard lock(mutex);
        all[kind].met += one.met;
        all[kind].hits += one.hits;
        all[kind].crashes += one.crashes;
        all[kind].finished += one.finished;
        all[kind].riders += one.riders;
        all[kind].last_time = std::max(all[kind].last_time, one.last_time);
    });
    for (std::size_t i = 0; i < all.size(); i++) {
        std::printf("      %-36s met %5d, hit %4d (%.1f %%), %4d crashes, %d of %d finished, last after %.0f s\n", NAMES[i], all[i].met, all[i].hits, all[i].hits * 100.0 / std::max(all[i].met, 1), all[i].crashes, all[i].finished,
                    all[i].riders, static_cast<double>(all[i].last_time));
    }
    const auto share = [&](Obstruction kind) { const Meeting& one = all[static_cast<std::size_t>(kind)]; return static_cast<float>(one.hits) / static_cast<float>(std::max(one.met, 1)); };
    check(share(Obstruction::FREE_COMES) < share(Obstruction::TRAFFIC_COMES) + 0.01f && share(Obstruction::FREE_COMES_WRONG_LANE) < share(Obstruction::TRAFFIC_COMES) + 0.01f &&
              share(Obstruction::FREE_STANDS) < share(Obstruction::TRAFFIC_STANDS) + 0.01f && share(Obstruction::FREE_ACROSS) < share(Obstruction::TRAFFIC_STANDS) + 0.03f,
          "the computer's riders dodge a free car about as well as the traffic");
    const int fewest = std::ranges::min(all, {}, &Meeting::finished).finished;
    check(fewest > all.back().finished * 9 / 10, std::format("and get to the finish: {} of {} at least", fewest, all.back().riders));
}

}  // namespace

int main(int argument_count, char** arguments) {
    startTests(argument_count, arguments);
    if (std::string(TEST_ROM).empty()) {
        std::puts("skipped: no ROM");
        return finishTest("car_traffic_test");
    }
    const std::optional<Assets> assets = loadAssets(readWholeFile(TEST_ROM));
    expect(assets.has_value(), "the ROM gives its assets");
    if (assets) {
        const Content content = raceContent(*assets);
        const WorldMap& map = assets->world;
        testNothingHappens(content, map);
        testThereAndBack(content, map);
        testTrafficBrakes(content, map);
        testPoliceAtJunctions(content, map);
        testWhoseItIs(content, map);
        testLeftAlone(content, map);
        testPutBack(content, map);
        testNoPath(content, map);
        testHostile(content, map);
        testOrders(content, map);
        testPoliceCars(content, map);
        testStaying(content, map);
        testReplay(content, map);
        testRiders(content, map);
        testOnline(content, map, "Online, no lag", GOOD_NETWORK);
        testOnline(content, map, "Online, 100 ms each way +-30 ms, 10% lost, 5% twice, 5% out of order", WORSE_NETWORK);
        testControlsOnline(content, map);
    }
    return finishTest("car_traffic_test");
}
