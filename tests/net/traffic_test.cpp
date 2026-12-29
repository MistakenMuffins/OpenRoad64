// Traffic online: does everybody have the same vehicles, also who joins in the middle of the race and who guesses wrong? And
// does a race go on the same without the bugs that vehicles have? Needs the ROM, as the vehicles and roads come from there.
#include "session.hpp"

#include <cstdio>
#include <format>
#include <set>

#include "../assets/read_file.hpp"
#include "../road_input.hpp"
#include "assets/asset_names.hpp"
#include "assets/assets.hpp"
#include "game/core/float_mode.hpp"
#include "game/race/race.hpp"
#include "game/race/race_content.hpp"
#include "game/traffic/spawn.hpp"

namespace {

int count(std::span<const RideEvent> events, RideEventKind kind) { return static_cast<int>(std::ranges::count(events, kind, &RideEvent::kind)); }

void testOnline(const Content& content, const WorldMap& map, const char* title, BadNetworkSettings network) {
    std::printf("%s\n", title);
    auto plan = std::make_shared<ScriptPlan>();
    std::set<int> numbers;
    plan->on_step = [&](World& world) {
        for (auto [id, rider] : world.riders) {
            rider.machine.health = rider.machine.max_health;  // crashes for ever
        }
        for (const auto [id, vehicle] : world.vehicles) {
            numbers.insert(vehicle.number);
        }
        if (world.race.phase == RacePhase::RACING && world.step % 100 == 0) {  // the host changes them too
            const TrackPath& path = *world.content.tracks.find(world.track)->path;
            addVehicle(world, path, static_cast<int>(world.step / 100 % 44), world.race.order[static_cast<std::size_t>(world.race.leader)].dist + 120, world.step % 200 == 0 ? 1.0f : -1.0f);
            if (world.vehicles.size() > 30) {
                removeVehicle(world, world.race.traffic.back());
            }
        }
    };
    HostSettings settings = raceSettings(6, baseId(TRACK_BAYSIDE));
    settings.content = content;
    settings.map = &map;
    settings.race.rules.vehicles_per_km = 9;
    settings.race.rules.has_planned_vehicles = true;  // as in all our races
    settings.make_scripts = makeTestScripts(plan);
    Session session(std::move(settings), network);
    const auto join = [&](std::vector<std::string> names) {
        JoinSettings join;
        join.names = std::move(names);
        join.bike = content.bikes[0].id;
        join.network = network;
        session.join(std::move(join));
        session.idle(3);
    };
    // Along the road, now and then across it.
    const auto ride = [&](double seconds) {
        session.run(seconds, [&](TestClient& test_client, std::size_t player) {
            const World& world = test_client.client->world();
            const Rider* const own = test_client.rider(player);
            if (own == nullptr || !own->is_active) {
                return RiderInput{};
            }
            const std::uint32_t time = world.step / 40 + own->machine.racer.index;
            return roadInput(world, *own, static_cast<float>(time % 3) * 3 - 3);
        });
    };
    join({"Ann", "Bob"});
    join({"Cy"});
    const std::size_t first = session.events().size();
    ride(40);
    join({"Dee"});
    ride(40);
    const int hits = count(std::span(session.events()).subspan(first), RideEventKind::HIT_VEHICLE);
    check(numbers.size() > 25 && hits > 5, std::format("{} vehicles, hit in {} steps", numbers.size(), hits));
    session.checkAgreement();
    // Who hears nothing for long gets the whole race anew, in which other vehicles drive by then.
    TestClient& late = *session.clients()[1];
    const std::uint64_t whole_worlds = late.client->race().stats().whole_worlds;
    late.is_stalled = true;
    ride(12);
    late.is_stalled = false;
    ride(6);
    check(late.client->race().stats().whole_worlds == whole_worlds + 1, "who was silent for long gets the whole race, once");
    session.checkAgreement();
}

// One in 44 is a police car that is after nobody, or none at all.
void testPoliceCars(const Content& content, const WorldMap& map) {
    int police_cars[2] = {};
    for (const bool is_on : {true, false}) {
        World world;
        world.content = content;
        world.bugs.set(OriginalBug::POLICE_CARS_JUST_DRIVE, is_on);
        expect(startRace(world, baseId(TRACK_BAYSIDE)), "a race");
        std::vector<RideEvent> events;
        const ConsoleFloats float_mode;
        Ride ride(world, map, makeStepLength(world.rules.stepSeconds()), events);
        for (int i = 0; i < 4400; i++) {
            const Vehicle vehicle = RR_trafficInit(ride, i, false);
            police_cars[is_on ? 1 : 0] += vehicle.kind == VehicleKind::POLICE_CAR ? 1 : 0;
        }
    }
    check(police_cars[1] > 60 && police_cars[1] < 140 && police_cars[0] == 0, std::format("of 4400 vehicles {} are police cars that just drive, {} without that bug", police_cars[1], police_cars[0]));
}

// It has the size and looks of its own.
void testHotDogTruck(const Content& content, const WorldMap& map) {
    for (const bool is_on : {true, false}) {
        World world;
        world.content = content;
        world.bugs.set(OriginalBug::NO_HOT_DOG_TRUCK, is_on);
        expect(startRace(world, baseId(TRACK_BAYSIDE)), "a race");
        std::vector<RideEvent> events;
        const ConsoleFloats float_mode;
        Ride ride(world, map, makeStepLength(world.rules.stepSeconds()), events);
        int trucks = 0, ambulances = 0;
        float length = 0;
        for (int i = 0; i < 4400; i++) {
            const Vehicle vehicle = RR_trafficInit(ride, i, false);
            const bool is_truck = map.object_kinds[static_cast<std::size_t>(vehicle.object_kind)].model == baseId(MODEL_TRUCK_HOT_DOG);
            trucks += is_truck ? 1 : 0;
            ambulances += vehicle.kind == VehicleKind::AMBULANCE ? 1 : 0;
            length = is_truck ? vehicle.length : length;
        }
        const bool is_right = is_on ? trucks == 0 && ambulances > 150 && ambulances < 250 : trucks > 60 && trucks < 140 && ambulances > 60 && ambulances < 140 && length > 3;
        check(is_right, std::format("{} that bug {} hot dog trucks ({:.1f} m long) and {} ambulances of 4400", is_on ? "with" : "without", trucks, length, ambulances));
    }
}

}  // namespace

int main(int argument_count, char** arguments) {
    startTests(argument_count, arguments);
    if (std::string(TEST_ROM).empty()) {
        std::puts("skipped: no ROM");
        return finishTest("traffic_test");
    }
    const std::optional<Assets> assets = loadAssets(readWholeFile(TEST_ROM));
    expect(assets.has_value(), "the ROM gives its assets");
    if (assets) {
        const Content content = raceContent(*assets);
        testPoliceCars(content, assets->world);
        testHotDogTruck(content, assets->world);
        testOnline(content, assets->world, "Online, no lag", GOOD_NETWORK);
        testOnline(content, assets->world, "Online, 50 ms each way +-10 ms, 5% lost", FAR_NETWORK);
        testOnline(content, assets->world, "Online, 100 ms each way +-30 ms, 10% lost, 5% twice, 5% out of order", WORSE_NETWORK);
    }
    return finishTest("traffic_test");
}
