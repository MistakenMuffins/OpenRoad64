// Measures traffic per client and the host's work per step. Run it by hand; the numbers depend on the PC.
#include "session.hpp"

#include <algorithm>
#include <chrono>

namespace {

void measure(int riders, int clients, std::size_t packets, BadNetworkSettings network) {
    HostSettings settings = raceSettings(riders - clients);
    settings.snapshot_packets = packets;
    Session session(settings, network);
    session.joinAll(std::vector<std::string>(static_cast<std::size_t>(clients), "Player"));
    session.race(5);
    const TrafficCount down_before = session.host().traffic()[0];
    const TrafficCount up_before = session.client(0).link()->sent();
    const ClientStats before = session.client(0).race().stats();
    session.race(20);
    const TrafficCount down = session.host().traffic()[0];
    const TrafficCount up = session.client(0).link()->sent();
    const ClientStats after = session.client(0).race().stats();
    const auto expected = static_cast<double>(after.parts_expected - before.parts_expected);

    double worst = 0, total = 0;
    constexpr int STEPS = 1200;
    double now = session.now();
    for (int i = 0; i < STEPS; i++) {
        now += 1.0 / STEPS_PER_SECOND;
        const auto start = std::chrono::steady_clock::now();
        session.host().update(now);
        const double time = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        worst = std::max(worst, time);
        total += time;
    }
    std::printf("%6d %7d %7zu %5.0f%% | %8.1f %8.1f | %5.2f %8.1f%% %6.1f%% | %7.3f %7.3f\n", riders, clients, packets,
                network.loss * 100, static_cast<double>(down.bytes - down_before.bytes) / 20 / 1000,
                static_cast<double>(up.bytes - up_before.bytes) / 20 / 1000,
                expected / static_cast<double>(after.snapshots - before.snapshots),
                100 * static_cast<double>(after.parts_received - before.parts_received) / expected,
                100 * static_cast<double>(after.snapshots_whole - before.snapshots_whole) / (20 * 30), total / STEPS, worst);
}

}  // namespace

int main(int count, char** arguments) {
    startTests(count, arguments);
    std::printf("riders clients packets  loss | down kB/s  up kB/s | parts  arrived   whole | step ms   worst\n"
                "(per client, with IP and UDP headers; whole: snapshots of which every part came)\n");
    measure(14, 4, 2, GOOD_NETWORK);
    measure(64, 4, 2, GOOD_NETWORK);
    measure(200, 4, 2, GOOD_NETWORK);
    measure(200, 4, 1, GOOD_NETWORK);
    measure(200, 4, 8, GOOD_NETWORK);
    measure(200, 4, 8, {100, 0, 0.05f});
    measure(14, 14, 2, GOOD_NETWORK);
    measure(64, 64, 2, GOOD_NETWORK);
    return 0;
}
