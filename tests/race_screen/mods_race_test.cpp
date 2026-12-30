// Mods in whole races, without a window and without the ROM: on this PC alone, in its replay, and online. The race has to be the
// same everywhere, to the last bit.
#include <cmath>
#include <filesystem>
#include <format>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "../net/session.hpp"
#include "core/lang.hpp"
#include "game/race/race_content.hpp"
#include "mods/mod_lang.hpp"
#include "race_screen/race_activity.hpp"
#include "race_screen/race_driver.hpp"
#include "race_screen/race_input.hpp"
#include "race_screen/replay_race.hpp"

namespace {

constexpr std::size_t FIRST_CAR = 216;  // the first one in WorldMap::object_kinds that is a vehicle

// The made-up road as if it came from the ROM, with a zone across it.
const Assets& madeUpAssets() {
    static const Assets s_assets = [] {
        Assets assets;
        assets.world = madeUpMap();
        assets.world.zones.push_back({textId("base:gate"), {made_up::ROAD_X, -1700, -5}, 60, 40});
        // No vehicle is without a size: isWhole() would refuse it.
        for (const VehicleModel& vehicle : vehicleModels(assets.world)) {
            ObjectKind& kind = assets.world.object_kinds[static_cast<std::size_t>(vehicle.object_kind)];
            kind.width_cm = 450;
            kind.depth_cm = 180;
            kind.height_cm = 140;
        }
        assets.world.object_kinds[FIRST_CAR].model = textId("base:model_taxi");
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
    events.onRaceStart(function() shared.starts = (shared.starts or 0) + 1; shared.steps = 0; shared.luck = random.int(1000)
        sound.play('base:sound_cow_1', { rider = race.riders()[2], loop = true }) music.play('base:song_2') end)
    events.onStep(function()
        shared.steps = shared.steps + 1
        if shared.steps == 200 then race.riders()[1].addScore(5) end
        if shared.steps % 100 == 0 then race.riders()[2].setHealth(random.float(100)) sound.play('base:crash_sounds') effects.play('base:effect_smoke', { rider = race.riders()[1] }) end
    end)
    events.onHit(function() shared.hits = (shared.hits or 0) + 1 end)
    events.onZoneEnter(function(event) shared.gate = event.zone; shared.entered = (shared.entered or 0) + 1 end)
    events.onZoneLeave(function(event) shared.left = (shared.left or 0) + 1 end)
)";

// Somebody at the road, whom the computer's riders go for, and one rider as the target of the others.
const std::string GOES_FOR_PEOPLE = R"(
    events.onStep(function()
        if shared.is_enough then return end
        local riders = race.riders()
        if race.step() % 40 == 1 then
            local x, y, z = riders[1].position()
            race.addPerson({ x = x, y = y + 60, z = z, look = random.int(21), stays = random.int(2) == 1 })
        end
        for i, rider in ipairs(riders) do
            if i % 3 == 0 then rider.setTarget(riders[1])
            elseif i == 2 then rider.setTarget(false)
            else rider.setTarget(rider.nearestPerson({ ahead = 200 })) end
        end
        for _, person in ipairs(race.people()) do if person.isUpright() and random.int(300) == 1 then person.knockDown() end end
        shared.people = #race.people()
    end)
    events.onPersonHit(function(event) shared.people_hit = (shared.people_hit or 0) + 1 end)
)";

// Wheelies now and then, and a patrol that comes towards the riders, turns round and chases one of them.
const std::string PATROL_AND_WHEELIES = R"(
    content.addRider('my_mod:officer', { like = 'base:rider_0', name = 'Officer', gang = Gang.COPS })
    local cop
    events.onStep(function()
        if shared.is_enough then return end
        local riders = race.riders()
        for _, rider in ipairs(riders) do
            if rider.control() == RiderControl.COMPUTER and rider.speed() > 12 and random.int(100) == 1 then rider.press(RideButton.WHEELIE, 0.4 + random.float(0.6)) end
        end
        if race.step() == 60 then cop = race.addPolice({ near = riders[1], ahead = 400, patrol = true, backward = true }) end
        if not cop or not cop.isInRace() then return end
        if cop.policeDuty() == PoliceDuty.PATROL and not shared.starts then
            for _, rider in ipairs(riders) do
                if not rider.isPolice() and rider.control() == RiderControl.COMPUTER and rider.distance() and cop.distance() and cop.distance() - rider.distance() < 60 then
                    if cop.startChase(rider) then return end
                end
            end
        elseif cop.isChasing() and cop.hasSiren() then
            shared.chased = (shared.chased or 0) + 1
        end
    end)
    events.onChaseStart(function() shared.starts = (shared.starts or 0) + 1 end)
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

