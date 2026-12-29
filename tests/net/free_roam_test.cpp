// A free roam: players ride away from each other on any roads for some minutes. Is there traffic and are there people around each of them,
// does nothing pile up, does whoever crashes go on near where they are, and does it never end? Then online, with somebody who joins late.
// On the ROM's roads.
#include "session.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <format>
#include <optional>

#include "../assets/read_file.hpp"
#include "../roam_input.hpp"
#include "assets/asset_names.hpp"
#include "assets/assets.hpp"
#include "game/core/angles.hpp"
#include "game/core/float_mode.hpp"
#include "game/core/numbers.hpp"
#include "game/cars/free_cars.hpp"
#include "game/race/race_content.hpp"
#include "game/race/race_step.hpp"
#include "game/race/road_map.hpp"
#include "game/race/rules.hpp"
#include "game/traffic/spawn.hpp"
#include "net/world_parts.hpp"

namespace {

Vec2f placeOf(const Rider& rider) { return RR_vec3ToVec2(rider.machine.body.pos); }

World newRoam(const Content& content, const TextId& track, int players, float vehicles_per_km = 5, float people_per_km = 2.5f) {
    World world;
    world.content = content;
    world.rules.mode = GameMode::FREE_ROAM;
    world.rules.steps_per_second = 25;
    world.rules.has_planned_vehicles = true;  // as in all races of the port
    world.rules.vehicles_per_km = vehicles_per_km;
    world.rules.people_per_km = people_per_km;
    startRace(world, track);
    for (int i = 0; i < players; i++) {
        addRider(world, std::format("Player {}", i + 1), content.bikes[0].id, RiderControl::PLAYER);
    }
    return world;
}

template <typename Input>
std::vector<RideEvent> step(World& world, const WorldMap& map, const Input& input) {
    std::vector<RiderInput> inputs(world.riders.slotCount());
    for (const auto [id, rider] : world.riders) {
        inputs[id.index] = input(world, rider);
    }
    std::vector<RideEvent> events;
    stepRace(world, map, inputs, events);
    tidyWorld(world);
    return events;
}

template <typename Things>
int countNear(const Things& things, const Vec2f& place, float dist) {
    int count = 0;
    for (const auto [id, thing] : things) {
        count += RR_vec2Distance(RR_vec3ToVec2(thing.body.pos), place) < dist ? 1 : 0;
    }
    return count;
}

// --- Together, for some minutes ---

void testRide(const Content& content, const WorldMap& map, const TextId& track) {
    constexpr int PLAYERS = 4, SECONDS = 300;
    World world = newRoam(content, track, PLAYERS);
    const RoadMap& roads = *content.road_map;
    // Two ride from the start, one the other way, and one begins on a road far from there.
    const TrackPlace& grid = content.tracks.find(track)->path->start_place;
    const auto begin_at = [&](std::uint32_t player, const Vec2f& place, float heading) {
        world.riders.find(world.riders.idAt(player))->join_place = {true, {place.x, place.y, 1000}, heading, 0};
    };
    begin_at(2, {grid.x - 30 * std::cos(grid.heading), grid.y - 30 * std::sin(grid.heading)}, RR_angleWrap(grid.heading + PI));
    const Vec2f along = roads.alongAt({700, 0.5f}, false);
    begin_at(3, roads.middleAt({700, 0.5f}), RR_atan2Fast(along.y, along.x));
    double cars = 0, people = 0, looks = 0, slow = 0, all_cars = 0;
    float farthest_apart = 0, farthest_put = 0, nearest_new = 1e9f, off_road = 0;
    int put_back = 0, crashes = 0, alone = 0, most_cars = 0, piled = 0, longest_pile = 0, touching = 0;
    std::vector<Vec2f> before(world.riders.slotCount() + PLAYERS);
    int known_cars = 0, known_people = 0;
    const auto start = std::chrono::steady_clock::now();
    step(world, map, roamInput);
    expect(plannedVehicles(world, *content.tracks.find(track)->path, map).empty(), "no car is planned on the track of the start");
    for (int i = 0; i < SECONDS * 25; i++) {
        for (const auto [id, rider] : world.riders) {
            before[id.index] = placeOf(rider);
        }
        for (const RideEvent& event : step(world, map, roamInput)) {
            crashes += event.kind == RideEventKind::CRASH ? 1 : 0;
            if (event.kind == RideEventKind::PUT_BACK) {
                put_back++;
                float dist = 0;
                farthest_put = std::max(farthest_put, RR_vec2Distance(RR_vec3ToVec2(event.place), before[event.rider.index]));
                roads.nearestOn(roads.nearest(RR_vec3ToVec2(event.place)).curve, RR_vec3ToVec2(event.place), dist);
                off_road = std::max(off_road, dist);
            }
        }
        // Whoever has just come: seen by nobody, once they ride.
        const auto look_at_new = [&](const auto& things, int& known) {
            int newest = known;
            for (const auto [id, thing] : things) {
                if (thing.number >= known && world.race.phase == RacePhase::RACING) {
                    for (const auto [rider_id, rider] : world.riders) {
                        nearest_new = std::min(nearest_new, RR_vec2Distance(RR_vec3ToVec2(thing.body.pos), placeOf(rider)));
                    }
                }
                newest = std::max(newest, thing.number + 1);
            }
            known = newest;
        };
        look_at_new(world.vehicles, known_cars);
        look_at_new(world.people, known_people);
        if (i < 20 * 25 || i % 25 != 0) {
            continue;
        }
        for (const auto [id, rider] : world.riders) {
            const int here = countNear(world.vehicles, placeOf(rider), 600);
            cars += here;
            people += countNear(world.people, placeOf(rider), 600);
            alone += here == 0 ? 1 : 0;
            looks++;
            for (const auto [other_id, other] : world.riders) {
                farthest_apart = std::max(farthest_apart, RR_vec2Distance(placeOf(rider), placeOf(other)));
            }
        }
        // A heap: four or more that hardly move within a few metres.
        bool has_pile = false;
        for (const auto [id, car] : world.vehicles) {
            slow += car.body.speed < 1 ? 1 : 0;
            all_cars++;
            int around = 0;
            for (const auto [other_id, other] : world.vehicles) {
                const float dist = RR_vec2Distance(RR_vec3ToVec2(car.body.pos), RR_vec3ToVec2(other.body.pos));
                around += other.body.speed < 1 && dist < 15 ? 1 : 0;
                touching += id.index < other_id.index && dist < 1 && std::fabs(car.body.pos.z - other.body.pos.z) < 2 ? 1 : 0;
            }
            has_pile = has_pile || (car.body.speed < 1 && around >= 4);
        }
        piled = has_pile ? piled + 1 : 0;
        longest_pile = std::max(longest_pile, piled);
        most_cars = std::max(most_cars, static_cast<int>(world.vehicles.size()));
    }
    const double micros = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count() / (SECONDS * 25);
    std::printf("  %s: %.1f cars and %.1f people around each, %.1f %% of the cars stand; %d crashes, %d put back; %.0f us a step with up to %d cars\n", track.text().c_str(), cars / looks, people / looks,
                100 * slow / std::max(all_cars, 1.0), crashes, put_back, micros, most_cars);
    check(farthest_apart > 1500, std::format("they get {:.0f} m apart", static_cast<double>(farthest_apart)));
    check(cars / looks > 5 && people / looks > 3 && alone < looks / 20, std::format("cars and people around each of them; in {} of {:.0f} looks somebody had no car", alone, looks));
    check(nearest_new > 340, std::format("nobody comes nearer than {:.0f} m", static_cast<double>(nearest_new)));
    check(slow < all_cars * 0.12 && longest_pile < 30 && touching == 0, std::format("the cars get on: a heap lasts {} s at most, {} times one stood in another", longest_pile, touching));
    check(put_back == 0 || (farthest_put < 200 && off_road < 12), std::format("who crashes goes on within {:.0f} m, on a road", static_cast<double>(farthest_put)));
    const auto is_in_it = [](const Rider& rider) { return rider.info.racing && !rider.info.finished && !rider.info.wrecked; };
    bool are_all_in_it = true;
    for (const auto [id, rider] : world.riders) {
        are_all_in_it = are_all_in_it && is_in_it(rider);
    }
    check(world.race.phase == RacePhase::RACING && are_all_in_it, "it goes on, and nobody is out");
    check(isWhole(world, map), "another PC takes this World");
}

// --- Whoever can't go on ---

bool groundIs(const World& world, const WorldMap& map, const Rider& rider, Surface surface) {
    const std::vector<GroundLevel> levels = groundLevels({map, world.content.ride_tuning.surfaces}, placeOf(rider).x, placeOf(rider).y);
    return std::ranges::any_of(levels, [&](const GroundLevel& level) { return level.surface == surface && std::fabs(level.height - rider.machine.body.pos.z) < 5; });
}

void testPutBack(const Content& content, const WorldMap& map) {
    std::printf("Put back\n");
    World world = newRoam(content, baseId(TRACK_BAYSIDE), 1, 0, 0);
    const auto nothing = [](const World&, const Rider&) { return RiderInput{}; };
    for (int i = 0; i < 4 * 25; i++) {
        step(world, map, nothing);
    }
    Rider& rider = *firstPlayer(world);
    const RoadMap& roads = *content.road_map;
    // On many roads of the whole map: a little beside them, wrecked, busted, or fallen out of the world.
    int tried = 0, back = 0, right = 0, healthy = 0, on_road = 0;
    float farthest = 0;
    for (int curve = 0; curve < roads.curveCount(); curve += 23) {
        if (roads.roadLength(roads.curve(curve).road) < 60) {
            continue;
        }
        const Vec2f place = roads.middleAt({curve, 0.5f});
        const Vec2f along = roads.alongAt({curve, 0.5f}, tried % 2 == 1);
        rider.machine.body.pos = {place.x + along.y * 25, place.y - along.x * 25, rider.machine.body.pos.z};
        rider.machine.health = -5;
        rider.machine.forward_axis = {along.x, along.y, 0};
        rider.machine.tumbling = false;
        if (tried % 3 == 0) {
            rider.wish = StateOrder::BUST;
            step(world, map, nothing);
        }
        rider.wish = StateOrder::PUT_BACK;
        step(world, map, nothing);
        const float dist = RR_vec2Distance(placeOf(rider), place);
        const Vec2f front = {rider.machine.forward_axis.x, rider.machine.forward_axis.y};
        tried++;
        right += dist < 60 && RR_vec2Dot(front, along) > 0.5f ? 1 : 0;
        back += rider.wish == StateOrder::NONE ? 1 : 0;
        healthy += rider.machine.health == rider.machine.max_health && rider.info.racing && !rider.info.busted ? 1 : 0;
        farthest = std::max(farthest, dist);
        on_road += groundIs(world, map, rider, Surface::ROAD) || groundIs(world, map, rider, Surface::DIRT_ROAD) ? 1 : 0;
        for (int i = 0; i < 5; i++) {
            step(world, map, nothing);
        }
        healthy -= rider.machine.off_world || rider.machine.water_depth > 0 ? 1 : 0;
    }
    // Some roads are only on the map, so from there it is further.
    check(tried > 50 && back == tried, std::format("each of {} times, at most {:.0f} m away", tried, static_cast<double>(farthest)));
    check(right > tried * 85 / 100 && on_road == tried, std::format("always on a real road, {} times on that one and the way they rode", right));
    check(healthy > tried * 97 / 100, std::format("{} times with a whole bike and firm ground", healthy));
}

// --- The rest ---

void testScripts(const Content& content, const WorldMap& map) {
    std::printf("Cars that a mod takes\n");
    World world = newRoam(content, baseId(TRACK_BAYSIDE), 1);
    for (int i = 0; i < 6 * 25; i++) {
        step(world, map, roamInput);
    }
    Vehicle& car = *world.vehicles.find(world.race.traffic.front());
    const int number = car.number;
    const VehicleId id = world.race.traffic.front();
    takeOver(world, car);
    const bool was_taken = car.is_free && !car.is_roaming;
    for (int i = 0; i < 60 * 25; i++) {
        step(world, map, roamInput);
    }
    const Vehicle* const later = world.vehicles.find(id);
    check(was_taken && later != nullptr && later->number == number, "one that was taken over stays, however far away");
    if (later != nullptr) {
        giveBack(world, *world.vehicles.find(id));
        check(world.vehicles.find(id)->is_roaming, "given back, it is one of the traffic again");
    }
    int far_steps = 0;  // it may well drive along with him for a while
    for (int i = 0; i < 600 * 25 && far_steps < 25 && world.vehicles.find(id) != nullptr; i++) {
        step(world, map, roamInput);
        const Vehicle* const now = world.vehicles.find(id);
        far_steps += now != nullptr && RR_vec2Distance(RR_vec3ToVec2(now->body.pos), placeOf(*world.riders.find(world.riders.idAt(0)))) > 750 ? 1 : 0;
    }
    check(world.vehicles.find(id) == nullptr && far_steps < 25, "and leaves when nobody is near");
    const TrackPath& path = *content.tracks.find(world.track)->path;
    const VehicleId own = addVehicle(world, path, 0, 200, 1);
    takeOver(world, *world.vehicles.find(own));
    giveBack(world, *world.vehicles.find(own));
    for (int i = 0; i < 60 * 25; i++) {
        step(world, map, roamInput);
    }
    check(world.vehicles.find(own) != nullptr, "one that a mod has put there stays, also given back");
    const RiderId added = addRider(world, "Bo", content.bikes[0].id, RiderControl::COMPUTER);
    step(world, map, roamInput);
    const Vec2f start = placeOf(*world.riders.find(added));
    for (int i = 0; i < 40 * 25; i++) {
        step(world, map, roamInput);
    }
    const float rode = RR_vec2Distance(start, placeOf(*world.riders.find(added)));
    check(rode > 500, std::format("a computer's rider whom a mod adds gets {:.0f} m far in 40 s", static_cast<double>(rode)));
}

void testOnline(const Content& content, const WorldMap& map) {
    std::printf("Online, on a bad network\n");
    HostSettings settings = raceSettings(5, baseId(TRACK_BAYSIDE));
    settings.content = content;
    settings.map = &map;
    settings.late_players_ride = false;
    settings.race.rules.mode = GameMode::FREE_ROAM;
    settings.race.rules.vehicles_per_km = 5;
    settings.race.rules.people_per_km = 2.5f;
    settings.race.rules.police.per_km = 1;
    settings.race.rules.police.most_riders = 2;
    Session session(std::move(settings), WORSE_NETWORK);
    const auto join = [&](const char* name) {
        JoinSettings joining;
        joining.names = {name};
        joining.bike = content.bikes[0].id;
        joining.network = WORSE_NETWORK;
        session.join(std::move(joining));
    };
    const auto ride = [&](double seconds) {
        session.run(seconds, [&](TestClient& test_client, std::size_t player) {
            const Rider* const own = test_client.client->localRiders().empty() ? nullptr : test_client.rider(player);
            return own != nullptr && own->is_active ? roamInput(test_client.client->world(), *own) : RiderInput{};
        });
    };
    join("Ann");
    join("Bob");
    ride(60);
    session.checkAgreement();
    join("Cem");
    ride(10);
    const Rider* const late = session.clients().back()->rider();
    const World& world = session.host().world();
    float nearest = 1e9f;
    for (const auto [id, rider] : world.riders) {
        nearest = late != nullptr && rider.name != "Cem" ? std::min(nearest, RR_vec2Distance(placeOf(rider), placeOf(*late))) : nearest;
    }
    check(late != nullptr && nearest < 1000, std::format("who comes later rides too, {:.0f} m from the next one after 10 s", static_cast<double>(nearest)));
    ride(60);
    session.checkAgreement();
    check(world.riders.size() == 3 && world.vehicles.size() > 5 && world.people.size() >= 2, std::format("no computer riders and no police, but {} cars and {} people", world.vehicles.size(), world.people.size()));
}

}  // namespace

int main(int argument_count, char** arguments) {
    startTests(argument_count, arguments);
    const std::optional<Assets> assets = std::string(TEST_ROM).empty() ? std::nullopt : loadAssets(readWholeFile(TEST_ROM));
    if (!assets) {
        std::puts("skipped: no ROM");
        return finishTest("free_roam_test");
    }
    const ConsoleFloats floats;
    const Content content = raceContent(*assets);
    std::printf("Four players for five minutes\n");
    testRide(content, assets->world, baseId(TRACK_BAYSIDE));
    for (const auto& [id, track] : content.tracks) {
        if (track.path->start != 0) {  // it can begin in an arena too
            testRide(content, assets->world, id);
            break;
        }
    }
    testPutBack(content, assets->world);
    testScripts(content, assets->world);
    testOnline(content, assets->world);
    return finishTest("free_roam_test");
}
