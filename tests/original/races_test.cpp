// The tester itself: whether races can be repeated from any moment, whether reading and writing the
// original's race loses nothing, and whether the standard races have everything in them that the physics
// must be compared in.
#include <array>
#include <cstdio>
#include <mutex>
#include <thread>

#include "../check_test.hpp"
#include "calls.hpp"

namespace {

void runSeconds(OriginalRace& race, int seconds) {
    for (int i = 0; i < seconds * race.setup().frames_per_second && race.step(); i++) {
    }
}

void testSnapshots(const OriginalGame& game) {
    OriginalRace race(game, {.name = "snapshots", .track = 2, .driver = Driver::STEADY, .seed = 9});
    race.start();
    // Always the same controller, as the driver changes his mind.
    race.drive = [] { return Controller{.buttons = Controller::Z}; };
    runSeconds(race, 8);
    const ConsoleState state = race.save();
    runSeconds(race, 4);
    const u64 first = race.console().cpu.ramHash();
    race.load(state);
    runSeconds(race, 4);
    expect(race.console().cpu.ramHash() == first, "from a snapshot a race goes on in exactly the same way");
    race.load(state);
    race.drive = [] { return Controller{.buttons = Controller::Z, .stick_x = 60}; };
    runSeconds(race, 4);
    expect(race.console().cpu.ramHash() != first, "and in another way with another controller");

    GameMemory& memory = race.memory();
    RaceCopy copy = memory.makeCopy();
    memory.read(copy);
    expect(memory.compare(copy).empty(), "what was just read is the same");
    const u64 before = race.console().cpu.ramHash();
    RaceCopy other = memory.makeCopy();
    other.world = copy.world;
    memory.write(other);  // it knows nothing yet, so it writes everything
    expect(race.console().cpu.ramHash() == before, "writing back what was read changes nothing");

    Bike& bike = copy.world.riders.find({3, 1})->machine;
    bike.wheel[WheelPlace::REAR].omega += 1;
    bike.tumbling = !bike.tumbling;
    const std::vector<Difference> differences = memory.compare(copy);
    expect(differences.size() == 2 && differences[0].member == "racer 3 bike wheel[1].omega" && differences[1].member == "racer 3 bike tumbling",
           "every change is found, with its name");
    memory.write(copy);
    expect(memory.compare(copy).empty(), "and can be written");
}

struct Seen {
    std::array<int, 14> states{};
    int frames = 0;
    int off_bike = 0;
    int in_water = 0;
    int off_road = 0;
    int on_top = 0;
    int stunned = 0;
    int put_back = 0;
    float top_speed = 0;
};

Seen watch(const OriginalGame& game, const RaceSetup& setup) {
    Seen seen;
    OriginalRace race(game, setup);
    race.start();
    RaceCopy copy = race.memory().makeCopy();
    const u32 place = race.memory().global("RR_bikePlace");
    race.console().cpu.setProbe(place, [&] { seen.put_back++; });
    while (race.step()) {
        race.memory().read(copy);
        for (auto [id, rider] : copy.world.riders) {
            if (!race.memory().isRacing(static_cast<int>(id.index))) {
                continue;
            }
            const Bike& bike = rider.machine;
            const Surface surface = bike.obj[BikePoint::BODY].now.surface;
            seen.frames++;
            seen.states[static_cast<std::size_t>(bike.state)]++;
            seen.off_bike += !rider.body.on_bike;
            seen.in_water += surface == Surface::WATER;
            seen.off_road += surface != Surface::ROAD;
            seen.on_top += bike.on_top[BikePoint::FRONT_WHEEL] || bike.on_top[BikePoint::REAR_WHEEL];
            seen.stunned += rider.body.stun_time > 0 || rider.body.blind_time > 0;
            seen.top_speed = std::max(seen.top_speed, bike.body.speed);
        }
    }
    return seen;
}

void testVariety(const OriginalGame& game) {
    static constexpr const char* STATES[] = {"stopped", "riding", "rear slide", "front slide", "sliding", "burnout", "airborne", "wheelie",
                                             "stoppie", "wheelie slide", "stoppie slide", "down on its body", "down on its front", "down on its rear"};
    std::array<int, 14> states{};
    int off_bike = 0, in_water = 0, put_back = 0, on_top = 0;
    std::mutex mutex;
    std::vector<std::jthread> threads;
    for (const RaceSetup& setup : standardRaces()) {
        threads.emplace_back([&] {
            const Seen seen = watch(game, setup);
            const std::scoped_lock lock(mutex);
            std::printf("%-24s %6d bike frames: off the bike %d, in water %d, off the road %d, on top of something %d, stunned %d, put back %d; top speed %.0f\n",
                        setup.name.c_str(), seen.frames, seen.off_bike, seen.in_water, seen.off_road, seen.on_top, seen.stunned, seen.put_back, seen.top_speed);
            for (std::size_t i = 0; i < states.size(); i++) {
                states[i] += seen.states[i];
            }
            off_bike += seen.off_bike;
            in_water += seen.in_water;
            put_back += seen.put_back;
            on_top += seen.on_top;
        });
    }
    threads.clear();
    for (std::size_t i = 0; i < states.size(); i++) {
        std::printf("  %-18s %d\n", STATES[i], states[i]);
        expect(states[i] > 0, STATES[i]);
    }
    expect(off_bike > 500 && in_water > 50 && put_back > 10 && on_top > 10,
           "riders fall off, end in the water, stand on walls and are put back on the road");
}

}  // namespace

int main() {
    const std::shared_ptr<const OriginalGame> game = originalGameForTests();
    if (!game) {
        std::printf("races_test skipped: no ROM\n");
        return 0;
    }
    testSnapshots(*game);
    testVariety(*game);
    return finishTest("races_test");
}