    const std::vector<Mod> with_people = {scriptMod("my_mod", GOES_FOR_PEOPLE)};
    LocalRace people(madeUpAssets(), choose(LONG_TRACK), {}, 5, with_people);
    LocalRace people_redone(madeUpAssets(), choose(LONG_TRACK), {}, 5, with_people);
    const std::vector<std::uint32_t> people_checksums = ride(people, 1500, false);
    std::printf("      %.0f people, %.0f hit\n", sharedNumber(people.world(), "my_mod:people"), sharedNumber(people.world(), "my_mod:people_hit"));
    check(sharedNumber(people.world(), "my_mod:people") > 10 && sharedNumber(people.world(), "my_mod:people_hit") > 0, "a mod's people are hit");
    check(ride(people_redone, 1500, true) == people_checksums, "the same if the steps are done again, with orders to go for people");
    checkReplay(people, people_checksums, "with orders to go for people");

    race.restart();
    ride(race, 10, true);
    check(sharedNumber(race.world(), "my_mod:starts") == 2 && sharedNumber(race.world(), "my_mod:steps") == 9, "the next race begins for the mod too");
}

// What the player chose stays in every race, and what he left to chance is drawn for each.
void testSky() {
    std::puts("The sky:");
    RaceChoices choices = choose(LONG_TRACK);
    const auto skiesOf = [&](int races) {
        LocalRace race(madeUpAssets(), choices, {});
        std::set<float> times;
        std::set<std::string> weathers;
        for (int i = 0; i < races; i++) {
            const Sky& sky = race.world().sky;
            times.insert(sky.sun_height);
            std::string parts;
            for (const auto& [name, part] : WEATHER_PARTS) {
                parts += std::to_string(sky.weather.*part) + " ";
            }
            weathers.insert(parts);
            race.restart();
        }
        return std::pair(times, weathers.size());
    };
    check(skiesOf(20) == std::pair(std::set{45.0f}, std::size_t{1}), "a clear day stays a clear day");
    choices.sun_height = -24.0f;
    choices.weather = Weather{.rain = 1};
    check(skiesOf(20) == std::pair(std::set{-24.0f}, std::size_t{1}), "and a rainy night a rainy night");
    choices.weather.reset();
    const auto [nights, weathers] = skiesOf(100);
    check(nights == std::set{-24.0f} && weathers > 5, "only the weather is left to chance");
    choices.sun_height.reset();
    choices.weather = Weather{};
    const auto [times, clear] = skiesOf(100);
    check(times.size() == 3 && clear == 1, "only the time is");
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

// What friends see on Discord.
void testActivity() {
    std::puts("A race on Discord:");
    RaceChoices choices = choose(LONG_TRACK);
    choices.police = PoliceChoice{};  // nobody in the made-up world is of their gang, so they would count as racers
    LocalRace race(madeUpAssets(), choices, {}, 5);
    const std::string track = raceActivity(race, choices).what;
    check(!track.empty() && raceActivity(race, choices).more == "To the finish", "the track, and in the countdown no place: " + track);
    ride(race, 400, true);
    const Rider& rider = *race.world().riders.find(race.ownRiders().front());
    const std::string place = std::to_string(rider.place != 0 ? static_cast<int>(rider.place) : rider.order + 1);
    const std::string more = raceActivity(race, choices).more;
    check(race.world().race.phase != RacePhase::COUNTDOWN && more == "To the finish, place " + place + " of 7", "then the place: " + more);

    RaceChoices two = choose(LONG_TRACK, 2);
    LocalRace split(madeUpAssets(), two, {}, 5);
    ride(split, 400, true);
    check(raceActivity(split, two).more == "To the finish", "on a split screen there is none");

    RaceChoices demo = choices;
    demo.demo = 0;
    LocalRace shown(madeUpAssets(), demo, {}, 5);
    check(raceActivity(shown, demo) == DiscordActivity{"In the menus", ""}, "the title's race belongs to the menus");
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
Session hostedRace(std::vector<Mod> mods, const BadNetworkSettings& network, bool has_cars = false) {
    HostSettings settings = raceSettings(2);
    if (has_cars) {
        const Content content = raceContent(madeUpAssets());
        settings.content.vehicles = content.vehicles;
        settings.content.things = content.things;
    }
    mods.insert(mods.begin(), baseMod());
    settings.mods = std::move(mods);
    settings.make_scripts = makeLuaScripts;
    return Session(std::move(settings), network);
}
const std::string SENT_MODS = "net_test_mods/mods_race";

TestClient& joinWith(Session& session, const std::string& name, std::vector<Mod> mods) {
    JoinSettings settings;
    settings.names = {name};
    mods.insert(mods.begin(), baseMod());
    settings.mods = std::move(mods);
    settings.make_scripts = makeLuaScripts;
    settings.sent_mods_folder = SENT_MODS;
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

Mod withButtons(const std::string& main) {
    Mod mod = scriptMod("my_mod", main);
    for (int i = 0; i < 20; i++) {
        mod.inputs.push_back({"button_" + std::to_string(i), "my_mod.button", i == 17 ? "H" : "", i == 17 ? "leftstick" : ""});
    }
    return unpackMod(packMod(mod)).value();
}

const std::string COUNTS_PRESSES = R"(
    events.onStep(function()
        for _, rider in ipairs(race.riders()) do
            local who = rider.control() == RiderControl.COMPUTER and "computer" or "player"
            if rider.wasPressed("button_17") then shared[who .. "_presses"] = (shared[who .. "_presses"] or 0) + 1 rider.addScore(1) end
            if rider.isPressed("my_mod:button_17") then shared[who .. "_steps"] = (shared[who .. "_steps"] or 0) + 1 end
            if rider.isPressed("button_3") or rider.isPressed("nobody:horn") then shared.wrong = 1 end
        end
        shared.refused = pcall(race.riders()[1].isPressed, "oops") and 0 or 1
    end)
)";

SDL_Event deviceEvent(SDL_EventType type, Uint64 time, SDL_Scancode key, SDL_GamepadButton button = SDL_GAMEPAD_BUTTON_INVALID) {
    SDL_Event event = {};
    event.type = type;
    event.common.timestamp = time;
    if (button == SDL_GAMEPAD_BUTTON_INVALID) {
        event.key.scancode = key;
    } else {
        event.gbutton.which = 1;
        event.gbutton.button = static_cast<Uint8>(button);
    }
    return event;
}

// Keys and gamepads, as the player has chosen them.
void testDevices(const Mod& mod) {
    const Controls controls;
    ModSettings settings;
    RaceInput input(controls);
    input.setDevices(assignDevices(choose(LONG_TRACK), controls, std::vector<SDL_JoystickID>{1}));
    std::vector<ModInputOf> inputs;
    for (const ModInput& each : mod.inputs) {
        inputs.push_back({"my_mod", each});
    }
    input.setModInputs(settings, inputs);
    Uint64 time = 10;
    const auto presses = [&](SDL_Event event) {
        event.common.timestamp = time;
        input.handleEvent(event);
        input.advanceTo(time += 10);
        const ModButtons pressed = input.inputOf(0).mod_buttons;
        input.advanceTo(time += 10);
        return pressed;
    };
    ModButtons wanted;
    wanted.press(17);
    check(presses(deviceEvent(SDL_EVENT_KEY_DOWN, 0, SDL_SCANCODE_H)) == wanted, "the key that the mod suggests");
    presses(deviceEvent(SDL_EVENT_KEY_UP, 0, SDL_SCANCODE_H));
    check(presses(deviceEvent(SDL_EVENT_GAMEPAD_BUTTON_DOWN, 0, SDL_SCANCODE_UNKNOWN, SDL_GAMEPAD_BUTTON_LEFT_STICK)) == wanted, "and the gamepad's button");
    presses(deviceEvent(SDL_EVENT_GAMEPAD_BUTTON_UP, 0, SDL_SCANCODE_UNKNOWN, SDL_GAMEPAD_BUTTON_LEFT_STICK));
    settings.buttons[0]["my_mod:button_17"] = {SDL_SCANCODE_J, {}};
    check(presses(deviceEvent(SDL_EVENT_KEY_DOWN, 0, SDL_SCANCODE_H)).isEmpty() && presses(deviceEvent(SDL_EVENT_KEY_DOWN, 0, SDL_SCANCODE_J)) == wanted, "then the one that the player chose");
}

void testButtons() {
    std::puts("Buttons:");
    const Mod mod = withButtons(COUNTS_PRESSES);
    testDevices(mod);
    // Held for 10 steps in every 50.
    const auto press = [](RiderInput input, std::uint32_t step) {
        if (step % 50 < 10) {
            input.mod_buttons.press(17);
        }
        return input;
    };
    LocalRace race(madeUpAssets(), choose(LONG_TRACK, 2), {}, 9, std::vector{mod});
    std::vector<std::uint32_t> checksums;
    std::vector<RideEvent> events;
    for (std::uint32_t i = 0; i < 501; i++) {
        race.step(std::vector<RiderInput>(2), events);
        race.redo(std::vector{press(steer(i), i), steer(i)}, events);
        checksums.push_back(checksumOf(partsOf(race.world())));
    }
    const World& world = race.world();
    check(sharedNumber(world, "my_mod:player_presses") == 10 && sharedNumber(world, "my_mod:player_steps") == 100 && sharedNumber(world, "my_mod:computer_presses") == 0 &&
              sharedNumber(world, "my_mod:wrong") == 0 && sharedNumber(world, "my_mod:refused") == 1,
          std::format("each press counts once: {} presses, {} steps", sharedNumber(world, "my_mod:player_presses"), sharedNumber(world, "my_mod:player_steps")));
    checkReplay(race, checksums, "with buttons");

    Session session = hostedRace({mod}, FAR_NETWORK);
    joinWith(session, "Ann", {mod});
    joinWith(session, "Bob", {mod});
    session.idle(2);
    const double before = sharedNumber(session.host().world(), "my_mod:player_presses");
    // Ann taps it for one picture only, ten times.
    int pictures = 0;
    session.run(10.0f, [&](TestClient& client, std::size_t) {
        RiderInput input;
        if (&client == session.clients()[0].get() && pictures++ % 144 == 0) {
            input.mod_buttons.press(17);
        }
        return input;
    });
    session.checkAgreement();
    const double presses = sharedNumber(session.client(1).world(), "my_mod:player_presses") - before;
    check(presses == 10, std::format("online none is lost: {} of 10", presses));

    InputPacket packet = {9, 8, {{{}, {}}, {{}, {}}}};
    const std::size_t usual = writeInputPacket(packet).size();
    packet.steps[1][1].mod_buttons.press(300);
    const ByteWriter written = writeInputPacket(packet);
    ByteReader reader(written.bytes());
    reader.readU8();
    const std::optional<InputPacket> read = readInputPacket(reader, 2);
    check(usual == 1 + 4 + 4 + 1 + 4 * 5 && read && read->steps == packet.steps, "nothing is sent while nobody presses one");
}

// One adds things and offers functions, the other calls them and is told of what happens.
std::vector<Mod> twoMods() {
    const std::string taxi = R"(
        content.addPaceStyle("taxi:calm", { like = "base:pace_0" })
        local riders = {}
        mods.offer("call", function(rider, trip) riders[#riders + 1] = rider trip.price = trip.price + #trip.stops return #riders, trip end)
        events.onStep(function()
            if race.step() > 380 then return end  -- for the comparison at the end
            for i, rider in ipairs(riders) do rider.addScore(i) end
            if #riders > 0 and race.step() % 20 == 0 then events.send("taxi:arrived", { rider = riders[1], at = race.step(), luck = random.int(100) }) end
        end)
    )";
    const std::string city = R"(
        content.addPaceStyle("city:busy", { like = "taxi:calm" })
        local taxis = mods.get("taxi")
        events.onStep(function()
            if race.step() % 50 == 1 and race.step() < 380 then
                local trip = { price = 5, stops = { "a", "b" } }
                local count, told = taxis.call(race.riders()[1], trip)
                shared.count, shared.price, shared.kept = count, told.price, trip.price
            end
        end)
        events.onRaceStart(function() sound.play("base:sound_cow_1", { rider = race.riders()[1], loop = true }) music.play("base:song_2") end)
        events.on("taxi:arrived", function(news) sound.play("base:crash_sounds", { rider = news.rider }) news.rider.addScore(news.luck) shared.arrived = (shared.arrived or 0) + 1 shared.at = news.at end)
    )";
    return {scriptMod("taxi", taxi), scriptMod("city", city, "taxi")};
}

void testTwoMods() {
    std::puts("Two mods that work together:");
    LocalRace race(madeUpAssets(), choose(LONG_TRACK), {}, 10, twoMods());
    LocalRace again(madeUpAssets(), choose(LONG_TRACK), {}, 10, twoMods());
    check(race.problem().empty(), "both load " + race.problem());
    const std::vector<std::uint32_t> checksums = ride(race, 400, false);
    check(ride(again, 400, true) == checksums, "always the same");
    const World& world = race.world();
    check(sharedNumber(world, "city:count") >= 7 && sharedNumber(world, "city:price") == 7 && sharedNumber(world, "city:kept") == 5 && sharedNumber(world, "city:arrived") >= 17,
          std::format("one calls the other, and hears of its events: {} calls, {} arrived", sharedNumber(world, "city:count"), sharedNumber(world, "city:arrived")));
    checkReplay(race, checksums, "with two mods");

    Session session = hostedRace(twoMods(), FAR_NETWORK);
    joinWith(session, "Ann", twoMods());
    session.race(4);
    joinWith(session, "Late", twoMods());
    session.race(12);
    session.checkAgreement();
    check(session.host().world().step > 380 && sharedNumber(session.client(1).world(), "city:arrived") > 5, "the same online");
    for (const std::size_t client : {0u, 1u}) {
        const Cues& cues = session.client(client).world().cues;
        check(!cues.all.empty() && cues.all.front().number == 1 && cues.all.front().lasts && cues.last_number > 5 && cues.song.text() == "base:song_2", "with the sounds and the song, also for whoever comes later");
    }
}

const std::string ORDERS = R"(
    events.onStep(function()
        shared.held = shared.held or 0
        for i, rider in ipairs(race.riders()) do
            if rider.control() == RiderControl.COMPUTER then
                local now = race.step() + 10 * i
                if now % 100 == 0 then rider.setOrders({ offset = random.float(6) - 3, most_speed = 10 + random.float(20) }) end
                if now % 60 == 0 then rider.press(RideButton.WHEELIE, 0.5) end
                if now % 45 == 0 then rider.press(RideButton.KICK) end
                if now % 200 == 150 then rider.setControls({ steer = random.float(0.4) - 0.2, throttle = 1 }) end
                if now % 200 == 170 then rider.setControls(nil) end
                shared.held = shared.held + #rider.orders().pressed
            end
        end
    end)
)";

void testOrders() {
    std::puts("A mod that tells the computer's riders what to do:");
    const std::vector<Mod> mods = {scriptMod("my_mod", ORDERS)};
    LocalRace plain(madeUpAssets(), choose(LONG_TRACK), {}, 11);
    LocalRace race(madeUpAssets(), choose(LONG_TRACK), {}, 11, mods);
    LocalRace again(madeUpAssets(), choose(LONG_TRACK), {}, 11, mods);
    const std::vector<std::uint32_t> checksums = ride(race, 1000, false);
    check(sharedNumber(race.world(), "my_mod:held") > 500 && ride(plain, 1000, false) != checksums, "they do something else");
    check(ride(again, 1000, true) == checksums, "the same if the steps are done again");
    checkReplay(race, checksums, "with orders");

    Session session = hostedRace(mods, FAR_NETWORK);
    joinWith(session, "Ann", mods);
    session.race(8);
    joinWith(session, "Late", mods);
    session.race(20);
    session.checkAgreement();
    check(sharedNumber(session.client(1).world(), "my_mod:held") > 100, "the same online");
}

// Only the host runs the script: the others get the people and the orders.
void testPeopleOnline() {
    std::puts("Online, with orders to go for people:");
    const std::vector<Mod> mods = {scriptMod("my_mod", GOES_FOR_PEOPLE)};
    Session session = hostedRace(mods, FAR_NETWORK);
    joinWith(session, "Ann", mods);
    session.race(8);
    joinWith(session, "Late", mods);
    session.race(16);
    // What a script changes in every step the others only hear before the next one, so they can't be compared as they are now.
    session.host().world().shared_values[*TextId::parse("my_mod:is_enough")] = true;
    session.checkAgreement();
    int with_target = 0;
    for (const auto [id, rider] : session.client(1).world().riders) {
        with_target += rider.orders.has_target ? 1 : 0;
    }
    check(with_target > 0 && sharedNumber(session.client(1).world(), "my_mod:people_hit") > 0,
          std::format("{} riders with a target, {} people hit", with_target, sharedNumber(session.client(1).world(), "my_mod:people_hit")));
}

// The two who ride along, one of them from the middle of it on, see the same turn and the same chase.
void testPatrolOnline() {
    std::puts("Online, with wheelies and a patrol that turns round for a chase:");
    const std::vector<Mod> mods = {scriptMod("my_mod", PATROL_AND_WHEELIES)};
    Session session = hostedRace(mods, FAR_NETWORK);
    joinWith(session, "Ann", mods);
    bool came_towards = false, turned = false;
    int wheelies = 0;
    const auto watch = [&](float seconds) {
        for (int i = 0; i < std::lround(seconds * 10); i++) {
            session.race(0.1f);
            for (const auto [id, rider] : session.client(0).world().riders) {
                const bool is_out = rider.police.duty != PoliceDuty::NONE && rider.is_active;
                came_towards = came_towards || (is_out && rider.police.duty == PoliceDuty::PATROL && ridesBackward(rider.orders));
                turned = turned || (is_out && rider.police.duty == PoliceDuty::CHASE && !ridesBackward(rider.orders) && rider.machine.body.speed > 5);
                wheelies += rider.machine.wheel[WheelPlace::FRONT].state == WheelState::AIR && rider.machine.wheel[WheelPlace::REAR].state != WheelState::AIR ? 1 : 0;
            }
        }
    };
    watch(10);
    joinWith(session, "Late", mods);
    watch(16);
    session.host().world().shared_values[*TextId::parse("my_mod:is_enough")] = true;
    session.checkAgreement();
    const World& late = session.client(1).world();
    check(came_towards && turned && sharedNumber(late, "my_mod:starts") == 1 && sharedNumber(late, "my_mod:chased") > 25,
          std::format("it comes towards them{}, and chases {} with its siren on for {} steps", turned ? ", turns round" : "", sharedNumber(late, "my_mod:starts"), sharedNumber(late, "my_mod:chased")));
    check(wheelies > 0, std::format("the front wheel is off the ground {} times", wheelies));
}

// Riders who look where they don't ride, taxis that come towards them, and drivers who don't put up with it. One more taxi goes round
// in circles.
const std::string ROAD_RAGER = R"(
    local angry, circles
    events.onRaceStart(function()
        angry = {}
        for i = 1, 12 do race.addVehicle({ model = "base:model_taxi", distance = 60 + 90 * i, oncoming = true }) end
        local x, y, z = race.riders()[1].position()
        circles = race.addVehicle({ model = "base:model_taxi", x = x + 30, y = y, z = z, heading = 90 })
        circles.setControls({ throttle = 0.5, steer = 1 })
    end)
    events.onVehicleHit(function(event)
        if shared.is_enough then return end
        shared.hits = (shared.hits or 0) + 1
        if event.rider and not angry[event.vehicle] then
            event.vehicle.honk(2)
            event.vehicle.chase(event.rider)
            sound.play("base:sound_cow_1", { vehicle = event.vehicle, loop = true })
            angry[event.vehicle] = race.time() + 5
            shared.angry = (shared.angry or 0) + 1
        end
    end)
    events.onStep(function()
        if shared.is_enough then return end
        for _, rider in ipairs(race.riders()) do
            if rider.control() == RiderControl.COMPUTER and not rider.isPolice() then rider.setOrders({ offset = -2.75, dodges = false }) end
        end
        if race.step() == 200 then circles.setControls({ throttle = 1, reverse = true, handbrake = true }) end
        for vehicle, ends in pairs(angry) do
            if race.time() > ends then
                vehicle.giveBack()
                vehicle.setOrders({ speed = 15, offset = 3 })
                angry[vehicle] = nil
                shared.calm = (shared.calm or 0) + 1
            end
        end
    end)
)";

