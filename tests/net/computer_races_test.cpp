// Whole races of the computer's riders on the original's tracks: does everybody get to the finish, and do they fight? With any number of
// steps a second, and does a race that was saved go on the same? Needs the player's ROM.
//
//     computer_races_test             all of it
//     computer_races_test ROM speed   not a test: how long a step takes with so many of them
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <format>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "../assets/read_file.hpp"
#include "../check_test.hpp"
#include "assets/asset_names.hpp"
#include "assets/assets.hpp"
#include "game/core/float_mode.hpp"
#include "game/race/race.hpp"
#include "game/race/race_content.hpp"
#include "game/race/race_step.hpp"
#include "game/race/rules.hpp"
#include "game/riders/pick.hpp"
#include "net/world_parts.hpp"

namespace {

constexpr unsigned THREADS = 6;
constexpr int RIDERS = 13;

struct Setting {
    TextId track;
    RaceLevel level = RaceLevel::LEVEL_3;
    int steps_per_second = 25;
    int riders = RIDERS;
    std::uint32_t seed = 1;
};

World beginRace(const Content& content, const Setting& setting) {
    World world;
    world.content = content;
    world.random.seed = setting.seed;
    world.rules.level = setting.level;
    world.rules.steps_per_second = setting.steps_per_second;
    world.rules.computer_riders.count = setting.riders;
    const TrackPath& path = *content.tracks.find(setting.track)->path;
    world.rules.mode = path.start != 0 ? GameMode::ONE_LAP : GameMode::THRASH;
    startRace(world, setting.track, {});
    addComputerRiders(world);
    return world;
}

struct Result {
    int finished = 0;
    int wrecked = 0;
    int riding = 0;            // still, when the time was up
    float longest_stop = 0;    // seconds that somebody took for 10 metres of the track
    float last_time = 0;       // of the finish
    float mean_time = 0;
    int put_back = 0;
};

// Until nobody rides any more, or half an hour.
Result rideToFinish(const WorldMap& map, World& world) {
    constexpr float MOST_SECONDS = 1800;
    constexpr float PROGRESS = 10;  // metres
    struct Progress {
        float dist = -1e9f;
        float seconds = 0;
    };
    std::vector<Progress> progress(world.riders.slotCount());
    std::vector<RideEvent> events;
    const std::vector<RiderInput> inputs(world.riders.slotCount());
    Result result;
    bool is_racing = true;
    for (float seconds = 0; is_racing && seconds < MOST_SECONDS; seconds += world.rules.stepSeconds()) {
        events.clear();
        stepRace(world, map, inputs, events);
        result.put_back += static_cast<int>(std::ranges::count(events, RideEventKind::PUT_BACK, &RideEvent::kind));
        is_racing = world.race.phase == RacePhase::COUNTDOWN;
        for (const TrackPos& place : world.race.order) {
            const Rider& rider = *world.riders.find(place.rider);
            is_racing = is_racing || rider.info.racing;
            Progress& last = progress[place.rider.index];
            if (!rider.info.racing || world.race.phase == RacePhase::COUNTDOWN || place.dist > last.dist + PROGRESS) {
                last = {place.dist, seconds};
            }
            result.longest_stop = std::max(result.longest_stop, seconds - last.seconds);
        }
    }
    for (const auto [id, rider] : world.riders) {
        result.finished += rider.info.finished ? 1 : 0;
        result.wrecked += rider.info.wrecked ? 1 : 0;
        result.riding += rider.info.racing ? 1 : 0;
        if (rider.info.finished) {
            const float time = static_cast<float>(rider.info.race_time) / 100;
            result.last_time = std::max(result.last_time, time);
            result.mean_time += time;
        }
    }
    result.mean_time /= static_cast<float>(std::max(result.finished, 1));
    return result;
}

std::vector<Result> rideAll(const Assets& assets, const Content& content, const std::vector<Setting>& settings) {
    std::vector<Result> results(settings.size());
    std::atomic<std::size_t> next = 0;
    std::vector<std::jthread> threads;
    for (unsigned i = 0; i < THREADS; i++) {
        threads.emplace_back([&] {
            for (std::size_t number = next++; number < settings.size(); number = next++) {
                World world = beginRace(content, settings[number]);
                results[number] = rideToFinish(assets.world, world);
            }
        });
    }
    threads.clear();
    return results;
}

std::string describe(const Result& result) {
    return std::format("{:2} finished, {:2} wrecked, {:2} still ride; mean {:6.1f} s, last {:6.1f} s; {:3} times put back; slowest 10 m in {:5.1f} s", result.finished, result.wrecked, result.riding,
                       result.mean_time, result.last_time, result.put_back, result.longest_stop);
}

// Every track, with riders of another level on each.
void testAllTracks(const Assets& assets, const Content& content) {
    constexpr float STUCK = 60;  // seconds
    constexpr RaceLevel LEVELS[] = {RaceLevel::LEVEL_1, RaceLevel::LEVEL_2, RaceLevel::LEVEL_3, RaceLevel::LEVEL_4, RaceLevel::LEVEL_5, RaceLevel::INSANITY, RaceLevel::SCOOTER};
    std::vector<Setting> settings;
    for (const auto& [id, track] : content.tracks) {
        if (track.path) {
            settings.push_back({.track = id, .level = LEVELS[settings.size() % std::size(LEVELS)]});
        }
    }
    const std::vector<Result> results = rideAll(assets, content, settings);
    int stuck = 0;
    int finished = 0;
    int wrecked = 0;
    for (std::size_t i = 0; i < results.size(); i++) {
        const bool is_stuck = results[i].riding > 0 || results[i].longest_stop > STUCK || results[i].finished + results[i].wrecked != RIDERS;
        std::printf("  %-34s level %d: %s%s\n", settings[i].track.text().c_str(), static_cast<int>(settings[i].level) + 1, describe(results[i]).c_str(), is_stuck ? "  <- STUCK" : "");
        stuck += is_stuck ? 1 : 0;
        finished += results[i].finished;
        wrecked += results[i].wrecked;
    }
    expect(stuck == 0 && results.size() > 50, std::format("{} tracks with {} riders each: {} finished, {} wrecked, nobody is stuck", results.size(), RIDERS, finished, wrecked).c_str());
}

void testRates(const Assets& assets, const Content& content) {
    constexpr int RATES[] = {17, 20, 25, 30, 60};
    constexpr int TRACKS = 8;
    constexpr float MOST_DIFFERENCE = 0.15f;
    std::vector<Setting> settings;
    for (const int rate : RATES) {
        for (int i = 0; i < TRACKS; i++) {
            settings.push_back({.track = content.tracks[static_cast<std::uint32_t>(i * 5)].id, .steps_per_second = rate, .seed = 7});
        }
    }
    const std::vector<Result> results = rideAll(assets, content, settings);
    float times[std::size(RATES)]{};
    bool is_right = true;
    for (std::size_t rate = 0; rate < std::size(RATES); rate++) {
        int finished = 0, wrecked = 0, put_back = 0;
        for (int i = 0; i < TRACKS; i++) {
            const Result& result = results[rate * TRACKS + static_cast<std::size_t>(i)];
            times[rate] += result.mean_time / TRACKS;
            finished += result.finished;
            wrecked += result.wrecked;
            put_back += result.put_back;
            is_right = is_right && result.riding == 0;
        }
        std::printf("  %2d steps a second: %6.1f s in the mean, %3d finished, %3d wrecked, %4d times put back\n", RATES[rate], times[rate], finished, wrecked, put_back);
    }
    for (const float time : times) {
        is_right = is_right && std::abs(time / times[2] - 1) < MOST_DIFFERENCE;
    }
    expect(is_right, "nobody is stuck at any rate, and the races take about as long");
}

// In the middle of the race, everything that is sent to another PC is enough to go on with.
void testSaved(const Assets& assets, const Content& content) {
    World world = beginRace(content, {.track = content.tracks[5].id, .level = RaceLevel::LEVEL_5, .seed = 3});
    const std::vector<RiderInput> inputs(world.riders.slotCount());
    std::vector<RideEvent> events;
    const auto ride = [&](World& which, int steps) {
        for (int i = 0; i < steps; i++) {
            events.clear();
            stepRace(which, assets.world, inputs, events);
        }
    };
    bool is_same = true;
    for (int i = 0; i < 6; i++) {
        ride(world, 401);
        World loaded;
        loaded.content = content;
        for (const auto& [key, part] : partsOf(world)) {
            is_same = is_same && setPart(loaded, key, part);
        }
        is_same = is_same && isWhole(loaded, assets.world);
        World copy = world;
        ride(copy, 700);
        ride(loaded, 700);
        is_same = is_same && partsOf(copy) == partsOf(loaded);
    }
    expect(is_same, "a race that was saved six times on the way goes on the same, to the last bit");
}

// With the original's bugs and without them.
void testFights(const Assets& assets, const Content& content) {
    constexpr int RACES = 6;
    constexpr int SECONDS = 150;
    struct Fights {
        int blows = 0, knocked_out = 0;
    };
    const auto fight = [&](void (*prepare)(World&)) {
        Fights fights;
        for (int race = 0; race < RACES; race++) {
            World world = beginRace(content, {.track = content.tracks[static_cast<std::uint32_t>(race * 4)].id, .level = RaceLevel::LEVEL_5, .seed = 11u + static_cast<std::uint32_t>(race)});
            prepare(world);
            const std::vector<RiderInput> inputs(world.riders.slotCount());
            std::vector<RideEvent> events;
            for (int i = 0; i < SECONDS * world.rules.steps_per_second; i++) {
                events.clear();
                stepRace(world, assets.world, inputs, events);
                for (const RideEvent& event : events) {
                    const bool is_blow = event.kind == RideEventKind::BLOW || event.kind == RideEventKind::BIKE_KICKED || event.kind == RideEventKind::WHEEL_JAMMED;
                    fights.blows += is_blow ? 1 : 0;
                    fights.knocked_out += event.kind == RideEventKind::KNOCKED_OUT ? 1 : 0;
                }
            }
        }
        return fights;
    };
    const auto report = [](const char* what, const Fights& fights) {
        return std::format("{}: {} blows, {} knocked out", what, fights.blows, fights.knocked_out);
    };
    const Fights usual = fight([](World&) {});
    expect(usual.blows > 20, report("they fight", usual).c_str());
    const Fights fixed = fight([](World& world) { world.bugs = {}; });
    expect(fixed.blows > 20, report("without the original's bugs too", fixed).c_str());
}

// --- Not a test ---

struct Costs {
    double collisions = 0;  // and all forces
    double driving = 0;
    double moving = 0;
    double other = 0;       // standings, places, who is over the finish
};

// stepRace(), with a watch on its parts.
void timedStep(World& world, const WorldMap& map, std::vector<RideEvent>& events, Costs& costs) {
    auto last = std::chrono::steady_clock::now();
    const auto lap = [&](double& cost) {
        const auto now = std::chrono::steady_clock::now();
        cost += std::chrono::duration<double, std::micro>(now - last).count();
        last = now;
    };
    const ConsoleFloats float_mode;
    Ride ride(world, map, makeStepLength(world.rules.stepSeconds()), events);
    world.step++;
    beginRaceStep(ride);
    lap(costs.other);
    collideAndPush(ride);
    lap(costs.collisions);
    for (auto [id, rider] : world.riders) {
        driveRider(ride, rider, {});
    }
    lap(costs.driving);
    moveRiders(ride);
    lap(costs.moving);
    endRaceStep(ride);
    lap(costs.other);
}

void speed(const Assets& assets, const Content& content) {
    constexpr int STEPS = 2000;
    std::puts("us a step in the mean                   riders      all  collisions, forces   driving   moving   the rest");
    for (const TrackNumber track : {TRACK_BAYSIDE, TRACK_DOUBLE_EIGHT}) {
        for (const int riders : {1, 13, 50, 200}) {
            World world = beginRace(content, {.track = baseId(track), .riders = riders, .seed = 3});
            if (world.rules.mode == GameMode::ONE_LAP) {
                world.rules.mode = GameMode::SEVEN_LAPS;
            }
            std::vector<RideEvent> events;
            Costs costs;
            for (int step = 0; step < STEPS; step++) {
                events.clear();
                timedStep(world, assets.world, events, costs);
            }
            std::printf("  %-34s %8d %8.1f %19.1f %9.1f %8.1f %10.1f\n", baseId(track).text().c_str(), riders, (costs.collisions + costs.driving + costs.moving + costs.other) / STEPS,
                        costs.collisions / STEPS, costs.driving / STEPS, costs.moving / STEPS, costs.other / STEPS);
        }
    }
}

}  // namespace

int main(int argc, char** argv) {
    const std::string path = argc > 1 ? argv[1] : TEST_ROM;
    if (path.empty()) {
        std::puts("computer_races_test skipped: no ROM");
        return 0;
    }
    const std::optional<Assets> assets = loadAssets(readWholeFile(path));
    if (!assets) {
        std::puts("computer_races_test skipped: no ROM");
        return 0;
    }
    const Content content = raceContent(*assets);
    if (argc > 2) {
        speed(*assets, content);
        return 0;
    }
    testFights(*assets, content);
    testSaved(*assets, content);
    testRates(*assets, content);
    testAllTracks(*assets, content);
    return finishTest("computer_races_test");
}
