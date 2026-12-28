// Mods in whole races, without a window and without the ROM: on this PC alone, in its replay, and online. The race has to be the
// same everywhere, to the last bit.
#include <cmath>
#include <format>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "../net/session.hpp"
#include "core/lang.hpp"
#include "game/race/race_content.hpp"
#include "mods/mod_lang.hpp"
#include "race_screen/race_driver.hpp"
#include "race_screen/replay_race.hpp"

namespace {

// The made-up road as if it came from the ROM, with a zone across it.
const Assets& madeUpAssets() {
    static const Assets s_assets = [] {
        Assets assets;
        assets.world = madeUpMap();
        assets.world.zones.push_back({textId("base:gate"), {made_up::ROAD_X, -1700, -5}, 60, 40});
        assets.ride_tuning = made_up::makeRideTuning();
        assets.riders = made_up::makeRiders();
        assets.bike_tunings.add(SPORT_BIKE, made_up::makeBike(false));
        assets.bike_tunings.add(CRUISER, made_up::makeBike(true));
        for (const auto& [id, finish] : {std::pair{LONG_TRACK, 1750.0f}, {SHORT_TRACK, -1050.0f}}) {
            Track track;
            track.start = {made_up::ROAD_X, -1850, made_up::NORTH};
            track.finish = {made_up::ROAD_X, finish, made_up::NORTH};
            assets.tracks.add(id, track);
        }
        return assets;
    }();
    return s_assets;
}

Mod scriptMod(const std::string& id, const std::string& main, const std::string& needs = "base") {
    Mod mod;
    mod.info.id = id;
    mod.info.version = 1;
    mod.info.kind = ModKind::GAMEPLAY;
    mod.name = id;
    if (!needs.empty()) {
        mod.needs = {needs};
    }
    mod.files["main.lua"] = main;
    return unpackMod(packMod(mod)).value();
}

RaceChoices choose(const TextId& track, int players = 1) {
    RaceChoices choices;
    choices.track = track;
    choices.computer_riders.count = 6;
    choices.player_count = players;
    choices.players[0].bike = choices.players[1].bike = SPORT_BIKE;
    return choices;
}

// Full throttle, with a little of everything else that is the same in each run.
RiderInput steer(std::uint32_t step) {
    RiderInput input;
    input.throttle = 127;
    input.steer = static_cast<std::int8_t>(std::lround(20 * std::sin(step * 0.05)));
    input.buttons.set(RideButton::PUNCH, step % 90 < 20);
    return input;
}

const std::string EVERYTHING = R"(
    events.onRaceStart(function() shared.starts = (shared.starts or 0) + 1; shared.steps = 0; shared.luck = random.int(1000) end)
    events.onStep(function()
        shared.steps = shared.steps + 1
        if shared.steps == 200 then race.riders()[1].addScore(5) end
        if shared.steps % 100 == 0 then race.riders()[2].setHealth(random.float(100)) end
    end)
    events.onHit(function() shared.hits = (shared.hits or 0) + 1 end)
    events.onZoneEnter(function(event) shared.gate = event.zone; shared.entered = (shared.entered or 0) + 1 end)
    events.onZoneLeave(function(event) shared.left = (shared.left or 0) + 1 end)
)";

double sharedNumber(const World& world, const char* id) {
    const auto found = world.shared_values.find(textId(id));
    return found != world.shared_values.end() ? std::get<double>(found->second) : 0;
}

// Rides so many steps. With `is_redone` each is done as the screen does: first with other input, and then again.
std::vector<std::uint32_t> ride(LocalRace& race, int steps, bool is_redone) {
    std::vector<std::uint32_t> checksums;
    std::vector<RideEvent> events;
    for (int i = 0; i < steps && !race.isOver(); i++) {
        const std::vector<RiderInput> inputs(race.ownRiders().size(), steer(static_cast<std::uint32_t>(i)));
        if (is_redone) {
            race.step(std::vector<RiderInput>(inputs.size()), events);
            race.redo(inputs, events);
        } else {
            race.step(inputs, events);
        }
        checksums.push_back(checksumOf(partsOf(race.world())));
    }
    return checksums;
}