void testRoadRager() {
    std::puts("Drivers who get angry:");
    const std::vector<Mod> mods = {scriptMod("my_mod", ROAD_RAGER)};
    LocalRace race(madeUpAssets(), choose(LONG_TRACK), {}, 12, mods);
    LocalRace again(madeUpAssets(), choose(LONG_TRACK), {}, 12, mods);
    check(race.problem().empty(), "it loads " + race.problem());
    const std::vector<std::uint32_t> checksums = ride(race, 1000, false);
    const World& world = race.world();
    check(sharedNumber(world, "my_mod:angry") > 0 && sharedNumber(world, "my_mod:calm") > 0,
          std::format("{} hits, {} get angry, {} calm down", sharedNumber(world, "my_mod:hits"), sharedNumber(world, "my_mod:angry"), sharedNumber(world, "my_mod:calm")));
    check(ride(again, 1000, true) == checksums, "the same if the steps are done again");
    checkReplay(race, checksums, "with free cars");

    Session session = hostedRace(mods, FAR_NETWORK, true);
    joinWith(session, "Ann", mods);
    session.race(10);
    joinWith(session, "Late", mods);
    session.race(14);
    session.host().world().shared_values[*TextId::parse("my_mod:is_enough")] = true;
    session.checkAgreement();
    const World& late = session.client(1).world();
    int free_cars = 0;
    for (const auto [id, vehicle] : late.vehicles) {
        free_cars += vehicle.is_free ? 1 : 0;
    }
    check(sharedNumber(late, "my_mod:angry") > 0 && free_cars > 0 && late.vehicles.size() == 13,
          std::format("online too, also for whoever comes later: {} get angry, {} calm down, {} are free", sharedNumber(late, "my_mod:angry"), sharedNumber(late, "my_mod:calm"), free_cars));
}

