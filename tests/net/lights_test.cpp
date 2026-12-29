// The lights of single things: what each has been told for itself, a rider's own button for them, and mods that flash many of them
// online. Needs the ROM.
#include "session.hpp"

#include <algorithm>
#include <cstdio>
#include <format>

#include "../assets/read_file.hpp"
#include "assets/asset_names.hpp"
#include "assets/assets.hpp"
#include "game/cars/free_cars.hpp"
#include "game/object_lights.hpp"
#include "game/race/race_content.hpp"
#include "game/race/race_step.hpp"
#include "game/race/racer_info.hpp"
#include "game/things/motion.hpp"
#include "game/things/moving_object.hpp"
#include "game/things/taken_things.hpp"
#include "net/world_parts.hpp"

namespace {

constexpr int RATE = 25;
constexpr std::uint32_t FIRST_LAMP = 300;  // its number, any thing beside the road
constexpr std::uint32_t FLASHING = 30;     // vehicles, as many lamps, and later objects too
constexpr LightKinds HEAD = lightBit(LightKind::HEAD), RED = lightBit(LightKind::RED);

void testRules() {
    std::puts("Rules:");
    LightRules rules;
    check(rules.lit(ALL_LAMPS) == ALL_LAMPS && rules.lit(0) == 0, "without one the switches for all count");
    rules.set(ALL_LAMPS, false);
    check((rules.lit(switchedOn(true, 0)) & lightBit(LightKind::BLINKER)) != 0, "the police's blinkers go on by themselves without lamps");
    LightRules dark;
    dark.set(lightBit(LightKind::BLINKER), false);
    check(dark.lit(switchedOn(true, 0)) == ALL_LAMPS, "until they are switched off");
    rules.set(HEAD | RED, true);
    check(rules.lit(ALL_LAMPS) == (HEAD | RED) && rules.lit(0) == (HEAD | RED), "its own beats them, for each kind");
    rules.set(RED, std::nullopt);
    check(rules.lit(0) == HEAD && rules.lit(RED) == (HEAD | RED), "one kind follows them again");
    rules.set(ALL_LIGHTS, std::nullopt);
    check(rules == LightRules(), "and all do");

    Signals signals;
    for (const std::uint32_t thing : {9u, 4u, 7u}) {
        signals.setAt(thing, ALL_LAMPS, false);
    }
    check(signals.of_things.size() == 3 && signals.rulesOf(7).lit(ALL_LAMPS) == 0 && signals.rulesOf(8).lit(ALL_LAMPS) == ALL_LAMPS, "a lamp is off among others");
    signals.setAt(7, RED, true);
    signals.setAll(LightKind::RED, false);
    check(signals.rulesOf(7).lit(signals.on) == 0, "race.setSignal for all counts for those that had their own signal too");
    signals.setAt(4, ALL_LAMPS, std::nullopt);
    check(signals.of_things.size() == 2 && signals.rulesOf(4) == LightRules(), "nothing stays of one that follows the others again");
}

struct Race {
    World world;
    const WorldMap& map;
    RiderId ann, computer;

