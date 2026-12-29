// What mods change about riders: their values, riders beside the race, and being put back, finished or busted by a script. Does it do
// what it says, is it the same for everybody online, and does the race stay whole with the wildest numbers? On the made-up road.
#include "session.hpp"

#include <cmath>
#include <format>

#include "game/physics/hits.hpp"
#include "game/race/race_step.hpp"
#include "mods/race_scripts.hpp"
#include "net/script_steps.hpp"
#include "net/world_parts.hpp"

namespace {

Mod luaMod(const std::string& main) {
    Mod mod = testMod("test", 1, "");
    mod.files["main.lua"] = main;
    return unpackMod(packMod(mod)).value();  // with its size and hash
}

// A race on this PC with a script, as LocalRace has it.
struct ScriptRace {
    HostSettings settings;
    World world;
    std::unique_ptr<RaceScripts> scripts = makeLuaScripts();
    ScriptSteps steps;
    std::vector<RideEvent> events;
    std::vector<RideEvent> all_events;
    std::string error;

    ScriptRace(const std::string& main, int riders, const TextId& track = LONG_TRACK) : settings(raceSettings(0, track)) {
        world.content = settings.content;
        world.random.seed = 7;
        world.rules.steps_per_second = 25;
        std::vector<Mod> mods = {luaMod(main)};
        expect(scripts->load(mods, world, error), ("the mod loads " + error).c_str());
        expect(startRace(world, track), "a race");
        for (int i = 0; i < riders; i++) {
            addRider(world, std::format("Rider {}", i + 1), SPORT_BIKE, RiderControl::COMPUTER);
        }
        steps.raceBegins();
    }
    void run(float seconds) {
        for (int i = 0; i < static_cast<int>(seconds * 25); i++) {
            events.clear();
            stepRace(world, *settings.map, std::vector<RiderInput>(world.riders.slotCount()), events);
            all_events.insert(all_events.end(), events.begin(), events.end());
            steps.run(*scripts, world, settings.map->zones, events);
            tidyWorld(world);
        }
    }
    Rider& rider(std::uint32_t slot) { return *world.riders.find(world.riders.idAt(slot)); }
    std::string shared(const std::string& name) {
        const auto found = world.shared_values.find(*TextId::parse("test:" + name));
        const std::string* const text = found != world.shared_values.end() ? std::get_if<std::string>(&found->second) : nullptr;
        return text != nullptr ? *text : "";
    }
};

void testValues() {
    std::printf("Values\n");
    const auto ride = [](const std::string& values) {
        ScriptRace race("events.onRaceStart(function() race.riders()[1].setValues({ " + values + " }) end)", 1);
        race.run(12);
        return race.rider(0).machine.odometer;
    };
    const float usual = ride("");
    const float slow = ride("top_speed = 0.3");
    check(ride("grip = 1, power = 1, gravity = 1, top_speed = 1") == usual, "1 changes nothing");
    const float light = ride("gravity = 0.5");
    check(slow < usual * 0.6f && light < usual * 0.8f,
          std::format("in 12 seconds {:.0f} m, slow {:.0f} m, light {:.0f} m", usual, slow, light));

    ScriptRace race("events.onRaceStart(function() race.riders()[1].setValues({ damage_taken = 0 }) race.riders()[2].setValues({ damage_dealt = 4 }) end)", 3);
    race.run(6);
    std::vector<RideEvent> events;
    std::array<float, 3> lost{};
    for (std::uint32_t victim : {0u, 2u}) {
        for (std::uint32_t attacker : {1u, 2u, 0u}) {
            if (attacker == victim) {
                continue;
            }
            Rider& hit = race.rider(victim);
            hit.body.health = hit.body.max_health;
            hit.body.on_bike = true;
            const float before = hit.body.health;
            Ride now(race.world, *race.settings.map, StepLength(race.world.rules.stepSeconds()), events);
            race.rider(attacker).body.attack.timing = AttackMove::PUNCH;
            RR_attackHitRacer(now, race.rider(attacker), hit, 5);
            (victim == 0 ? lost[0] : attacker == 1 ? lost[1] : lost[2]) = before - hit.body.health;
        }
    }
    check(lost[0] == 0 && lost[1] == 20 && lost[2] == 5, std::format("a blow of 5 takes {}, {} and {}", lost[0], lost[1], lost[2]));
}

// All at their ends, in every mix that a script gives, and nobody's numbers may become endless.
void testWild() {
    std::printf("The wildest values\n");
    ScriptRace race("local LEAST = { grip = 0.05, power = 0, top_speed = 0.1, gravity = 0.05, damage_taken = 0, damage_dealt = 0 }\n"
                    "local MOST = { grip = 10, power = 10, top_speed = 3, gravity = 5, damage_taken = 1000, damage_dealt = 1000 }\n"
                    "events.onStep(function() if race.step() % 50 ~= 1 then return end\n"
                    "for _, rider in ipairs(race.riders()) do local values = {}\n"
                    "for name, least in pairs(LEAST) do values[name] = random.int(2) == 1 and least or MOST[name] end\n"
                    "rider.setValues(values) rider.setHealth(100) end end)", 12);
    bool is_whole = true;
    for (int i = 0; i < 120; i++) {
        race.run(1);
        is_whole = is_whole && isWhole(race.world, *race.settings.map);
        for (const auto [id, rider] : race.world.riders) {
            const Vec3f& pos = rider.machine.body.pos;
            is_whole = is_whole && std::isfinite(pos.x + pos.y + pos.z + rider.machine.body.speed + rider.body.health + rider.machine.rpm);
        }
    }
    check(is_whole, "two minutes with 12 riders, and all numbers stay real ones");
}

void testBesideRace() {
    std::printf("Beside the race\n");
    ScriptRace race("events.onRaceStart(function() race.addRider({ name = 'Early', in_race = false }) end)\n"
                    "events.onStep(function()\n"
                    "  if race.step() == 200 then\n"
                    "    local x, y, z, heading = race.trackPoint((race.riders()[1].distance() or 0) + 150, 3)\n"
                    "    bo = race.addRider({ name = 'Bo', x = x, y = y, z = z, heading = heading, speed = 10, in_race = false })\n"
                    "  elseif race.step() == 201 then\n"
                    "    shared.ahead = string.format('%.0f %.0f', bo.distance() - race.riders()[1].distance(), bo.speed())\n"
                    "    shared.names = '' for _, rider in ipairs(race.results()) do shared.names = shared.names .. rider.name() .. ', ' end\n"
                    "    shared.is = tostring(bo.isBesideRace()) .. tostring(bo.place()) .. tostring(race.riders()[1].isBesideRace()) .. tostring(bo.isRacing())\n"
                    "  elseif race.step() == 400 then race.removeRider(bo) shared.left = tostring(bo.isInRace()) end\n"
                    "end)", 2);
    race.run(9);
    const std::string ahead = race.shared("ahead");
    check(ahead.starts_with("14") || ahead.starts_with("15"), "he comes where the script says: " + ahead + " (m ahead, m/s)");
    check(race.shared("names") == "Rider 1, Rider 2, " || race.shared("names") == "Rider 2, Rider 1, ", "and isn't in the results: " + race.shared("names"));
    check(race.shared("is") == "truenilfalsefalse", "nor has a place: " + race.shared("is"));
    check(race.world.riders.size() == 4 && isWhole(race.world, *race.settings.map), "four are on the road");
    race.run(10);
    check(race.world.riders.size() == 3 && race.shared("left") == "false" && isWhole(race.world, *race.settings.map), "and then one less");
}

void testStates() {
    std::printf("Put back, finished, busted\n");
    ScriptRace race("events.onStep(function() if race.step() ~= 250 then return end\n"
                    "local r = race.riders() shared.can = tostring(r[1].finish()) .. tostring(r[2].bust()) .. tostring(r[3].putBack()) end)\n"
                    "events.onFinish(function(rider) shared.finished = rider.name() .. race.timeText(rider.time()) end)", 4);
    race.run(13);
    const auto count = [&](RideEventKind kind, std::uint32_t slot) {
        return std::ranges::count_if(race.all_events, [&](const RideEvent& event) { return event.kind == kind && event.rider.index == slot; });
    };
    check(race.shared("can") == "truetruetrue", "all three can be done: " + race.shared("can"));
    check(race.rider(0).info.finished && race.shared("finished").starts_with("Rider 1") && count(RideEventKind::FINISH, 0) == 1, "the first has finished: " + race.shared("finished"));
    check(race.rider(1).info.busted && !race.rider(1).body.on_bike && count(RideEventKind::BUSTED, 1) == 1, "the second is busted and off the bike");
    check(count(RideEventKind::PUT_BACK, 2) == 1 && race.rider(2).wish == StateOrder::NONE, "the third is put back, once");
    check(race.rider(3).info.racing, "and the fourth rides on");
}

void testOnline() {
    std::printf("Online, with one who comes late\n");
    HostSettings settings = raceSettings(5);
    settings.mods = {baseMod(), luaMod("events.onRaceStart(function() for i, rider in ipairs(race.riders()) do rider.setValues({ grip = 0.5 + i * 0.1, gravity = 0.6, power = i / 2 }) end end)\n"
                            "events.onStep(function() local step, riders = race.step(), race.riders()\n"
                            "  if step % 150 == 100 then riders[1].setValues({ top_speed = 1.4, gravity = 0.8, grip = 0.9 })\n"
                            "    local x, y, z, heading = race.trackPoint((riders[1].distance() or 0) + 80)\n"
                            "    if x then race.addRider({ name = 'Bo', x = x, y = y, z = z, heading = heading, in_race = false }).setValues({ grip = 3 }) end\n"
                            "  elseif step % 150 == 0 then for _, rider in ipairs(riders) do if rider.isBesideRace() then race.removeRider(rider) break end end\n"
                            "    riders[2].putBack() end end)")};
    settings.make_scripts = makeLuaScripts;
    Session session(settings, FAR_NETWORK);
    const auto join = [&](const std::string& name) -> TestClient& {
        JoinSettings how;
        how.names = {name};
        how.mods = settings.mods;
        how.make_scripts = makeLuaScripts;
        return session.join(how);
    };
    join("Ann");
    session.idle(3);
    session.race(16);  // the check isn't to come just when somebody is added or taken away: clients hear of it a few steps later
    session.checkAgreement();
    const TestClient& bob = join("Bob");
    session.idle(3);
    session.race(10);
    session.checkAgreement();
    int changed = 0;
    for (const auto [id, rider] : bob.client->world().riders) {
        const Rider* const real = session.host().world().riders.find(id);
        changed += real != nullptr && rider.machine.values == real->machine.values && !(rider.machine.values == RiderValues{});
    }
    check(bob.client->state() == ClientState::PLAYING && changed >= 5, std::format("who comes late has the values of {} riders too", changed));
}

void testForeign() {
    std::printf("From a host that sends nonsense\n");
    ScriptRace race("", 2);
    race.run(5);
    const auto isRefused = [&](const auto& change) {
        World world = race.world;
        change(*world.riders.find(world.riders.idAt(0)));
        return !isWhole(world, *race.settings.map);
    };
    expect(isWhole(race.world, *race.settings.map), "the race itself is fine");
    expect(isRefused([](Rider& rider) { rider.machine.values.gravity = NAN; }) && isRefused([](Rider& rider) { rider.machine.values.grip = 0; }) &&
               isRefused([](Rider& rider) { rider.join_place.pos.x = INFINITY; }) && isRefused([](Rider& rider) { rider.join_place.speed = -1; }),
           "values and places that make no sense are refused");
}

}  // namespace

int main(int argument_count, char** arguments) {
    startTests(argument_count, arguments);
    testValues();
    testWild();
    testBesideRace();
    testStates();
    testOnline();
    testForeign();
    return finishTest("values_test");
}
