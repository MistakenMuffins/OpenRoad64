// Do all players see the same race, on good networks and bad ones?
#include "session.hpp"

#include <cmath>

#include "game/stand_in_ride.hpp"

namespace {

void printPlay(Session& session) {
    const HostStats& stats = session.host().stats();
    std::uint64_t touched = 0;
    for (const auto& test_client : session.clients()) {
        const ClientStats& own = test_client->client->race().stats();
        touched += own.attacks_touched;
        std::printf("      corrections over 5 cm: %llu, mean %.2f m, largest %.2f m; round trip %.0f ms\n", own.corrections,
                    own.corrections != 0 ? own.total_correction / static_cast<double>(own.corrections) : 0.0,
                    own.largest_correction, test_client->client->link()->roundTrip() * 1000);
    }
    std::printf("      attacks: %llu, touched somebody on the attacker's screen: %llu, landed: %llu, traded: %llu, "
                "refused: %llu; late inputs %llu\n",
                stats.attacks, touched, stats.attacks_landed, stats.attacks_traded, stats.attacks_refused,
                stats.inputs_missing);
    std::printf("      others shown %.2f m from where the host had them at the same step; roughness %.3f m\n",
                session.meanShownError(), session.roughness());
}

void testRace(const char* title, BadNetworkSettings network, double most_shown_error, double least_landed) {
    std::printf("%s\n", title);
    Session session(raceSettings(), network);
    session.joinAll({"Ann", "Bob", "Cy"});
    session.race(60);
    printPlay(session);
    const HostStats& stats = session.host().stats();
    std::uint64_t touched = 0;
    for (const auto& test_client : session.clients()) {
        touched += test_client->client->race().stats().attacks_touched;
    }
    check(stats.attacks_landed >= 10, "players landed at least 10 attacks");
    check(static_cast<double>(stats.attacks_landed) >= least_landed * static_cast<double>(touched),
          "attacks that touched on the attacker's screen count");
    check(session.meanShownError() < most_shown_error, "others are shown where they are now, not in the past");
    session.stop();
    session.checkAgreement();
}

void testFinish() {
    std::printf("To the finish, 100 ms\n");
    auto plan = std::make_shared<ScriptPlan>();
    HostSettings settings = raceSettings(4, "base:short");
    settings.make_scripts = makeTestScripts(plan);
    Session session(std::move(settings), FAR_NETWORK);
    session.joinAll({"Ann", "Bob", "Cy"});
    session.race(35);
    session.stop();
    bool all_finished = true;
    for (auto [id, rider] : session.host().world().riders) {
        all_finished &= rider.finish_step != 0;
    }
    check(all_finished && plan->finishes == 7, "everyone finished, and the scripts heard of each once");
    check(plan->hits == static_cast<int>(session.hits().size()), "the scripts heard of every hit");
    session.checkAgreement();
}

// Two bikes that keep leaning on each other: the hardest case for prediction.
void testContact() {
    std::printf("Two bikes leaning on each other, 100 ms\n");
    Session session(raceSettings(0), FAR_NETWORK);
    session.joinAll({"Ann", "Bob"});
    std::map<TestClient*, bool> pushes;
    int frames = 0, touching = 0;
    session.run(30, [&](TestClient& test_client, std::size_t player) {
        RiderInput input = botInput(test_client, player);
        input.attack = false;
        if (RR_rand01(test_client.random) < 0.01f) {  // changes its mind every 0.7 s or so
            pushes[&test_client] = !pushes[&test_client];
        }
        const Client& client = *test_client.client;
        const float own_x = client.world().riders.find(client.localRiders()[0])->motion.position.x;
        for (const ShownRider& other : client.race().judgedRiders()) {
            const int side = other.motion.position.x > own_x ? 1 : -1;
            input.steer = static_cast<std::int8_t>(side * (pushes[&test_client] ? 100 : 20));
        }
        const World& world = session.host().world();
        const Vec3f& first = world.riders.find(world.riders.idAt(0))->motion.position;
        const Vec3f& second = world.riders.find(world.riders.idAt(1))->motion.position;
        frames++;
        touching += std::abs(first.x - second.x) < BIKE_WIDTH + 0.02f && std::abs(first.y - second.y) < BIKE_LENGTH;
        return input;
    });
    printPlay(session);
    check(touching * 2 > frames, std::format("they touched {}% of the time", touching * 100 / frames));
    session.stop();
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
    int among_locals = 0;
    for (const Hit& hit : session.hits()) {
        const auto riders = session.client(0).localRiders();
        const auto isLocal = [&](RiderId id) { return std::find(riders.begin(), riders.end(), id) != riders.end(); };
        among_locals += isLocal(hit.attacker) && isLocal(hit.victim);
    }
    std::uint64_t touched = 0;
    for (const auto& test_client : session.clients()) {
        touched += test_client->client->race().stats().attacks_touched;
    }
    check(session.host().stats().attacks_landed * 10 >= touched * 9, "their attacks count too");
    check(among_locals > 0, std::format("players at one PC can hit each other: {} times", among_locals));
    session.stop();
    session.checkAgreement();
}

// Host and players in one program, without sockets.
void testMemoryNetwork() {
    std::printf("Host and four players in one program\n");
    MemoryNetwork network;
    EndReason why;
    auto host = Host::start(network.open(), raceSettings(), why);
    ClientSettings settings;
    settings.players = {{"Ann", {}}, {"Bob", {}}, {"Cy", {}}, {"Dee", {}}};
    settings.mods = {baseMod()};
    settings.make_scripts = makeTestScripts();
    Client client(network.open(), host->address(), settings);
    const std::vector<RiderInput> inputs(4, {0, 127, false, {}});
    for (double now = 0; now < 10; now += FRAME_SECONDS) {
        host->update(now);
        client.update(now, inputs);
    }
    float slowest = 1000;
    for (const RiderId id : client.localRiders()) {
        const Rider* rider = client.world().riders.find(id);
        slowest = std::min(slowest, rider != nullptr ? rider->motion.speed : 0);
    }
    check(client.state() == ClientState::PLAYING && slowest > 40, "all four ride");
    check(client.race().lookBack() < 6, std::format("news of others is {:.1f} steps old", client.race().lookBack()));

    const std::vector<RiderId> riders = client.localRiders();
    double now = 10;
    for (; now < 70; now += FRAME_SECONDS) {
        host->update(now);  // nobody reads what it sends
    }
    for (; now < 73; now += FRAME_SECONDS) {
        host->update(now);
        client.update(now, inputs);
    }
    const Rider* first = client.world().riders.find(riders[0]);
    check(client.state() == ClientState::PLAYING && client.localRiders() == riders && first != nullptr &&
              first->control == RiderControl::PLAYER && first->motion.speed > 40,
          "after a minute without the main loop they ride on");
}

// Whatever a player holds arrives as it was, and whatever a stranger sends is a possible input.
void testInputs() {
    std::printf("Inputs\n");
    Random random{.seed = 11};
    const auto any = [&] { return static_cast<std::uint8_t>(RR_randI(random, 256)); };
    int different = 0;
    int wrong_size = 0;
    for (int i = 0; i < 20000; i++) {
        SeenInput seen;
        seen.input.steer = static_cast<std::int8_t>(any());
        seen.input.pitch = static_cast<std::int8_t>(any());
        seen.input.drive = static_cast<std::int8_t>(any());
        seen.input.throttle = any();
        seen.input.buttons = RideButtons::fromBits(any());
        seen.input.attack = RR_randI(random, 2) == 1;
        if (seen.input.attack) {
            seen.input.target = {static_cast<std::uint32_t>(RR_randI(random, 8)), 1};
            seen.looked_back = static_cast<float>(RR_randI(random, static_cast<int>(MAX_REWIND * VIEW_UNITS))) / VIEW_UNITS;
        }
        ByteWriter writer;
        writeInput(writer, seen);
        wrong_size += !seen.input.attack && writer.size() != 5;
        ByteReader reader(writer.bytes());
        const SeenInput read = readInput(reader);
        different += !reader.isOk() || !(read.input == seen.input) || read.looked_back != seen.looked_back;
    }
    check(different == 0, "20000 inputs arrive as they were");
    check(wrong_size == 0, "one without an attack takes 5 bytes");
}

void testSizes() {
    std::printf("Sizes\n");
    for (const auto& [riders, most] : {std::pair{10, 12000.0}, {196, 90000.0}}) {
        Session session(raceSettings(riders), GOOD_NETWORK);
        session.joinAll({"Ann", "Bob", "Cy", "Dee"});
        const auto before = session.host().traffic()[0].bytes;
        const auto up_before = session.client(0).link()->sent().bytes;
        session.race(10);
        const double down = static_cast<double>(session.host().traffic()[0].bytes - before) / 10;
        const double up = static_cast<double>(session.client(0).link()->sent().bytes - up_before) / 10;
        check(down < most && up < 8000,
              std::format("{} riders: {:.1f} kB/s to a client, {:.1f} kB/s from it", riders + 4, down / 1000, up / 1000));
        if (riders > 100) {
            session.stop();
            session.checkAgreement();
        }
    }
}

}  // namespace

int main(int count, char** arguments) {
    startTests(count, arguments);
    testRace("Race, no lag", GOOD_NETWORK, 0.5, 0.95);
    testRace("Race, 100 ms each way +-20 ms, 5% loss", {100, 20, 0.05f}, 1.0, 0.9);
    testRace("Race, 200 ms each way +-60 ms, 15% loss, 5% twice, 5% out of order", WORSE_NETWORK, 2.5, 0.7);
    testFinish();
    testContact();
    testLocalPlayers();
    testMemoryNetwork();
    testInputs();
    testSizes();
    return finishTest("race_test");
}