// Plays a race's replay, and compares each step with the race itself.
void checkReplay(LocalRace& race, const std::vector<std::uint32_t>& checksums, const std::string& what) {
    std::optional<Replay> taken = race.takeReplay();
    check(taken && taken->steps.size() == checksums.size(), std::format("{}: the replay has all {} steps", what, checksums.size()));
    if (!taken) {
        return;
    }
    std::string problem;
    const auto again = ReplayRace::open(madeUpAssets(), std::make_shared<const Replay>(std::move(*taken)), ReplayPart::WHOLE_RACE, {}, problem);
    check(again != nullptr, what + ": the replay opens " + problem);
    int wrong = 0;
    std::vector<RideEvent> events;
    for (std::size_t i = 0; again && i < checksums.size(); i++) {
        again->step({}, events);
        wrong += checksumOf(partsOf(again->world())) != checksums[i];
    }
    check(wrong == 0, std::format("{}: {} steps of the replay are other ones", what, wrong));
}

void testLocalRace() {
    std::puts("A race on this PC with a mod:");
    const std::vector<Mod> mods = {scriptMod("my_mod", EVERYTHING)};
    LocalRace plain(madeUpAssets(), choose(LONG_TRACK), {}, 5);
    LocalRace race(madeUpAssets(), choose(LONG_TRACK), {}, 5, mods);
    LocalRace redone(madeUpAssets(), choose(LONG_TRACK), {}, 5, mods);
    check(race.problem().empty() && race.mods().size() == 1, "the mod loads " + race.problem());
    const std::vector<std::uint32_t> checksums = ride(race, 1500, false);
    check(ride(redone, 1500, true) == checksums, "the same if the steps are done again");
    const World& world = race.world();
    check(sharedNumber(world, "my_mod:starts") == 1 && sharedNumber(world, "my_mod:steps") == 1499, "onRaceStart and onStep");
    check(sharedNumber(world, "my_mod:entered") >= 5 && sharedNumber(world, "my_mod:left") >= 5, "zones");
    check(ride(plain, 1500, false) != checksums, "it changes the race");
    checkReplay(race, checksums, "with a mod");

    race.restart();
    ride(race, 10, true);
    check(sharedNumber(race.world(), "my_mod:starts") == 2 && sharedNumber(race.world(), "my_mod:steps") == 9, "the next race begins for the mod too");
}

// Without mods that want something, not a bit is another one.
void testNoScripts() {
    std::puts("A mod without events:");
    LocalRace plain(madeUpAssets(), choose(LONG_TRACK, 2), {}, 6);
    LocalRace silent(madeUpAssets(), choose(LONG_TRACK, 2), {}, 6, std::vector{scriptMod("my_mod", "content.addPaceStyle('my_mod:my_pace', { like = 'base:pace_0' })")});
    check(silent.problem().empty(), silent.problem());
    const std::vector<std::uint32_t> checksums = ride(plain, 600, true);
    check(ride(silent, 600, true) == checksums, "the race is the original's");
}

void testRequests() {
    std::puts("A mod that changes the race:");
    const std::string change = "events.onStep(function() shared.n = (shared.n or 0) + 1 if shared.n == 50 then race.change('base:short') elseif shared.n == 90 then race.change('base:nowhere') "
                               "elseif shared.n == 120 then race.exit() end end)";
    LocalRace race(madeUpAssets(), choose(LONG_TRACK), {}, 7, std::vector{scriptMod("my_mod", change)});
    ride(race, 60, true);
    check(race.raceNumber() == 2 && race.world().track == SHORT_TRACK && race.world().step < 15 && race.ownRiders().size() == 1, "another track");
    ride(race, 100, true);
    check(race.isOver() && race.raceNumber() == 2, "and then no race");

    LocalRace slow(madeUpAssets(), choose(LONG_TRACK), {}, 7, std::vector{scriptMod("my_mod", "events.onStep(function() race.setTimeSpeed(0.5) end)")});
    const double usual = slow.stepSeconds();
    const std::vector<std::uint32_t> checksums = ride(slow, 100, true);
    check(slow.stepSeconds() > usual * 1.9, "slow motion");
    checkReplay(slow, checksums, "slow motion");

    RaceChoices demo = choose(LONG_TRACK);
    demo.demo = true;
    LocalRace shown(madeUpAssets(), demo, {}, 7, std::vector{scriptMod("my_mod", EVERYTHING)});
    ride(shown, 100, true);
    check(sharedNumber(shown.world(), "my_mod:steps") == 99, "the demo race has mods too");
}

