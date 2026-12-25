// Rides whole races online on the game's own tracks and measures: corrections, traffic, time and memory. Also checks
// that all agree. Run it by hand, the times depend on the PC: net_speed ROM [--seed N]
#include "session.hpp"

#include <algorithm>
#include <chrono>
#include <format>

#include <windows.h>
// After windows.h:
#include <psapi.h>

#include "../assets/read_file.hpp"
#include "assets/asset_names.hpp"
#include "game/race/race_content.hpp"

namespace {

using Clock = std::chrono::steady_clock;

double milliseconds(Clock::time_point start) { return std::chrono::duration<double, std::milli>(Clock::now() - start).count(); }

double usedMegabytes() {
    PROCESS_MEMORY_COUNTERS memory{};
    GetProcessMemoryInfo(GetCurrentProcess(), &memory, sizeof(memory));
    return static_cast<double>(memory.WorkingSetSize) / 1e6;
}

HostSettings gameSettings(const Assets& assets, const Content& content, TrackNumber track, int computer_riders) {
    HostSettings settings = raceSettings(computer_riders);
    settings.map = &assets.world;
    settings.content = content;
    settings.race.track = baseId(track);
    for (std::size_t i = 0; i < settings.computer_riders.size(); i++) {
        settings.computer_riders[i].bike = content.bikes[static_cast<std::uint32_t>(i % content.bikes.size())].id;
    }
    return settings;
}

struct Ride {
    TrackNumber track;
    int riders;
    int clients;
    BadNetworkSettings network;
    double seconds;
};

void measure(const Assets& assets, const Content& content, const Ride& ride) {
    const double megabytes_before = usedMegabytes();
    Session session(gameSettings(assets, content, ride.track, ride.riders - ride.clients), ride.network);
    std::vector<std::string> names;
    for (int i = 0; i < ride.clients; i++) {
        names.push_back("Player " + std::to_string(i + 1));
    }
    session.joinAll(names);
    const double megabytes = (usedMegabytes() - megabytes_before) / (ride.clients + 1);
    const TrafficCount down = session.host().traffic()[0];
    const TrafficCount up = session.client(0).link()->sent();
    const ClientStats before = session.client(0).race().stats();
    const std::uint64_t late = session.host().stats().inputs_missing;
    session.race(ride.seconds);

    const ClientStats& after = session.client(0).race().stats();
    const double minutes = ride.seconds / 60;
    const auto aMinute = [&](std::uint64_t now, std::uint64_t then) { return static_cast<double>(now - then) / minutes; };
    const auto aSecond = [&](std::uint64_t now, std::uint64_t then) { return static_cast<double>(now - then) / ride.seconds / 1000; };
    int crashes = 0, touches = 0;
    for (const RideEvent& event : session.events()) {
        crashes += event.kind == RideEventKind::RIDER_THROWN_OFF;
        touches += event.kind == RideEventKind::BIKES_TOUCH;
    }
    std::printf("%-24s %3d %3d %5.0f %4.0f%% | %5.1f %5.2f m %5.1f %5.2f m %4.1f | %5.1f %5.1f | %5.1f %4.0f%% | %4d %4d | %5.1f\n", baseId(ride.track).text().c_str(),
                ride.riders, ride.clients, ride.network.delay_ms * 2, ride.network.loss * 100, aMinute(after.own_corrections, before.own_corrections),
                after.largest_own, aMinute(after.other_corrections, before.other_corrections) / std::max(1, ride.riders - 1), after.largest_other,
                aMinute(after.cuts, before.cuts), aSecond(session.host().traffic()[0].bytes, down.bytes),
                aSecond(session.client(0).link()->sent().bytes, up.bytes),
                static_cast<double>(after.steps_again - before.steps_again) / static_cast<double>(after.steps_confirmed - before.steps_confirmed),
                100 * static_cast<double>(session.host().stats().inputs_missing - late) / (ride.seconds * session.host().world().rules.steps_per_second * ride.clients),
                crashes, touches, megabytes);
    session.checkAgreement();
}

// The time that a step takes on the host and on a client, alone.
void measureTime(const Assets& assets, const Content& content, int riders, const BadNetworkSettings& network) {
    Session session(gameSettings(assets, content, TRACK_BAYSIDE, riders - 2), network);
    session.joinAll({"Ann", "Bob"});
    session.race(10);
    double host_all = 0, host_worst = 0, client_all = 0, client_worst = 0;
    double now = session.now();
    constexpr int STEPS = 1000;
    for (int i = 0; i < STEPS; i++) {
        now += session.host().world().rules.stepSeconds();
        auto start = Clock::now();
        session.host().update(now);
        host_all += milliseconds(start);
        host_worst = std::max(host_worst, milliseconds(start));
        for (std::size_t c = 0; c < 2; c++) {
            const std::vector<RiderInput> inputs = {botInput(*session.clients()[c], 0)};
            start = Clock::now();
            session.client(c).update(now, inputs);
            if (c == 0) {
                client_all += milliseconds(start);
                client_worst = std::max(client_worst, milliseconds(start));
            }
        }
    }
    std::printf("%3d riders, %3.0f ms: host %.3f ms a step, at most %.3f; client %.3f, at most %.3f\n", riders, network.delay_ms * 2, host_all / STEPS,
                host_worst, client_all / STEPS, client_worst);
}

// However the clocks stand to each other at the start: the client soon knows when its input has to go out.
void testStarts(const Assets& assets, const Content& content) {
    double worst = 0;
    for (int i = 0; i < 60; i++) {
        Session session(gameSettings(assets, content, TRACK_BUMPS_N_JUMPS, 1), {5.0 + 2 * i, i % 3 * 5.0, i % 2 * 0.05f});
        session.joinAll({"Ann"});
        session.race(2);
        const std::uint64_t late = session.host().stats().inputs_missing;
        session.race(5);
        worst = std::max(worst, static_cast<double>(session.host().stats().inputs_missing - late) / 125);
    }
    check(worst < 0.1, std::format("60 ways to begin: at most {:.0f}% of the inputs late", worst * 100));
}

}  // namespace