    Race(const Content& content, const WorldMap& world_map) : map(world_map) {
        world.content = content;
        expect(startRace(world, baseId(TRACK_BAYSIDE)), "a race");
        ann = addRider(world, "Ann", content.bikes[0].id, RiderControl::PLAYER);
        computer = addRider(world, "Bob", content.bikes[0].id, RiderControl::COMPUTER);
    }
    bool isOn(RiderId id) const { return world.riders.find(id)->has_lights; }
    void run(int steps, RideButtons buttons = {}) {
        RiderInput input;
        input.buttons = buttons;
        std::vector<RideEvent> events;
        for (int i = 0; i < steps; i++) {
            stepRace(world, map, std::vector<RiderInput>(world.riders.slotCount(), input), events);
            tidyWorld(world);
        }
    }
};

void testButton(const Content& content, const WorldMap& map) {
    std::puts("The button:");
    Race race(content, map);
    race.run(6 * RATE);
    expect(race.isOn(race.ann), "on at first, as they only shine when it is dark");
    race.run(20, {RideButton::LIGHTS});
    check(!race.isOn(race.ann), "held for 20 steps it switches once");
    race.run(1);
    race.run(1, {RideButton::LIGHTS});
    check(race.isOn(race.ann), "the next press switches back");
    race.run(1);
    fallOff(*race.world.riders.find(race.ann));
    race.run(3);
    expect(!race.world.riders.find(race.ann)->body.on_bike, "she lies on the road");
    race.run(2, {RideButton::LIGHTS});
    check(!race.isOn(race.ann), "there it works too");
    check(race.isOn(race.computer), "the computer's riders never do it by themselves");
    race.world.riders.find(race.computer)->orders.press_until[static_cast<std::size_t>(RideButton::LIGHTS)] = race.world.step + 5;
    race.run(10);
    check(!race.isOn(race.computer), "but if a mod has them press it, once");
}

void testTakenThing(const Content& content, const WorldMap& map) {
    std::puts("A lamp that becomes an object:");
    Race race(content, map);
    race.run(1);
    World& world = race.world;
    world.signals.setAt(0, HEAD, true);
    const ObjectId id = takeThing(world, 0);
    expect(world.objects.find(id) != nullptr, "race.takeThing");
    check(world.objects.find(id)->lights.lit(0) == HEAD && world.signals.of_things.empty(), "it keeps its rules");
    world.objects.find(id)->lights.set(RED, true);
    putThingBack(world, id);
    check(world.signals.rulesOf(0).lit(0) == (HEAD | RED), "also when it is put back");
}

// Each one keeps on, and off, for 1 to 3 steps. At 25 steps a second that is 4 to 12 flashes.
std::uint32_t stepsEach(std::uint32_t n) { return 1 + n % 3; }
bool isLit(std::uint32_t n, std::uint32_t step) { return step / stepsEach(n) % 2 == 1; }

void flash(World& world, bool with_objects) {
    std::uint32_t n = 0;
    for (auto [id, vehicle] : world.vehicles) {
        vehicle.lights.set(ALL_LAMPS, isLit(n++, world.step));
    }
    for (n = 0; n < FLASHING; n++) {
        world.signals.setAt(FIRST_LAMP + n, ALL_LAMPS, isLit(n, world.step));
    }
    n = 0;
    for (auto [id, object] : world.objects) {
        if (with_objects) {
            object.lights.set(ALL_LAMPS, isLit(n++, world.step));
        }
    }
}

// How long each light stayed as it was, against what the mod did.
struct Watched {
    struct One {
        bool is_lit = false;
        std::uint32_t steps = 0;
        int changes = 0;
    };
    std::vector<One> lights = std::vector<One>(3 * FLASHING);
    int changes = 0, wrong = 0;

