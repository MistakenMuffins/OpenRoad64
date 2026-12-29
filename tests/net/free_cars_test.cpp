// Cars that a mod takes over from the traffic, on the ROM's roads. And does everybody have the same race then, also after it was sent to
// another PC in the middle of it? Needs the ROM.
#include "session.hpp"

#include <cmath>
#include <cstdio>
#include <format>

#include "../assets/read_file.hpp"
#include "../road_input.hpp"
#include "assets/asset_names.hpp"
#include "assets/assets.hpp"
#include "game/cars/car_driver.hpp"
#include "game/cars/free_cars.hpp"
#include "game/race/race_content.hpp"
#include "game/race/race_step.hpp"
#include "game/traffic/spawn.hpp"
#include "net/world_parts.hpp"

namespace {

constexpr int RATE = 25;
constexpr int TAXI = 3;

// A race with one player who stands at the start, and no other traffic.
World emptyRace(const Content& content, const TextId& track) {
    World world;
    world.content = content;
    world.rules.vehicles_per_km = 0;
    world.rules.police.per_km = 0;
    world.rules.police.most_riders = 0;
    world.rules.computer_riders.count = 0;
    expect(startRace(world, track), "a race");
    addRider(world, "Ann", content.bikes[0].id, RiderControl::PLAYER);
    return world;
}

void run(World& world, const WorldMap& map, float seconds) {
    std::vector<RideEvent> events;
    for (int i = 0; i < static_cast<int>(seconds * RATE); i++) {
        stepRace(world, map, std::vector<RiderInput>(world.riders.slotCount()), events);
        tidyWorld(world);
    }
}

void testTakenOver(const Content& content, const WorldMap& map) {
    World world = emptyRace(content, baseId(TRACK_BAYSIDE));
    const TrackPath& path = *content.tracks.find(world.track)->path;
    const VehicleId id = addVehicle(world, path, TAXI, 600, 1);
    run(world, map, 1);
    takeOver(world, *world.vehicles.find(id));
    const float from = world.vehicles.find(id)->dist;
    World copy = world;
    run(world, map, 20);
    const Vehicle& car = *world.vehicles.find(id);
    check(car.is_free && car.dist > from + 150 && std::fabs(car.offset) < 8, std::format("a car that is taken over drives {:.0f} m along the road in 20 s", static_cast<double>(car.dist - from)));
    expect(isWhole(world, map), "another PC would take this race");
    run(copy, map, 20);
    expect(partsOf(copy) == partsOf(world), "the same again gives the same race");
}

void testAnywhere(const Content& content, const WorldMap& map) {
    World world = emptyRace(content, baseId(TRACK_BAYSIDE));
    const TrackPath& path = *content.tracks.find(world.track)->path;
    const Vec2f place = path.nodes[40].pos;
    const VehicleId id = addFreeCar(world, TAXI, {place.x, place.y, 0}, 1);
    run(world, map, 3);
    const Vehicle& car = *world.vehicles.find(id);
    check(car.is_free && !car.off_world && car.body.speed < 0.1f, "a new one stands where it was put");
    giveTask(world, *world.vehicles.find(id), CarTask::GO_TO, {.kind = AimKind::VEHICLE, .vehicle = id});
    removeVehicle(world, id);
    run(world, map, 1);
    expect(isWhole(world, map), "and can be taken away");
}

}  // namespace

int main(int argument_count, char** arguments) {
    startTests(argument_count, arguments);
    if (std::string(TEST_ROM).empty()) {
        std::puts("skipped: no ROM");
        return finishTest("free_cars_test");
    }
    const std::optional<Assets> assets = loadAssets(readWholeFile(TEST_ROM));
    expect(assets.has_value(), "the ROM gives its assets");
    if (assets) {
        const Content content = raceContent(*assets);
        testTakenOver(content, assets->world);
        testAnywhere(content, assets->world);
    }
    return finishTest("free_cars_test");
}
