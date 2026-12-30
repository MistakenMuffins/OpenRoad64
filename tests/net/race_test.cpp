// Do all players see the same race, on good networks and bad ones?
#include "session.hpp"

#include <cmath>
#include <format>

#include "../road_input.hpp"
#include "game/race/race_step.hpp"

namespace {

int countEvents(std::span<const RideEvent> events, RideEventKind kind, RiderId rider = {}) {
    return static_cast<int>(std::ranges::count_if(events, [&](const RideEvent& event) { return event.kind == kind && (!rider || event.rider == rider); }));
}

void printPlay(Session& session) {
    for (const auto& test_client : session.clients()) {
        const ClientStats& own = test_client->client->race().stats();
        std::printf("      own rider corrected %llu times, largest %.2f m; others %llu, %.2f m; %.2f steps again for each; round trip %.0f ms\n",
                    own.own_corrections, own.largest_own, own.other_corrections, own.largest_other,
                    static_cast<double>(own.steps_again) / static_cast<double>(own.steps_confirmed), test_client->client->link()->roundTrip() * 1000);
    }
    std::printf("      host: %llu inputs came too late\n", session.host().stats().inputs_missing);
}

void testRace(const char* title, BadNetworkSettings network, float most_missing) {
    std::printf("%s\n", title);
    Session session(raceSettings(), network);
    session.joinAll({"Ann", "Bob", "Cy"});
    session.race(60);
    printPlay(session);
    const auto inputs = static_cast<float>(session.host().step() * 3);
    check(static_cast<float>(session.host().stats().inputs_missing) < most_missing * inputs, "their input comes in time");
    check(countEvents(session.events(), RideEventKind::BIKES_TOUCH) + countEvents(session.events(), RideEventKind::RIDERS_TOUCH) > 10,
          std::format("the riders touched {} times", countEvents(session.events(), RideEventKind::BIKES_TOUCH)));
    session.checkAgreement();
}

// Everything that happens is told once to whoever sees it, also if it is a little different after a correction.
void testEvents() {
    std::printf("What happens is told once, 100 ms\n");
    Session session(raceSettings(), FAR_NETWORK);
    session.joinAll({"Ann", "Bob"});
    const std::size_t first = session.events().size();
    for (const auto& test_client : session.clients()) {
        test_client->events.clear();
    }
    session.race(70);
    session.idle(1);
    const std::span<const RideEvent> happened = std::span(session.events()).subspan(first);
    for (const auto& test_client : session.clients()) {
        const RiderId own = test_client->client->localRiders()[0];
        for (const RideEventKind kind : {RideEventKind::CRASH, RideEventKind::PUT_BACK}) {
            const int host = countEvents(happened, kind, own), seen = countEvents(test_client->events, kind, own);
            check(std::abs(host - seen) <= 1, std::format("the own rider's: {} on the host, {} here", host, seen));
            const int all = countEvents(happened, kind), all_seen = countEvents(test_client->events, kind);
            check(std::abs((all - host) - (all_seen - seen)) <= 1, std::format("the others': {} on the host, {} here", all - host, all_seen - seen));
        }
    }
}

// Whoever isn't heard of any more is ridden by the computer, the same way on all PCs, until they are back.
void testSilentPlayer() {
    std::printf("A player falls silent, 100 ms each way, 10%% lost\n");
    Session session(raceSettings(10), WORSE_NETWORK);
    session.joinAll({"Ann", "Bob", "Cy"});
    session.race(15);
    const RiderId bob = session.client(1).localRiders()[0];
    const auto rider = [&] { return *session.host().world().riders.find(bob); };
    session.clients()[1]->is_stalled = true;
    session.race(7);
    const Rider before = rider();
    session.race(6);
    const Rider after = rider();
    check(before.control == RiderControl::COMPUTER && after.cpu.is_ready, "the computer rides for them");
    const float metres = RR_vec3Distance(before.machine.body.pos, after.machine.body.pos);
    check(metres > 60, std::format("and gets on: {:.0f} m in 6 s", metres));
    session.clients()[1]->is_stalled = false;
    session.race(8);
    check(rider().control == RiderControl::PLAYER && !rider().cpu.is_ready, "then they ride again themselves");
    session.checkAgreement();
}

// The host loses time then, and its clients have ridden on: they have to come back to its clock.
void testStalledHost(const char* title, BadNetworkSettings network, float most_missing) {
    std::printf("The host's PC stalls, %s\n", title);
    for (const double seconds : {0.5, 1.0, 1.3, 1.6, 3.0}) {
        Session session(raceSettings(), network);
        session.joinAll({"Ann", "Bob"});
        session.race(5);
        session.stallHost(seconds, botInput);
        session.race(5);
        const std::uint64_t missing_before = session.host().stats().inputs_missing;
        const std::uint32_t step_before = session.host().step();
        session.race(10);
        const auto missing = static_cast<float>(session.host().stats().inputs_missing - missing_before);
        const auto inputs = static_cast<float>((session.host().step() - step_before) * 2);
        std::uint32_t most_ahead = 0;
        for (const auto& test_client : session.clients()) {
            most_ahead = std::max(most_ahead, test_client->client->race().step() - session.host().step());
        }
        check(missing < most_missing * inputs, std::format("after {} s their input comes again: {:.0f} of {:.0f} missing", seconds, missing, inputs));
        check(most_ahead * session.host().world().rules.stepSeconds() < 0.5f, std::format("and they are {} steps ahead", most_ahead));
        session.checkAgreement();
    }
}

// How far the clients' clocks get ahead of the host's, at worst, and how much of their input it misses.
struct ClockCheck {
    double most_ahead = 0;  // seconds
    float missing = 0;      // of all inputs
};
ClockCheck watchClocks(Session& session, double seconds) {
    ClockCheck result;
    const std::uint64_t missing_before = session.host().stats().inputs_missing;
    const std::uint32_t step_before = session.host().step();
    for (const double end = session.now() + seconds; session.now() < end;) {
        session.race(FRAME_SECONDS);
        for (const auto& test_client : session.clients()) {
            const auto ahead = static_cast<std::int32_t>(test_client->client->race().step() - session.host().step());
            result.most_ahead = std::max(result.most_ahead, ahead * static_cast<double>(session.host().world().rules.stepSeconds()));
        }
    }
    const auto inputs = static_cast<float>((session.host().step() - step_before) * session.clients().size());
    result.missing = static_cast<float>(session.host().stats().inputs_missing - missing_before) / inputs;
    return result;
}

// Up to the moment at which new input of the first client waits at the host to be read.
void waitForInput(Session& session) {
    const std::uint32_t before = session.client(0).race().step();
    while (session.client(0).race().step() == before) {
        session.race(FRAME_SECONDS);
    }
}

// The host's clock begins anew with a race. Input that waits just then must not tell the clients that they are late.
void testNewRaces() {
    std::printf("New races while input waits at the host\n");
    HostSettings settings = raceSettings();
    const RaceSetup race = settings.race;
    settings.race = {};  // no race yet
    Session session(std::move(settings), GOOD_NETWORK);
    for (const char* const name : {"Ann", "Bob"}) {
        JoinSettings joined;
        joined.names = {name};
        session.join(std::move(joined));
    }
    while (!session.client(0).race().hasWorld() || !session.client(1).race().hasWorld()) {
        session.idle(FRAME_SECONDS);
    }
    // First right after joining, when every sample counts for a clock. Then so often that it can't leave them all out.
    ClockCheck worst;
    for (int i = 0; i < 6; i++) {
        waitForInput(session);
        session.host().startRace(race);
        const ClockCheck clocks = watchClocks(session, i == 0 ? 3 : 0.3);
        worst.most_ahead = std::max(worst.most_ahead, clocks.most_ahead);
    }
    check(worst.most_ahead < 0.2, std::format("the clients are never more than {:.2f} s ahead", worst.most_ahead));
    const ClockCheck after = watchClocks(session, 5);
    check(after.missing < 0.01f, std::format("and {:.1f} % of their input is missing", after.missing * 100));
    session.checkAgreement();
}

// Host and clients count in steps, and those are of another length then.
void testOtherRates(const char* title, BadNetworkSettings network, float most_missing, double most_seconds) {
    std::printf("Other steps per second in the next race, %s\n", title);
    for (const auto& [before, after] : {std::pair{60, 17}, {17, 60}, {25, 60}, {60, 25}}) {
        HostSettings settings = raceSettings();
        settings.race.rules.steps_per_second = before;
        RaceSetup next = settings.race;
        next.rules.steps_per_second = after;
        Session session(std::move(settings), network);
        session.joinAll({"Ann", "Bob"});
        // The clients are as far ahead as they can get, in steps of the old length.
        session.stallHost(3, botInput);
        session.host().startRace(next);
        // From now on both hold a button: input from before the change has none.
        const double start = session.now();
        const auto hasHeard = [&] {
            return std::ranges::all_of(session.clients(), [&](const auto& test_client) {
                const Rider* const rider = session.host().world().riders.find(test_client->client->localRiders()[0]);
                return rider != nullptr && rider->buttons_before.has(RideButton::KICK);
            });
        };
        while (!hasHeard() && session.now() < start + 10) {
            session.run(FRAME_SECONDS, [](TestClient&, std::size_t) {
                RiderInput input;
                input.buttons.set(RideButton::KICK, true);
                return input;
            });
        }
        const double heard_after = session.now() - start;
        check(heard_after < most_seconds, std::format("{} to {}: the host hears what they press {:.2f} s after the change", before, after, heard_after));
        session.race(4);
        const ClockCheck clocks = watchClocks(session, 5);
        check(clocks.missing < most_missing && clocks.most_ahead < 0.5, std::format("then {:.1f} % of their input is missing, and they are {:.2f} s ahead", clocks.missing * 100, clocks.most_ahead));
        session.checkAgreement();
    }
}

// In the middle of a race, there and back.
void testSlowMotion(const char* title, BadNetworkSettings network, float most_missing) {
    std::printf("Slow motion, %s\n", title);
    Session session(raceSettings(), network);
    session.joinAll({"Ann", "Bob"});
    session.race(4);
    for (const float speed : {0.25f, 0.05f, 1.0f}) {
        session.host().world().time_speed = speed;
        session.race(5);
        const std::uint32_t before = session.host().step();
        const ClockCheck clocks = watchClocks(session, 8);
        const double wanted = 8.0 * session.host().world().rules.steps_per_second * static_cast<double>(speed);
        const double steps = session.host().step() - before;
        check(std::abs(steps - wanted) < 2 && session.client(1).world().time_speed == speed, std::format("at {} times the speed {} steps in 8 s", speed, steps));
        check(clocks.missing < most_missing, std::format("{:.1f} % of the clients' input is missing", clocks.missing * 100));
    }
    session.checkAgreement();
}

// The host has already answered input for far later when the steps get longer, and the new numbers begin below that.
void testRateAfterEarlyInput() {
    std::printf("Fewer steps per second while the clients ride far ahead, 100 ms each way, 10%% lost\n");
    HostSettings settings = raceSettings();
    settings.race.rules.steps_per_second = 60;
    RaceSetup next = settings.race;
    next.rules.steps_per_second = 17;
    Session session(std::move(settings), WORSE_NETWORK);
    session.joinAll({"Ann", "Bob"});
    session.stallHost(3, botInput);
    session.race(0.7);
    const std::uint32_t ahead = session.client(0).race().step() - session.host().step();
    session.host().startRace(next);
    session.race(2);
    const ClockCheck clocks = watchClocks(session, 3);
    check(ahead > 60 && clocks.missing < 0.1f, std::format("they were {} steps ahead, and 2 s later {:.1f} % of their input is missing", ahead, clocks.missing * 100));
    session.checkAgreement();
}

void testFinish() {
    std::printf("To the finish, 100 ms\n");
    auto plan = std::make_shared<ScriptPlan>();
    HostSettings settings = raceSettings(4, SHORT_TRACK);
    settings.make_scripts = makeTestScripts(plan);
    Session session(std::move(settings), FAR_NETWORK);
    session.joinAll({"Ann", "Bob", "Cy"});
    session.race(80);
    int finished = 0, same = 0;
    for (const auto [id, rider] : session.host().world().riders) {
        finished += rider.finish_step != 0;
        for (const auto& test_client : session.clients()) {
            const Rider* const seen = test_client->client->world().riders.find(id);
            same += seen != nullptr && seen->finish_step == rider.finish_step && seen->place == rider.place;
        }
    }
    const RacePhase phase = session.host().world().race.phase;
    check(finished == 7 && plan->finishes == 7 && same == 21, std::format("{} finished, the scripts heard of {}, and all see the same results", finished, plan->finishes));
    check(phase == RacePhase::OVER && session.client(0).world().race.phase == RacePhase::OVER, "the race is over for all");
    session.checkAgreement();
}

// Two bikes that keep leaning on each other: the hardest case for prediction.
void testContact(double one_way_ms) {
    std::printf("Two bikes leaning on each other, %.0f ms there and back\n", one_way_ms * 2);
    Session session(raceSettings(0), {one_way_ms, 5, 0.02f});
    session.joinAll({"Ann", "Bob"});
    session.run(45, [&](TestClient& test_client, std::size_t player) {
        RiderInput input = botInput(test_client, player);
        const World& world = test_client.client->world();
        const Rider* const own = test_client.rider();
        if (own == nullptr || own->machine.tumbling || !own->is_active) {
            return input;
        }
        for (const auto [id, other] : world.riders) {
            if (!(id == own->machine.racer) && std::fabs(other.machine.body.pos.y - own->machine.body.pos.y) < 6) {
                const float beside = other.machine.body.pos.x - own->machine.body.pos.x;
                input.steer = static_cast<std::int8_t>(beside > 0 ? 70 : -70);
            }
        }
        return input;
    });
    printPlay(session);
    check(countEvents(session.events(), RideEventKind::BIKES_TOUCH) + countEvents(session.events(), RideEventKind::RIDERS_TOUCH) > 10,
          std::format("they touched {} times", countEvents(session.events(), RideEventKind::BIKES_TOUCH) + countEvents(session.events(), RideEventKind::RIDERS_TOUCH)));
    session.checkAgreement();
}

// Players at one PC share a connection, here three and two of them.
void testLocalPlayers() {
    std::printf("Five players on two connections, 100 ms\n");
    Session session(raceSettings(), FAR_NETWORK);
    for (const auto& names : {std::vector<std::string>{"Ann", "Bob", "Cy"}, {"Dee", "Eve"}}) {
        JoinSettings settings;
        settings.names = names;
        settings.network = FAR_NETWORK;
        session.join(std::move(settings));
    }
    session.idle(3);
    session.race(40);
    printPlay(session);
    check(session.host().players().size() == 5 && session.host().traffic().size() == 2, "five players, two connections");
    const auto knowsDee = [&](const Client& client) { return client.players().size() == 5 && std::ranges::count(client.players(), "Dee", &LobbyPlayer::name) == 1; };
    check(knowsDee(session.client(0)) && knowsDee(session.client(1)), "everyone knows who is there");
    session.checkAgreement();
}

// Host and players in one program, without sockets.
void testMemoryNetwork() {
    std::printf("Host and four players in one program\n");
    MemoryNetwork network;
    EndReason why;
    const HostSettings host_settings = raceSettings();
    auto host = Host::start(network.open(), host_settings, why);
    Client client(network.open(), host->address(), clientSettings({"Ann", "Bob", "Cy", "Dee"}, host_settings));
    double now = 0;
    const auto run = [&](double seconds, bool is_client_there) {
        for (const double end = now + seconds; now < end; now += FRAME_SECONDS) {
            host->update(now);
            if (is_client_there) {
                std::vector<RiderInput> inputs(4);
                for (std::size_t i = 0; i < inputs.size(); i++) {
                    if (const Rider* const rider = client.world().riders.find(client.localRiders()[i])) {
                        inputs[i] = roadInput(client.world(), *rider, static_cast<float>(i) * 0.5f);
                    }
                }
                client.update(now, inputs);
            }
        }
    };
    const auto second_speed = [&] {
        std::vector<float> speeds;
        for (const RiderId id : client.localRiders()) {
            const Rider* const rider = client.world().riders.find(id);
            speeds.push_back(rider != nullptr ? rider->machine.body.speed : 0);
        }
        std::ranges::sort(speeds);
        return speeds[2];  // somebody may just have crashed
    };
    run(20, true);
    check(client.state() == ClientState::PLAYING && second_speed() > 15, std::format("they ride, two of them at {:.0f} m/s and more", second_speed()));
    check(client.race().step() - client.race().confirmedStep() <= 2, "and see what the host has done one or two steps before");
    const std::vector<RiderId> riders = client.localRiders();
    const auto ridden = [&] {
        float metres = 0;
        for (const auto [id, rider] : client.world().riders) {
            metres += rider.player != 0 ? rider.machine.odometer : 0;
        }
        return metres;
    };
    run(60, false);  // nobody reads what the host sends
    run(1, true);
    const float before = ridden();
    run(10, true);
    check(client.state() == ClientState::PLAYING && client.localRiders() == riders && ridden() > before + 40,
          std::format("after a minute without the main loop they ride on: {:.0f} m in 10 s", ridden() - before));
}

// Whatever a player holds arrives as it was.
void testInputs() {
    std::printf("Inputs\n");
    Random random{.seed = 11};
    const auto any = [&] { return static_cast<std::uint8_t>(RR_randI(random, 256)); };
    const auto anyInputs = [&](std::size_t count) {
        std::vector<RiderInput> inputs(count);
        for (RiderInput& input : inputs) {
            input = {static_cast<std::int8_t>(any()), static_cast<std::int8_t>(any()), any(), RideButtons::fromBits(any())};
        }
        return inputs;
    };
    int different = 0;
    for (int i = 0; i < 5000; i++) {
        const InputPacket packet = {RR_randNext(random), RR_randNext(random), {anyInputs(3), anyInputs(3)}};
        const ByteWriter writer = writeInputPacket(packet);
        ByteReader reader(writer.bytes());
        reader.readU8();
        const std::optional<InputPacket> read = readInputPacket(reader, 3);
        different += !read || read->steps != packet.steps || read->newest_step != packet.newest_step || read->confirmed != packet.confirmed;

        std::vector<RiderInput> before = anyInputs(static_cast<std::size_t>(RR_randI(random, 30)));
        StepNews news = {static_cast<std::uint32_t>(i), {}, before};
        news.inputs.resize(before.size() + 3);
        news.inputs[before.size() / 2].steer = 5;
        if (i % 2 == 0) {
            news.checksum = RR_randNext(random);
        }
        const std::optional<StepNews> told = readStep(packStep(news, before), before);
        const auto same_input = [&] {
            for (std::size_t slot = 0; slot < news.inputs.size(); slot++) {
                if (!(news.inputs[slot] == (slot < told->inputs.size() ? told->inputs[slot] : RiderInput{}))) {
                    return false;
                }
            }
            return true;
        };
        different += !told || told->changes != news.changes || told->checksum != news.checksum || !same_input();
    }
    check(different == 0, "all inputs arrive as they were");
}

void testSizes() {
    std::printf("Sizes\n");
    for (const auto& [riders, most] : {std::pair{10, 12000.0}, {196, 20000.0}}) {
        Session session(raceSettings(riders), GOOD_NETWORK);
        session.joinAll({"Ann", "Bob", "Cy", "Dee"});
        const auto before = session.host().traffic()[0].bytes;
        const auto up_before = session.client(0).link()->sent().bytes;
        session.race(10);
        const double down = static_cast<double>(session.host().traffic()[0].bytes - before) / 10;
        const double up = static_cast<double>(session.client(0).link()->sent().bytes - up_before) / 10;
        check(down < most && up < 8000, std::format("{} riders: {:.1f} kB/s to a client, {:.1f} kB/s from it", riders + 4, down / 1000, up / 1000));
        session.checkAgreement();
    }
}

}  // namespace

