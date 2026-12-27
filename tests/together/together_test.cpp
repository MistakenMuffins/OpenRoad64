// The whole foundation at once: two players on a bad network, the game's real mods folder, Lua, the
// console and the language files.

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <future>
#include <iterator>
#include <thread>

#include "../net/session.hpp"
#include "core/lang.hpp"
#include "mods/lua_console.hpp"
#include "mods/mod.hpp"
#include "mods/mod_lang.hpp"
#include "net/host_thread.hpp"

namespace {

const std::filesystem::path PORT_FOLDER = OR64_PORT_DIR;
const std::string SENT_MODS = "together_test_mods";
const TextId MOST_HITS = textId("example_fast_fists:most_hits");

std::vector<Mod> gameMods() {
    std::vector<std::string> problems;
    std::vector<Mod> mods = orderMods(readMods(PORT_FOLDER / "mods", problems), problems);
    for (const std::string& problem : problems) {
        std::printf("      %s\n", problem.c_str());
    }
    check(problems.empty(), "the mods folder has no problems");
    return mods;
}

HostSettings luaRace(const std::vector<Mod>& mods) {
    HostSettings settings = raceSettings(4, LONG_TRACK);
    settings.mods = mods;
    settings.make_scripts = makeLuaScripts;
    return settings;
}

const Rider* riderNamed(const World& world, const std::string& name) {
    for (const auto& [id, rider] : world.riders) {
        if (rider.name == name) {
            return &rider;
        }
    }
    return nullptr;
}

void testLanguage(const std::vector<Mod>& mods) {
    std::printf("Languages\n");
    std::ifstream file(PORT_FOLDER / "lang" / "en.json", std::ios::binary);
    const std::string english((std::istreambuf_iterator<char>(file)), {});
    std::string error;
    check(addLangFile("en", english, error), "the game's English is read " + error);
    std::vector<std::string> problems;
    addModLanguages(mods, problems);
    check(problems.empty(), "and that of the mods");
    check(langText(END_MODS_REFUSED) != END_MODS_REFUSED, "there are words for why a race ended");
}

void testLaggyRace(const std::vector<Mod>& mods) {
    std::printf("Two players, 100 ms lag, 5%% loss; Bob doesn't have the mods\n");
    Session session(luaRace(mods), FAR_NETWORK);
    JoinSettings ann;
    ann.mods = mods;
    ann.make_scripts = makeLuaScripts;
    ann.network = FAR_NETWORK;
    JoinSettings bob = ann;
    bob.names = {"Bob"};
    std::erase_if(bob.mods, [](const Mod& mod) { return mod.info.id != "base"; });
    bob.sent_mods_folder = SENT_MODS;
    session.join(ann);
    Client& bob_client = *session.join(bob).client;
    session.idle(2);
    const auto missing = std::ranges::count_if(mods, [](const Mod& mod) { return mod.info.id != "base" && mod.info.kind == ModKind::GAMEPLAY; });
    check(missing > 0 && bob_client.state() == ClientState::ASKING_FOR_MODS && std::ssize(bob_client.missingMods()) == missing,
          "Bob is asked before he gets them");
    bob_client.answerMods(true);
    session.idle(3);
    check(bob_client.state() == ClientState::PLAYING, "then he plays");

    session.race(30);
    session.checkAgreement();
    const auto& values = bob_client.world().shared_values;
    const auto most_hits = values.find(MOST_HITS);
    check(most_hits != values.end() && std::get<double>(most_hits->second) >= 1, "the mod's Lua counted hits, and Bob knows");
    const Rider* knuckles = riderNamed(bob_client.world(), "Knuckles");
    const BikeKind* bike = knuckles != nullptr ? bob_client.world().content.bikes.find(knuckles->bike) : nullptr;
    check(bike != nullptr && langText(bike->name_key) == "Brawler", "Bob sees the mod's rider, on the mod's bike, with its name");

#if OR64_DEV_TOOLS
    std::printf("The console on the host changes the race for both\n");
    const auto type = [&](const std::string& line) {
        const std::string shown = runScriptLine(session.host().scripts(), session.host().world(), line);
        std::printf("      > %s\n      %s\n", line.c_str(), shown.c_str());
        return shown;
    };
    type("sky.setWeather({ rain = 1, fog = 0.5 })");
    type("sky.changeSun({ height = 5 })");
    type("for _, rider in ipairs(race.riders()) do rider.setHealth(50) rider.addDamage(20) end");
    type("race.addRider({ name = 'Late', bike = 'base:bike_rattler_600' })");
    check(type("sky.setWeather({ rian = 1 })").find("rian") != std::string::npos, "a typing mistake is named");
    session.idle(1);
    const World& seen = bob_client.world();
    const Rider* bob_rider = riderNamed(seen, "Bob");
    check(seen.sky.weather == Weather{.rain = 1, .fog = 0.5f} && seen.sky.sun_height == 5, "Bob has rain in the fog and a low sun");
    check(bob_rider != nullptr && std::fabs(healthOf(*bob_rider) - 30) < 0.5f, "Bob is hurt");
    check(riderNamed(seen, "Late") != nullptr, "Bob sees the new rider");

    type("race.change('base:short')");
    session.idle(1);
    check(seen.is_running && seen.track == SHORT_TRACK, "Bob is on the other track");
    session.race(5);
    session.checkAgreement();
    type("race.exit()");
    session.idle(1);
    check(!seen.is_running && bob_client.state() == ClientState::PLAYING, "the race is over, and Bob is still connected");
#endif
}

// As the program will do it: the host on its own thread, real sockets and real time.
void testRealSockets(const std::vector<Mod>& mods) {
    std::printf("Real sockets inside this PC, and the host on its own thread\n");
    using Clock = std::chrono::steady_clock;
    HostThread host(openUdp(0, false), luaRace(mods));
    std::vector<std::unique_ptr<Client>> clients;
    for (const char* name : {"Ann", "Bob"}) {
        ClientSettings settings = clientSettings({name}, luaRace(mods));
        settings.mods = mods;
        settings.sent_mods_folder = SENT_MODS;
        settings.make_scripts = makeLuaScripts;
        clients.push_back(std::make_unique<Client>(openUdp(0, false), host.address(), std::move(settings)));
    }
    const auto start = Clock::now();
    const auto playUntil = [&](double end, const auto& is_done) {
        for (double now = 0; now < end && !is_done();) {
            now = std::chrono::duration<double>(Clock::now() - start).count();
            for (auto& client : clients) {
                const RiderInput input[] = {{0, 0, 255, {}}};
                client->update(now, input);
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(4));
        }
    };
    const auto bothSee = [&](const std::string& name) {
        return std::all_of(clients.begin(), clients.end(),
                           [&](const auto& client) { return riderNamed(client->world(), name) != nullptr; });
    };
    playUntil(10, [&] { return bothSee("Ann") && bothSee("Bob"); });
    check(bothSee("Ann") && bothSee("Bob"), "both see each other");
#if OR64_DEV_TOOLS
    std::promise<std::string> answer;
    std::future<std::string> shown = answer.get_future();
    host.run([&answer](Host& h) {
        answer.set_value(runScriptLine(h.scripts(), h.world(), "race.addRider({ name = 'Typed' }).name()"));
    });
    check(shown.wait_for(std::chrono::seconds(5)) == std::future_status::ready && shown.get() == "Typed",
          "a console line runs on the host's thread and answers");
    playUntil(20, [&] { return bothSee("Typed"); });
    check(bothSee("Typed"), "both see what it did");
#endif
}

}  // namespace

int main(int count, char** arguments) {
    startTests(count, arguments);
    std::filesystem::remove_all(SENT_MODS);
    const std::vector<Mod> mods = gameMods();
    testLanguage(mods);
    testLaggyRace(mods);
    testRealSockets(mods);
    std::filesystem::remove_all(SENT_MODS);
    return finishTest("together_test");
}