    void look(std::uint32_t n, bool is_lit) {
        One& one = lights[n];
        if (is_lit != one.is_lit) {
            if (one.changes++ > 1) {  // the first one was already on its way
                changes++;
                wrong += one.steps != stepsEach(n % FLASHING);
            }
            one.is_lit = is_lit;
            one.steps = 0;
        }
        one.steps++;
    }
    void look(const World& world) {
        std::uint32_t n = 0;
        for (const auto [id, vehicle] : world.vehicles) {
            look(n++, vehicle.lights.on != 0);
        }
        for (n = 0; n < FLASHING; n++) {
            look(FLASHING + n, world.signals.rulesOf(FIRST_LAMP + n).on != 0);
        }
        n = 2 * FLASHING;
        for (const auto [id, object] : world.objects) {
            look(n++, object.lights.on != 0);
        }
    }
};

void testFlashing(const Assets& assets, const Content& content, const BadNetworkSettings& network, const char* name) {
    std::printf("Flashing, with %s:\n", name);
    enum { NOTHING, THINGS_STAND, FLASH, FLASH_OBJECTS_TOO } doing = NOTHING;
    HostSettings settings = raceSettings(2);
    settings.map = &assets.world;
    settings.content = content;
    settings.race.track = baseId(TRACK_BAYSIDE);
    const auto plan = std::make_shared<ScriptPlan>();
    plan->on_step = [&](World& world) {
        if (doing != NOTHING && world.vehicles.size() == 0) {
            const Vec3f middle = positionOf(*world.riders.find(world.race.order[0].rider));
            for (std::uint32_t n = 0; n < FLASHING; n++) {
                addFreeCar(world, 0, {middle.x + 40, middle.y + 8 * static_cast<float>(n), middle.z + 1}, 0);
                addObject(world, 0, {middle.x + 60, middle.y + 8 * static_cast<float>(n), middle.z}, 0);
            }
        }
        if (doing >= FLASH) {
            flash(world, doing == FLASH_OBJECTS_TOO);
        }
    };
    settings.make_scripts = makeTestScripts(plan);
    Session session(std::move(settings), network);
    session.joinAll({"Ann"});

    const auto bytesInTenSeconds = [&] {
        session.idle(5);
        const std::uint64_t before = session.host().traffic()[0].bytes;
        session.idle(10);
        return static_cast<double>(session.host().traffic()[0].bytes - before) / (10 * RATE);
    };
    doing = THINGS_STAND;
    session.idle(5);
    const double usual = bytesInTenSeconds();
    doing = FLASH;
    const double flashing = bytesInTenSeconds();
    std::printf("      %.0f bytes a step, and %.0f without the flashing\n", flashing, usual);
    check(flashing - usual < 700, std::format("it takes {:.0f} bytes a step", flashing - usual));

    // Meanwhile Ann presses her button now and then.
    doing = FLASH_OBJECTS_TOO;
    session.idle(1);
    Watched shown, newest;
    std::uint32_t last = 0;
    bool is_held = false, was_held = false, wants_on = session.clients()[0]->rider()->has_lights;
    int presses = 0, late = 0;
    session.run(60, [&](TestClient& each, std::size_t) {
        const ClientRace& race = each.client->race();
        if (race.step() != last) {
            if (is_held && !was_held) {  // in the step that has just been done
                wants_on = !wants_on;
                presses++;
            }
            was_held = is_held;
            last = race.step();
            shown.look(race.world());
            newest.look(race.confirmedWorld());
            late += each.rider()->has_lights != wants_on;
            is_held = last % 20 < 4;
        }
        RiderInput input;
        input.buttons.set(RideButton::LIGHTS, is_held);
        return input;
    });
    check(presses > 60 && late == 0, std::format("Ann presses her button {} times, and it answers at once: {} steps wrong", presses, late));
    std::printf("      %d of %d flashes would be too long or short if the newest news were shown\n", newest.wrong, newest.changes);
    check(shown.changes > 60 * RATE * 3 * static_cast<int>(FLASHING) / 3, std::format("{} changes were seen", shown.changes));
    check(shown.wrong * 50 < shown.changes, std::format("{} of them came a step or more too early or too late", shown.wrong));
    doing = NOTHING;  // else the host is always a change ahead
    session.checkAgreement();
}

}  // namespace

int main(int argument_count, char** arguments) {
    startTests(argument_count, arguments);
    testRules();
    if (std::string(TEST_ROM).empty()) {
        std::puts("skipped: no ROM");
        return finishTest("lights_test");
    }
    const std::optional<Assets> assets = loadAssets(readWholeFile(TEST_ROM));
    expect(assets.has_value(), "the ROM gives its assets");
    if (assets) {
        const Content content = raceContent(*assets);
        testButton(content, assets->world);
        testTakenThing(content, assets->world);
        testFlashing(*assets, content, GOOD_NETWORK, "a good connection");
        testFlashing(*assets, content, FAR_NETWORK, "one that takes 50 ms and loses 5%");
        testFlashing(*assets, content, WORSE_NETWORK, "one that takes 100 ms and loses 10%");
    }
    return finishTest("lights_test");
}
