// Objects that mods put into a race, on the ROM's roads. And does everybody have the same race then, also after it was sent to another PC
// in the middle of it? Needs the ROM.
#include "session.hpp"

#include <cmath>
#include <cstdio>
#include <format>

#include "../assets/read_file.hpp"
#include "assets/asset_names.hpp"
#include "assets/assets.hpp"
#include "game/things/moving_object.hpp"
#include "game/race/race_content.hpp"
#include "game/race/race_step.hpp"
#include "net/world_parts.hpp"

namespace {

constexpr int RATE = 25;
constexpr int COW = 0x7D;  // in WorldMap::object_kinds

World emptyRace(const Content& content, const TextId& track) {
    World world;
    world.content = content;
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

void testMoves(const Content& content, const WorldMap& map) {
    World world = emptyRace(content, baseId(TRACK_BAYSIDE));
    const Vec2f start = content.tracks.find(world.track)->path->nodes[10].pos;
    const ObjectId cow = addObject(world, COW, {start.x, start.y, 0}, 0);
    world.objects.find(cow)->vel = {2, 0, 0};
    world.objects.find(cow)->spin = {0, 0, 1};
    world.taken_things = {7, 300};
    run(world, map, 5);
    const float gone = world.objects.find(cow)->pos_next.x - start.x;
    check(std::fabs(gone - 10) < 0.1f, std::format("a cow with 2 m a second is {:.1f} m further after 5 s", static_cast<double>(gone)));
    expect(isWhole(world, map), "another PC would take this race");

    World copy = emptyRace(content, world.track);
    const WorldParts parts = partsOf(world);
    bool is_taken = true;
    for (const auto& [key, part] : parts) {
        is_taken = setPart(copy, key, part) && is_taken;
    }
    expect(is_taken && partsOf(copy) == parts, "and has the same one then");
    run(world, map, 10);
    run(copy, map, 10);
    expect(partsOf(copy) == partsOf(world), "which goes on the same");
    removeObject(world, cow);
    expect(world.objects.size() == 0 && isWhole(world, map), "and it can be taken away");
}

}  // namespace

int main(int argument_count, char** arguments) {
    startTests(argument_count, arguments);
    if (std::string(TEST_ROM).empty()) {
        std::puts("skipped: no ROM");
        return finishTest("objects_test");
    }
    const std::optional<Assets> assets = loadAssets(readWholeFile(TEST_ROM));
    expect(assets.has_value(), "the ROM gives its assets");
    if (assets) {
        const Content content = raceContent(*assets);
        testMoves(content, assets->world);
    }
    return finishTest("objects_test");
}