int main(int count, char** arguments) {
    startTests(count, arguments);
    testRace("Race, no lag", GOOD_NETWORK, 0.01f);
    testRace("Race, 50 ms each way +-10 ms, 5% lost", FAR_NETWORK, 0.03f);
    testRace("Race, 100 ms each way +-30 ms, 10% lost, 5% twice, 5% out of order", WORSE_NETWORK, 0.06f);
    testEvents();
    testSilentPlayer();
    testStalledHost("no lag", GOOD_NETWORK, 0.01f);
    testStalledHost("100 ms each way, 10% lost", WORSE_NETWORK, 0.06f);
    testNewRaces();
    testSlowMotion("no lag", GOOD_NETWORK, 0.02f);
    testSlowMotion("100 ms each way, 10% lost", WORSE_NETWORK, 0.06f);
    testOtherRates("no lag", GOOD_NETWORK, 0.01f, 0.3);
    testOtherRates("100 ms each way, 10% lost", WORSE_NETWORK, 0.06f, 2.5);  // the news of the change get lost too: mostly 0.5 to 1 s, and rarely twice in a row
    testRateAfterEarlyInput();
    testFinish();
    testContact(25);
    testContact(50);
    testLocalPlayers();
    testMemoryNetwork();
    testInputs();
    testSizes();
    return finishTest("race_test");
}
