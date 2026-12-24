// The host on its own thread, in real time: what a stalled window does to the others.
#include "session.hpp"

#include <atomic>
#include <chrono>
#include <cmath>
#include <thread>

#include "net/host_thread.hpp"

namespace {

double secondsNow() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

void sleepSeconds(double seconds) {
    std::this_thread::sleep_for(std::chrono::duration<double>(seconds));
}

ClientSettings clientSettings(const std::string& name) {
    ClientSettings settings;
    settings.players = {{name, {}}};
    settings.mods = {baseMod()};
    settings.make_scripts = makeTestScripts();
    return settings;
}

constexpr RiderInput FORWARD[1] = {{0, 127, false, {}}};

void runFrames(Client& client, double seconds) {
    for (const double end = secondsNow() + seconds; secondsNow() < end;) {
        client.update(secondsNow(), FORWARD);
        sleepSeconds(0.005);
    }
}

void testStalledMainLoop() {
    std::printf("The main loop stands still for 1.5 s while the host runs in the same program\n");
    HostThread host(openUdp(0, false), raceSettings());
    // Another player's PC.
    std::atomic<bool> is_done = false;
    std::atomic<std::uint64_t> snapshots = 0;
    std::atomic<float> speed = 0;
    std::thread other_pc([&] {
        Client bob(openUdp(0, false), host.address(), clientSettings("Bob"));
        while (!is_done) {
            runFrames(bob, 0.02);
            snapshots = bob.race().stats().snapshots;
            const Rider* rider = bob.world().riders.find(bob.localRiders()[0]);
            speed = rider != nullptr ? rider->motion.speed : 0;
        }
    });

    Client ann(openUdp(0, false), host.address(), clientSettings("Ann"));
    runFrames(ann, 1.5);
    check(ann.state() == ClientState::PLAYING && host.status().state == HostState::RUNNING, "the host runs and Ann rides");
    host.run([](Host& h) {
        h.world().sky.weather = Weather::SNOW;
        h.world().shared_values[textId("test:from_console")] = true;
    });
    runFrames(ann, 0.3);
    check(ann.world().sky.weather == Weather::SNOW && ann.world().shared_values.size() == 1, "a command changes the race for the players");

    const std::uint64_t snapshots_before = snapshots;
    const std::uint32_t step_before = host.status().step;
    const double stall_start = secondsNow();
    sleepSeconds(1.5);  // Windows holds the main loop while a window is dragged
    const double stall = secondsNow() - stall_start;
    const double steps = host.status().step - step_before;
    const auto got = static_cast<double>(snapshots - snapshots_before);
    check(std::abs(steps - stall * STEPS_PER_SECOND) < 12, std::format("the race went on: {} steps in {:.2f} s", steps, stall));
    check(got > stall * 30 * 0.8 && speed > 20, std::format("the other player got {} snapshots and rides", got));
    runFrames(ann, 0.5);
    const Rider* own = ann.world().riders.find(ann.localRiders()[0]);
    check(ann.state() == ClientState::PLAYING && own != nullptr && own->motion.speed > 20, "Ann rides on afterwards");
    const HostStatus status = host.status();
    check(status.players.size() == 2 && !status.players[0].is_silent, "the status shows both players");
    std::printf("      the host came late %u times\n", status.late_updates);
    is_done = true;
    other_pc.join();
}

void testInOneProgram() {
    std::printf("Single player: host thread and client without sockets\n");
    MemoryNetwork network;
    auto host = std::make_unique<HostThread>(network.open(), raceSettings());
    Client client(network.open(), host->address(), clientSettings("Ann"));
    runFrames(client, 1);
    check(client.state() == ClientState::PLAYING && client.world().riders.size() == 5, "it rides");
    host->run([](Host& h) { h.world().request = RaceRequest{textId("base:short")}; });
    runFrames(client, 0.3);
    check(client.world().track == textId("base:short"), "changing the race from the main thread");
    host.reset();
    runFrames(client, 0.1);
    check(client.state() == ClientState::ENDED && client.endReason().key == END_HOST_LEFT, "stopping the host ends it");
}

void testHostThatFails() {
    std::printf("A host that can't start\n");
    HostSettings settings = raceSettings();
    settings.track = textId("base:nowhere");
    HostThread host(openUdp(0, false), settings);
    host.run([](Host&) { check(false, "a command without a host"); });
    for (int i = 0; i < 200 && host.status().state != HostState::ENDED; i++) {
        sleepSeconds(0.01);
    }
    check(host.status().state == HostState::ENDED && host.status().end_reason.key == END_NO_TRACK, "the status says why");
}

}  // namespace

int main(int count, char** arguments) {
    startTests(count, arguments);
    testStalledMainLoop();
    testInOneProgram();
    testHostThatFails();
    return finishTest("host_thread_test");
}