int main(int count, char** arguments) {
    if (count < 2) {
        std::puts("net_speed ROM [--seed N]");
        return 2;
    }
    startTests(count - 1, arguments + 1);
    const std::optional<Assets> assets = loadAssets(readWholeFile(arguments[1]));
    if (!assets) {
        std::puts("that isn't the ROM");
        return 2;
    }
    const Content content = raceContent(*assets);
    testStarts(*assets, content);
    std::puts("                         lag   lost | corrections a minute: own, others (each), cuts | kB/s down up | again  late | falls touches | MB each");
    for (const float lag : {0.0f, 50.0f, 100.0f, 200.0f}) {
        for (const float loss : {0.0f, 0.02f, 0.10f}) {
            measure(*assets, content, {TRACK_BUMPS_N_JUMPS, 6, 2, {lag / 2, lag / 10, loss}, 90});
        }
    }
    for (const TrackNumber track : {TRACK_BAYSIDE, TRACK_THAT_DAM_RACE}) {
        measure(*assets, content, {track, 6, 2, {50, 10, 0.02f}, 120});
    }
    for (const int riders : {2, 14, 50}) {
        measure(*assets, content, {TRACK_BUMPS_N_JUMPS, riders, 2, {50, 10, 0.02f}, 60});
    }
    measure(*assets, content, {TRACK_BUMPS_N_JUMPS, 14, 14, {50, 10, 0.02f}, 60});
    measure(*assets, content, {TRACK_BUMPS_N_JUMPS, 50, 50, {50, 10, 0.02f}, 30});
    for (const int riders : {2, 14, 50}) {
        measureTime(*assets, content, riders, GOOD_NETWORK);
        measureTime(*assets, content, riders, {50, 10, 0.02f});
    }
    return finishTest("net_speed");
}