void testBroken() {
    std::puts("Broken mods:");
    LocalRace race(madeUpAssets(), choose(LONG_TRACK), {}, 8, std::vector{scriptMod("my_mod", "\n oops()")});
    check(race.ownRiders().empty() && race.problem().find("my_mod/main.lua:2") != std::string::npos, "there is no race, and it says why: " + race.problem());
}

// A mod with options, as the player has set them.
Mod withOptions(const std::string& main, std::map<std::string, std::string> chosen) {
    Mod mod = scriptMod("my_mod", main);
    ModOption points = {"points", "my_mod.points", "", OptionKind::NUMBER, 10.0};
    points.max = 500;
    ModOption big = {"big", "my_mod.big", "", OptionKind::SWITCH, false};
    ModOption color = {"color", "my_mod.color", "", OptionKind::TEXT, std::string("red")};
    color.is_personal = true;
    mod.options = {points, big, color};
    mod = unpackMod(packMod(mod)).value();
    mod.chosen = std::move(chosen);
    return mod;
}

// Everybody has these mods, and the host's Lua decides.
Session hostedRace(std::vector<Mod> mods, const BadNetworkSettings& network) {
    HostSettings settings = raceSettings(2);
    mods.insert(mods.begin(), baseMod());
    settings.mods = std::move(mods);
    settings.make_scripts = makeLuaScripts;
    return Session(std::move(settings), network);
}
TestClient& joinWith(Session& session, const std::string& name, std::vector<Mod> mods) {
    JoinSettings settings;
    settings.names = {name};
    mods.insert(mods.begin(), baseMod());
    settings.mods = std::move(mods);
    settings.make_scripts = makeLuaScripts;
    return session.join(settings);
}

const std::string READS_OPTIONS = R"(
    if options.big then content.addPaceStyle('my_mod:my_pace', { like = 'base:pace_0' }) end
    events.onStep(function() shared.points = options.points; shared.other = options["nobody:here"] == nil
        shared.refused = not pcall(function() return options.color end) and not pcall(function() return options.nothing end) end)
)";

void testOptions() {
    std::puts("Options:");
    LocalRace race(madeUpAssets(), choose(LONG_TRACK), {}, 9, std::vector{withOptions(READS_OPTIONS, {{"points", "70"}, {"big", "on"}, {"gone", "x"}})});
    LocalRace usual(madeUpAssets(), choose(LONG_TRACK), {}, 9, std::vector{withOptions(READS_OPTIONS, {{"points", "lots"}})});
    const std::vector<std::uint32_t> checksums = ride(race, 100, true);
    ride(usual, 100, true);
    check(sharedNumber(race.world(), "my_mod:points") == 70 && sharedNumber(usual.world(), "my_mod:points") == 10, "the player's values, or the usual ones");
    check(std::get<bool>(race.world().shared_values.at(textId("my_mod:other"))) && std::get<bool>(race.world().shared_values.at(textId("my_mod:refused"))),
          "another mod that isn't there, and options that the race can't know");
    check(checksumOf(race.world().content) != checksumOf(usual.world().content), "they are part of what has to be the same");
    checkReplay(race, checksums, "with options");

    Session session = hostedRace({withOptions(READS_OPTIONS, {{"points", "300"}, {"big", "on"}, {"color", "blue"}})}, FAR_NETWORK);
    joinWith(session, "Ann", {withOptions(READS_OPTIONS, {{"points", "5"}})});
    session.race(3);
    joinWith(session, "Late", {withOptions(READS_OPTIONS, {})});
    session.race(2);
    session.checkAgreement();
    const std::vector<Mod> mods = session.client(1).mods();
    check(sharedNumber(session.client(1).world(), "my_mod:points") == 300 && mods.size() == 2 && mods[1].chosen.at("points") == "300" && !mods[1].chosen.contains("color"),
          "online everybody has the host's, also who comes later");
}

}  // namespace

int main(int count, char** arguments) {
    startTests(count, arguments);
    std::vector<std::string> problems;
    std::string error;
    addLangFile("en", R"({ "race.mod_failed": "A mod doesn't work: {problem}", "race.player": "Player {n}" })", error);
    chooseLanguage("en");
    addModLanguages({}, problems);
    testLocalRace();
    testNoScripts();
    testRequests();
    testBroken();
    testOptions();
    return finishTest("mods_race_test");
}
