// Coming, going, mods, and everything besides movement that all players must agree on.
#include "session.hpp"

#include <cmath>
#include <filesystem>
#include <limits>

namespace {

// One for each run, or two at the same time would find each other's mods.
const std::string TEST_FOLDER = "net_test_mods_" + std::to_string(GetCurrentProcessId());

std::string folder(const std::string& name) {
    return TEST_FOLDER + "/" + name;
}

bool hasEnded(const Client& client, const char* key) {
    return client.state() == ClientState::ENDED && client.endReason().key == key;
}

void testMods() {
    std::printf("Mods\n");
    const Mod fists = testMod("fast_fists", 2, "bike fast_fists:racer 60 20");
    const Mod old_fists = testMod("fast_fists", 1, "bike fast_fists:racer 20 20");
    const Mod longer = testMod("longer", 1, "track longer:track 9000\n" + filler(200000));
    const Mod visual = testMod("pretty", 1, "track pretty:track 1", ModKind::VISUAL);
    HostSettings settings = raceSettings(2, "longer:track");
    settings.mods = {baseMod(), longer, visual, fists};
    Session session(settings, FAR_NETWORK);
    const auto joinWith = [&](const std::string& name, std::vector<Mod> mods) -> Client& {
        JoinSettings join;
        join.names = {name};
        join.mods = std::move(mods);
        join.sent_mods_folder = folder(name);
        join.network = FAR_NETWORK;
        return *session.join(join).client;
    };
    Client& ann = joinWith("ann", {baseMod(), longer});
    Client& bob = joinWith("bob", {baseMod(), old_fists});
    Client& cy = joinWith("cy", {});
    Client& dee = joinWith("dee", {});
    session.idle(3);
    check(ann.state() == ClientState::ASKING_FOR_MODS && ann.missingMods() == std::vector{fists.info},
          "who lacks one gameplay mod is asked about it");
    check(bob.missingMods().size() == 2, "another version of a mod counts as missing");
    check(cy.missingMods().size() == 3, "a visual mod of the host is nobody's business");
    check(!std::filesystem::exists(folder("cy")), "nothing is fetched before the player says yes");
    ann.answerMods(true);
    bob.answerMods(true);
    cy.answerMods(true);
    dee.answerMods(false);
    session.idle(15);
    check(ann.state() == ClientState::PLAYING && bob.state() == ClientState::PLAYING && cy.state() == ClientState::PLAYING,
          "after yes: fetched, checked, riding");
    check(hasEnded(dee, END_MODS_REFUSED), "after no: not in the race");
    check(bob.world().content.bikes.find(textId("fast_fists:racer"))->top_speed == 60, "the host's version counts");
    check(findSentMod(folder("cy"), longer.info.hash) && findSentMod(folder("cy"), fists.info.hash), "they are saved");
    session.clients().pop_back();
    session.race(15);
    session.stop();
    session.checkAgreement();
    Client& eve = joinWith("cy", {});
    session.idle(3);
    check(eve.state() == ClientState::PLAYING, "next time nothing is asked");
    session.clients().pop_back();

    Client& fay = joinWith("fay", {baseMod(), longer});
    session.clients().back()->network->setTamper([](Bytes& packet) {
        const std::string wanted = "fast_fists:racer 60";
        const auto found = std::search(packet.begin(), packet.end(), wanted.begin(), wanted.end());
        if (found != packet.end()) {
            found[static_cast<std::ptrdiff_t>(wanted.size()) - 1] = '9';
        }
    });
    session.idle(3);
    fay.answerMods(true);
    session.idle(3);
    check(hasEnded(fay, END_BAD_MOD) && !findSentMod(folder("fay"), fists.info.hash), "a mod that was changed on the way is refused");
}

void testScriptErrors() {
    std::printf("Scripts that don't load\n");
    HostSettings settings = raceSettings();
    settings.mods.push_back(testMod("bad_mod", 1, "broken x"));
    EndReason why;
    check(!Host::start(openUdp(0, false), settings, why) && why.key == END_MOD_FAILED && why.detail.starts_with("bad_mod"),
          "the host doesn't start, and says which mod");
    settings = raceSettings();
    settings.track = textId("base:nowhere");
    check(!Host::start(openUdp(0, false), settings, why) && why.key == END_NO_TRACK, "nor without its track");
    settings = raceSettings();
    settings.mods.push_back(settings.mods[0]);
    check(!Host::start(openUdp(0, false), settings, why) && why.key == END_MODS_DONT_FIT, "nor with mods that don't fit");

    class BrokenScripts : public RaceScripts {
        bool load(const std::vector<Mod>&, World&, std::string& error) override {
            error = "base: main.lua:3: broken";
            return false;
        }
        void onRaceStart(World&) override {}
        void onStep(World&) override {}
        void onHit(World&, RiderId, RiderId) override {}
        void onFinish(World&, RiderId) override {}
    };
    Session session(raceSettings(), GOOD_NETWORK);
    JoinSettings join;
    join.make_scripts = [] { return std::make_unique<BrokenScripts>(); };
    const Client& client = *session.join(join).client;
    session.idle(2);
    check(hasEnded(client, END_MOD_FAILED) && client.endReason().detail == "base: main.lua:3: broken",
          "a client leaves and says why");
    check(session.host().players().empty(), "and the host has forgotten it");
}

// With the real Lua, whatever else the scripts can do.
void testLua() {
    std::printf("With Lua\n");
    Mod mod = testMod("base", 1, "");
    mod.files["main.lua"] = "content.addBike('base:racer', { name_key = 'bike' })\n"
                            "content.addTrack('base:long', { name_key = 'track' })\n";
    mod = unpackMod(packMod(mod)).value();
    HostSettings settings = raceSettings();
    settings.mods = {mod};
    settings.make_scripts = makeLuaScripts;
    Session session(settings, FAR_NETWORK);
    JoinSettings join;
    join.mods = {};
    join.make_scripts = makeLuaScripts;
    join.sent_mods_folder = folder("lua");
    Client& client = *session.join(join).client;
    session.idle(2);
    client.answerMods(true);
    session.idle(3);
    session.race(10);
    session.stop();
    session.checkAgreement();
}

// The way out of the host's house is narrow, and somebody fetches a big mod through it.
void testBigMod() {
    std::printf("A big mod is sent during a race\n");
    HostSettings settings = raceSettings();
    const Mod big = testMod("big", 1, filler(6 * 1024 * 1024));
    settings.mods.push_back(big);
    settings.mod_bytes_per_second = 1000000;
    BadNetworkSettings narrow = {30, 5, 0.01f};
    narrow.bytes_per_second = 1500000;
    Session session(settings, narrow);
    for (const char* name : {"Ann", "Bob"}) {
        JoinSettings join;
        join.names = {name};
        join.mods.push_back(big);
        join.network = {30, 5, 0.01f};
        session.join(std::move(join));
    }
    session.idle(3);
    session.race(10);
    const HostStats before = session.host().stats();
    const double round_trip_before = session.client(0).link()->roundTrip();
    const std::uint64_t snapshots_before = session.client(0).race().stats().snapshots;

    JoinSettings join;
    join.names = {"Cy"};
    join.sent_mods_folder = folder("big");
    join.network = {30, 5, 0.01f};
    Client& cy = *session.join(std::move(join)).client;
    session.race(1);
    cy.answerMods(true);
    double seconds = 0, worst_round_trip = 0;
    double half_way = 0;
    while (cy.state() == ClientState::GETTING_MODS && seconds < 60) {
        session.race(0.1);
        seconds += 0.1;
        worst_round_trip = std::max(worst_round_trip, session.client(0).link()->roundTrip());
        half_way = half_way == 0 && cy.modProgress().received > cy.modProgress().total / 2 ? seconds : half_way;
    }
    const double snapshots = static_cast<double>(session.client(0).race().stats().snapshots - snapshots_before);
    const std::uint64_t late = session.host().stats().inputs_missing - before.inputs_missing;
    const TrafficCount traffic = session.host().traffic()[2];
    std::printf("      sent %.2f MB in all, %.2f of it again\n", static_cast<double>(traffic.bytes) / 1e6,
                static_cast<double>(traffic.resent_bytes) / 1e6);
    check(cy.state() == ClientState::PLAYING, std::format("6 MB came in {:.1f} s, half of it after {:.1f}", seconds, half_way));
    check(seconds > 5.5, "not faster than the budget of 1 MB/s");
    check(worst_round_trip < round_trip_before + 0.03,
          std::format("the others' round trip went from {:.0f} to at most {:.0f} ms", round_trip_before * 1000, worst_round_trip * 1000));
    check(snapshots > (seconds + 1) * 30 * 0.95, "they got their snapshots");
    check(static_cast<double>(late) < (seconds + 1) * 120 * 0.05, std::format("and few of their inputs came late: {}", late));
    session.race(5);
    session.stop();
    session.checkAgreement();
}

void testRejoin() {
    std::printf("Leaving and coming back\n");
    Session session(raceSettings(), FAR_NETWORK);
    session.joinAll({"Ann", "Bob", "Cy"});
    session.race(10);
    const RiderId bobs_rider = session.client(1).localRiders()[0];
    const auto riders = [&]() -> SlotList<Rider>& { return session.host().world().riders; };
    session.clients()[1]->network->setCut(true);
    session.race(8);
    check(hasEnded(session.client(1), END_NO_ANSWER), "a cut-off client notices");
    check(riders().find(bobs_rider) != nullptr && riders().find(bobs_rider)->control == RiderControl::COMPUTER,
          "the computer rides for it");
    JoinSettings again;
    again.names = {"Bob"};
    again.rejoin_key = session.client(1).rejoinKey();
    again.network = FAR_NETWORK;
    const Client& bob = *session.join(again).client;
    session.clients().erase(session.clients().begin() + 1);
    session.race(10);
    check(bob.state() == ClientState::PLAYING && bob.localRiders()[0] == bobs_rider &&
              riders().find(bobs_rider)->control == RiderControl::PLAYER,
          "coming back gives the same rider");

    const RiderId cys_rider = session.client(1).localRiders()[0];
    session.client(1).leave();
    session.race(1);
    session.clients().erase(session.clients().begin() + 1);
    check(riders().find(cys_rider) == nullptr, "leaving on purpose removes the rider");
    session.joinAll({"Cy"});
    const RiderId new_rider = session.clients().back()->client->localRiders()[0];
    check(new_rider.index == cys_rider.index && new_rider.generation != cys_rider.generation,
          "a new rider in the same place has a new ID");

    session.clients()[1]->network->setCut(true);
    session.race(40);
    check(riders().find(bobs_rider) == nullptr && session.host().players().size() == 2, "after half a minute it is given up");
    session.clients().erase(session.clients().begin() + 1);
    session.stop();
    session.checkAgreement();
}

// A player's window is dragged for longer than the timeout: the program is still there.
void testStalledClient() {
    std::printf("A client that stands still for 8 s\n");
    Session session(raceSettings(), FAR_NETWORK);
    session.joinAll({"Ann", "Bob"});
    session.race(5);
    TestClient& bob = *session.clients()[1];
    const RiderId rider = bob.client->localRiders()[0];
    bob.is_stalled = true;
    const std::uint64_t snapshots = session.client(0).race().stats().snapshots;
    session.race(8);
    check(session.client(0).race().stats().snapshots > snapshots + 200, "the others race on");
    check(session.host().world().riders.find(rider)->control == RiderControl::COMPUTER, "the computer rides meanwhile");
    session.host().world().shared_values[textId("test:missed")] = true;
    session.host().world().sky.weather = Weather::SNOW;
    session.race(1);
    bob.is_stalled = false;
    session.race(3);
    check(bob.client->state() == ClientState::PLAYING && bob.client->localRiders()[0] == rider &&
              session.host().world().riders.find(rider)->control == RiderControl::PLAYER,
          "then it goes on with the same rider");
    // The bots may brake to wait for each other, so full throttle shows whether input arrives.
    session.run(5, [](TestClient&, std::size_t) { return RiderInput{0, 127, false, {}}; });
    const float host_speed = session.host().world().riders.find(rider)->motion.speed;
    const float own_speed = bob.client->world().riders.find(rider)->motion.speed;
    check(host_speed > 40 && std::abs(host_speed - own_speed) < 3,
          std::format("and rides: {:.1f} m/s on the host, {:.1f} on its own screen", host_speed, own_speed));
    // It missed hits, so its list has a hole. Compare from here on.
    bob.hits.clear();
    bob.first_hit = session.hits().size();
    session.race(10);
    session.stop();
    session.checkAgreement();
}

void changeEverything(World& world, const TextId& bike) {
    world.sky = {Weather::RAIN, -12.5f};
    world.shared_values[textId("test:flag")] = true;
    world.shared_values[textId("test:number")] = 0.1;
    world.shared_values[textId("test:endless")] = std::numeric_limits<double>::infinity();
    world.shared_values[textId("test:text")] = std::string("Gr\xC3\xBC\xC3\x9F" "e");
    world.shared_values[textId("test:long_text")] = filler(15000);
    world.shared_values[textId("test:gone")] = 1.0;
    for (auto [id, rider] : world.riders) {
        setHealth(rider, 7.3f + static_cast<float>(id.index));
        rider.score = 1000000 + id.index;
        rider.bike = bike;
        rider.name += "!";
    }
}

void testSharedState() {
    std::printf("Sky, shared values, health and more\n");
    auto plan = std::make_shared<ScriptPlan>();
    HostSettings settings = raceSettings();
    settings.make_scripts = makeTestScripts(plan);
    Session session(settings, FAR_NETWORK);
    World& world = session.host().world();
    session.joinAll({"Ann", "Bob"});
    session.race(5);
    changeEverything(world, textId("base:racer"));
    const RiderId added = addRider(world, "From a script", textId("base:racer"), RiderControl::COMPUTER);
    session.race(2);
    world.shared_values.erase(textId("test:gone"));
    world.shared_values[textId("test:number")] = std::string("now a text");
    const World& seen = session.client(1).world();
    check(seen.sky == world.sky && seen.riders.find(added) != nullptr, "changes from outside arrive during the race");
    session.race(1);
    check(!seen.shared_values.contains(textId("test:gone")) && seen.shared_values.size() == 5, "a value that is gone is gone for all");
    session.joinAll({"Cy"});  // in the middle, after all of it
    check(session.client(2).world().shared_values == world.shared_values && session.client(2).world().sky == world.sky &&
              session.client(2).world().riders.find(added)->name == "From a script",
          "who joins in the middle gets it all");
    const Rider& cy = *world.riders.find(session.client(2).localRiders()[0]);
    check(cy.motion.position.y > 30, std::format("and starts beside the last of them, {:.0f} m along", cy.motion.position.y));

    // Something else every step, and things that no player's PC would accept.
    plan->on_step = [&](World& changed) {
        changed.sky.sun_height += 0.01f;
        changed.shared_values[textId("test:steps")] = static_cast<double>(changed.step);
        addDamage(*changed.riders.find(added), -0.01f);
    };
    const std::uint64_t bytes = session.host().traffic()[0].bytes;
    session.race(10);
    const double rate = static_cast<double>(session.host().traffic()[0].bytes - bytes) / 10;
    check(rate < 12000, std::format("changing things every step costs little: {:.1f} kB/s in all", rate / 1000));
    plan->on_step = nullptr;
    Rider& odd = *world.riders.find(added);
    odd.motion.speed = std::numeric_limits<float>::quiet_NaN();
    odd.health = std::numeric_limits<float>::infinity();
    odd.bike = textId("base:nothing");
    odd.name = "Evil\n\x1B[2J" + std::string(500, 'x');
    world.sky.sun_height = std::numeric_limits<float>::quiet_NaN();
    session.race(3);
    check(std::isfinite(world.riders.find(added)->motion.position.y) && std::isfinite(world.sky.sun_height),
          "nonsense from a script is put right");
    world.riders.remove(added);
    world.riders.find(session.client(0).localRiders()[0])->control = RiderControl::COMPUTER;
    session.race(5);
    const Rider& ann = *world.riders.find(session.client(0).localRiders()[0]);
    check(ann.motion.speed > 10 && session.client(0).world().riders.find(added) == nullptr,
          "a script removes a rider, and gives a player's to the computer");
    session.stop();
    session.checkAgreement();
}

void testRaceChange() {
    std::printf("Changing and leaving the race\n");
    auto plan = std::make_shared<ScriptPlan>();
    HostSettings settings = raceSettings();
    settings.make_scripts = makeTestScripts(plan);
    Session session(settings, FAR_NETWORK);
    World& world = session.host().world();
    session.joinAll({"Ann", "Bob", "Cy"});
    session.race(10);
    std::vector<RiderId> old_riders;
    for (auto [id, rider] : world.riders) {
        old_riders.push_back(id);
    }
    const auto anyOldRider = [&](const World& in) {
        return std::any_of(old_riders.begin(), old_riders.end(), [&](RiderId id) { return in.riders.find(id) != nullptr; });
    };
    world.request = RaceRequest{textId("base:nowhere")};
    session.race(1);
    check(world.is_running && anyOldRider(world), "a race on an unknown track isn't begun");

    world.request = RaceRequest{textId("base:short")};
    session.race(3);
    check(plan->race_starts == 2 && world.track == textId("base:short") && world.riders.size() == 7, "the race changes");
    bool all_dead = !anyOldRider(world), all_there = true;
    for (const auto& test_client : session.clients()) {
        const Client& client = *test_client->client;
        all_dead &= !anyOldRider(client.world());
        all_there &= client.world().track == world.track && client.world().riders.size() == 7 &&
                     world.riders.find(client.localRiders()[0]) != nullptr &&
                     client.world().riders.find(client.localRiders()[0])->motion.speed > 10;
    }
    check(all_there, "every client is in the new race and rides");
    check(all_dead, "IDs of riders of the old race find nobody, anywhere");
    session.race(35);
    check(plan->finishes == 7, "the new race can be finished");

    world.request = RaceRequest{};
    session.idle(2);
    bool all_out = !world.is_running;
    for (const auto& test_client : session.clients()) {
        const Client& client = *test_client->client;
        all_out &= client.state() == ClientState::PLAYING && !client.world().is_running && client.world().riders.empty() &&
                   client.shownRiders().empty();
    }
    check(all_out, "leaving the race ends it for everyone, who stay connected");
    session.joinAll({"Dee"});
    check(session.client(3).state() == ClientState::PLAYING && !session.client(3).world().is_running, "one can come without a race");
    session.idle(20);
    world.request = RaceRequest{textId("base:long")};
    session.race(20);
    session.stop();
    session.checkAgreement();
}

void testRefusals() {
    std::printf("Refusals\n");
    HostSettings settings = raceSettings();
    settings.max_players = 3;
    Session session(settings, GOOD_NETWORK);
    JoinSettings two;
    two.names = {"Ann", "Bob"};
    session.join(two);
    session.idle(1);
    session.join(two);
    session.idle(1);
    check(hasEnded(session.client(1), END_FULL), "a full race");
    session.clients().pop_back();
    session.joinAll({"Cy"});
    check(session.client(1).state() == ClientState::PLAYING, "one more fits");

    session.join({});
    session.clients().back()->network->setTamper([](Bytes& packet) {
        if (packet.size() == 21 && packet[4] == static_cast<std::uint8_t>(PacketKind::CHALLENGE)) {
            packet[4] = static_cast<std::uint8_t>(PacketKind::REFUSED);
            packet[13] = static_cast<std::uint8_t>(RefusedReason::OTHER_VERSION);
            packet.resize(14);
        }
    });
    session.idle(1);
    check(hasEnded(session.client(2), END_OTHER_VERSION), "another version");

    ClientSettings lonely;
    lonely.players = {{"Eve", {}}};
    lonely.make_scripts = makeTestScripts();
    Client nobody_there(openUdp(0, false), {0x7F000001, 9}, lonely);
    for (double now = 0; now < 11; now += FRAME_SECONDS) {
        nobody_there.update(now, {});
    }
    check(hasEnded(nobody_there, END_NO_ANSWER), "no host");
    check(parseAddress("127.0.0.1:7777", 1) == Address{0x7F000001, 7777} && parseAddress("10.0.0.2", 5) == Address{0x0A000002, 5} &&
              !parseAddress("10.0.0.2:70000", 5) && !parseAddress("10.0.0", 5) && !parseAddress("1.2.3.4:5x", 5),
          "reading addresses");
    check(cleanName("J\xC3\xBCrgen\n\x7F\xFF\xC3") == "J\xC3\xBCrgen" && cleanName("\x1B") == "?" && cleanName(std::string(99, 'a')).size() == 64,
          "cleaning names");
}

}  // namespace

int main(int count, char** arguments) {
    startTests(count, arguments);
    std::filesystem::create_directories(TEST_FOLDER);
    testMods();
    testScriptErrors();
    testLua();
    testBigMod();
    testRejoin();
    testStalledClient();
    testSharedState();
    testRaceChange();
    testRefusals();
    std::filesystem::remove_all(TEST_FOLDER);
    return finishTest("join_test");
}
