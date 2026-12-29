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
#include "game/things/push_field.hpp"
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

void testOnItsWay(const Content& content, const WorldMap& map) {
    World world = emptyRace(content, baseId(TRACK_BAYSIDE));
    const Vec2f start = content.tracks.find(world.track)->path->nodes[10].pos;
    const Vec3f place = {start.x, start.y, 0}, goal = {start.x + 20, start.y, 0};
    const ObjectId cow = addObject(world, COW, place, 0);
    const ObjectId other = addObject(world, COW, goal, 1);
    sendObject(*world.objects.find(cow), goal, 2);
    world.objects.find(other)->leave_step = 3 * RATE;
    world.taken_things = {7, 300};
    addPushField(world.push_fields, {.pos = {}, .object = cow, .radius = 5, .height = 3, .pull = 10, .push = {}});
    run(world, map, 5);
    const MovingObject& object = *world.objects.find(cow);
    const float gone = object.pos_next.x - place.x;
    check(std::fabs(gone - 10) < 0.5f, std::format("a cow that goes 2 m a second is {:.1f} m further after 5 s", static_cast<double>(gone)));
    check(world.objects.find(other) == nullptr, "one that has its time is gone after it");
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
    check(world.objects.find(cow)->motion == ObjectMotion::STANDS && std::fabs(world.objects.find(cow)->pos.x - goal.x) < 0.01f, "the cow stands where it was sent");
    removeObject(world, cow);
    run(world, map, 0.1f);
    expect(world.push_fields.all.empty(), "a field goes with its object");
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
        testOnItsWay(content, assets->world);
    }
    return finishTest("objects_test");
}
