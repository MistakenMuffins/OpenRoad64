// What scripts hear and do about cars: hits that are told once, and the road rager of docs/modding.md in a real race. Needs the ROM for
// the second part.
#include "session.hpp"

#include <cmath>
#include <cstdio>
#include <format>
#include <fstream>
#include <iterator>
#include <set>

#include "../assets/read_file.hpp"
#include "../road_input.hpp"
#include "assets/asset_names.hpp"
#include "assets/assets.hpp"
#include "game/cars/car_signals.hpp"
#include "game/cars/car_tires.hpp"
#include "game/cars/free_cars.hpp"
#include "game/cars/vehicle_hits.hpp"
#include "game/race/race_content.hpp"
#include "game/race/race_step.hpp"
#include "game/traffic/spawn.hpp"
#include "mods/lua_console.hpp"
#include "net/script_steps.hpp"
#include "net/world_parts.hpp"

namespace {

constexpr int RATE = 25;

RideEvent hitOf(RideEventKind kind, VehicleId vehicle, RiderId rider, float strength) {
    RideEvent event;
    event.kind = kind;
    event.vehicle = vehicle;
    event.rider = rider;
    event.strength = strength;
    return event;
}

void testHits() {
    World world;
    world.rules.steps_per_second = RATE;
    const RiderId ann = {0, 1}, bo = {1, 1};
    const VehicleId taxi = {0, 1}, truck = {1, 1};
    VehicleHits hits;
    const auto step = [&](const std::vector<RideEvent>& events) {
        world.step++;
        return hits.step(world, events);
    };
    const RideEvent touch = hitOf(RideEventKind::HIT_VEHICLE, taxi, ann, 50);
    const std::vector<VehicleHit> first = step({touch, hitOf(RideEventKind::RIDER_HIT_VEHICLE, taxi, ann, 400)});
    expect(first.size() == 1 && first[0].strength == 400 && first[0].rider == ann, "a bike and its rider are one hit, the harder one");
    std::size_t more = 0;
    for (int i = 0; i < 100; i++) {
        more += step({touch}).size();
    }
    expect(more == 0, "as long as they touch no other");
    expect(step({touch, hitOf(RideEventKind::HIT_VEHICLE, taxi, bo, 5)}).size() == 1, "but one of somebody else");
    expect(step({hitOf(RideEventKind::HIT_VEHICLE, taxi, ann, 5000)}).size() == 1 && step({hitOf(RideEventKind::HIT_VEHICLE, taxi, ann, 20000)}).empty(), "and a much harder one, not in each step");
    for (int i = 0; i < RATE; i++) {
        step({});
    }
    expect(step({touch}).size() == 1, "a second later it is another hit");
    RideEvent crash = hitOf(RideEventKind::HIT_VEHICLE, taxi, {}, 700);
    crash.other_vehicle = truck;
    const std::vector<VehicleHit> both = step({crash});
    expect(both.size() == 2 && both[0].vehicle == taxi && both[0].other_vehicle == truck && both[1].vehicle == truck && both[1].other_vehicle == taxi && !both[0].rider, "of two vehicles each is hit");
    expect(step({crash}).empty() && step({hitOf(RideEventKind::HIT_WALL, {}, ann, 700), hitOf(RideEventKind::BLOW_ON_THING, {}, ann, 700)}).empty(), "a wall is no vehicle");
}

void testSignals() {
    World world;
    world.rules.steps_per_second = RATE;
    Vehicle car;
    honk(world, car, 0.001f);
    expect(isHonking(world, car), "however short, it is a horn");
    world.step++;
    expect(!isHonking(world, car) && !canHaveSiren(car), "for that long");
    car.is_free = true;
    car.wheelbase = 3;
    car.width = 2;
    car.body.vel = {20, 0, 0};
    expect(tireSlideOf(car).rear == 0 && tireSlideOf(car).front == 0, "tires that roll");
    car.state.motion.controls.has_handbrake = true;
    expect(tireSlideOf(car).rear == 1 && tireSlideOf(car).front == 0, "with the handbrake only the rear ones slide");
    car.state.motion.controls = {};
    car.body.vel = {10, 10, 0};
    expect(tireSlideOf(car).rear == 1 && tireSlideOf(car).front == 1, "all when it drifts");
    car.body.pos.z = 2;
    expect(tireSlideOf(car).rear == 0, "but not in the air");
    car.body.pos.z = 0;
    car.is_free = false;
    expect(tireSlideOf(car).rear == 0, "and never in the traffic");
}

// The guide's script, as it is printed there.
std::string roadRager() {
    std::ifstream file(OR64_MODDING_GUIDE);
    const std::string guide(std::istreambuf_iterator<char>(file), {});
    const std::size_t start = guide.find("    local angry = {}");
    const std::size_t end = guide.find("\n\nThere are four steps", start);
    expect(start != std::string::npos && end != std::string::npos, "the guide has it");
    return guide.substr(start, end - start);
}

struct Told {
    std::vector<std::uint32_t> checksums;
    int chases = 0, honks = 0, given_back = 0, most_free = 0;
};

Told rideWithRager(const Content& content, const WorldMap& map, int steps_per_second) {
    World world;
    world.content = content;
    world.rules.steps_per_second = steps_per_second;
    world.rules.vehicles_per_km = 30;
    world.rules.computer_riders.count = 12;
    std::string problem;
    Mod mod;
    mod.info.id = "rager";
    mod.info.version = 1;
    mod.files["main.lua"] = roadRager();
    Mod base;
    base.info.id = "base";
    const std::unique_ptr<RaceScripts> scripts = makeLuaScripts();
    check(scripts->load({base, mod}, world, problem), "it loads " + problem);
    expect(startRace(world, baseId(TRACK_BAYSIDE)), "a race");
    const RiderId ann = addRider(world, "Ann", content.bikes[0].id, RiderControl::PLAYER);
    ScriptSteps steps;
    Told told;
    std::vector<RideEvent> events;
    std::set<std::uint32_t> free_ones;
    for (int i = 0; i < 90 * steps_per_second; i++) {
        std::vector<RiderInput> inputs(world.riders.slotCount());
        world.riders.find(ann)->control = RiderControl::COMPUTER;  // rides along, so that the traffic comes
        for (auto [id, rider] : world.riders) {  // in the lane of those who come towards them, and without looking
            rider.orders.has_offset = true;
            rider.orders.offset = -2.75f;
            rider.orders.dodges = false;
        }
        stepRace(world, map, inputs, events);
        steps.run(*scripts, world, {}, events);
        tidyWorld(world);
        int now_free = 0;
        for (const auto [id, car] : world.vehicles) {
            now_free += car.is_free ? 1 : 0;
            const bool is_known = free_ones.contains(id.index);
            told.chases += car.is_free && !is_known && car.orders.task == CarTask::CHASE ? 1 : 0;
            // Sooner or later they are in a lane: that is for free_cars_test.
            const bool is_calm = !car.is_free || car.orders.task == CarTask::REJOIN;
            told.given_back += is_known && is_calm ? 1 : 0;
            told.honks += isHonking(world, car) ? 1 : 0;
            if (!is_calm) {
                free_ones.insert(id.index);
            } else {
                free_ones.erase(id.index);
            }
        }
        told.most_free = std::max(told.most_free, now_free);
        if (i % 25 == 0) {
            told.checksums.push_back(checksumOf(partsOf(world)));
        }
    }
    expect(isWhole(world, map), "another PC would take this race");
    return told;
}

void testRoadRager(const Content& content, const WorldMap& map) {
    for (const int rate : {17, 25, 60}) {
        const Told told = rideWithRager(content, map, rate);
        check(told.chases > 0 && told.honks > 0 && told.given_back > 0,
              std::format("{} steps a second: {} drivers get angry, up to {} at once, {} calm down again, honking in {} steps", rate, told.chases, told.most_free, told.given_back, told.honks));
        if (rate == 25) {
            expect(rideWithRager(content, map, rate).checksums == told.checksums, "the same again gives the same race");
        }
    }
}

}  // namespace

int main(int argument_count, char** arguments) {
    startTests(argument_count, arguments);
    testHits();
    testSignals();
    if (std::string(TEST_ROM).empty()) {
        std::puts("skipped: no ROM");
        return finishTest("car_mods_test");
    }
    const std::optional<Assets> assets = loadAssets(readWholeFile(TEST_ROM));
    expect(assets.has_value(), "the ROM gives its assets");
    if (assets) {
        testRoadRager(raceContent(*assets), assets->world);
    }
    return finishTest("car_mods_test");
}