void testMissingMods() {
    std::puts("Who lacks a mod:");
    std::filesystem::remove_all(SENT_MODS);
    const Mod mod = scriptMod("my_mod", EVERYTHING);
    Mod old = mod;
    old.info.version = 7;
    old = unpackMod(packMod(old)).value();
    for (const bool is_allowed : {false, true}) {
        HostSettings settings = raceSettings(2);
        settings.mods = {baseMod(), mod};
        settings.make_scripts = makeLuaScripts;
        settings.allows_mod_downloads = is_allowed;
        Session session(std::move(settings), GOOD_NETWORK);
        joinWith(session, "Has it", {mod});
        joinWith(session, "Other", {old});
        joinWith(session, "None", {});
        session.idle(1);
        check(session.client(0).state() == ClientState::PLAYING, "who has it gets in at once");
        for (const std::size_t lacking : {1, 2}) {
            const Client& client = session.client(lacking);
            const bool is_right = is_allowed ? client.state() == ClientState::ASKING_FOR_MODS : client.state() == ClientState::ENDED && client.endReason().key == END_MODS_MISSING;
            check(is_right && client.missingMods() == std::vector{mod.info} && client.modName("my_mod") == "my_mod", is_allowed ? "who doesn't is asked" : "who doesn't is told which one, and stays out");
        }
        if (is_allowed) {
            session.client(1).answerMods(true);
            session.client(2).answerMods(false);
            session.idle(1);
            check(session.client(1).state() == ClientState::PLAYING && session.client(2).state() == ClientState::ENDED, "and only gets it after a yes");
        }
    }
}

}  // namespace

int main(int count, char** arguments) {
    startTests(count, arguments);
    std::vector<std::string> problems;
    std::string error;
    addLangFile("en", R"({ "race.mod_failed": "A mod doesn't work: {problem}", "race.player": "Player {n}", "race.mode.thrash": "To the finish",
        "discord.menus": "In the menus", "discord.place": "{mode}, place {place} of {count}" })", error);
    chooseLanguage("en");
    addModLanguages({}, problems);
    testLocalRace();
    testSky();
    testNoScripts();
    testRequests();
    testActivity();
    testBroken();
    testOptions();
    testButtons();
    testTwoMods();
    testOrders();
    testPeopleOnline();
    testPatrolOnline();
    testRoadRager();
    testMissingMods();
    std::filesystem::remove_all(SENT_MODS);
    return finishTest("mods_race_test");
}
