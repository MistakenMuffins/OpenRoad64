// Three small mods at once, in every order and without each other: they put animations into the same groups, offer functions, answer
// each other's events and draw. Alone and online.
#include "session.hpp"

#include <algorithm>
#include <cstdio>
#include <format>

#include "../moving_glb.hpp"
#include "../road_input.hpp"
#include "debug/log.hpp"
#include "game/race/race_step.hpp"
#include "mods/mod_archive.hpp"
#include "mods/race_scripts.hpp"
#include "mods/ui_scripts.hpp"
#include "net/script_steps.hpp"
#include "net/world_parts.hpp"

namespace {

constexpr int RATE = 25;
const std::vector<std::string> IDS = {"bell", "drum", "horn"};

std::vector<std::string> g_problems;

// The same script for each: it knows the others by their names only, and works without them. In every second it calls the others'
// `count`, and once in two seconds tells of a beat, which the others answer with an `echo`.
constexpr const char* MAIN = R"lua(
    local ME, OTHERS = "@", { "bell", "drum", "horn" }
    content.addAnimation(ME .. ":wave", { animation = ME .. ":anim_wave" })
    content.addToGroup("base:rider_taunts", ME .. ":wave")
    content.addToGroup("band:joy", ME .. ":wave", { weight = 2 })

    local beats, heard, answered, asked = 0, 0, 0, 0
    mods.offer("count", function(rider, add)
        assert(rider.isInRace())
        return beats + add, { by = ME }
    end)
    mods.offer("fails", function() error("this one never works") end)

    events.onRaceStart(function() beats, heard, answered, asked = 0, 0, 0, 0 end)
    for _, id in ipairs(OTHERS) do
        events.on(id .. ":beat", function(news)
            heard = heard + 1
            news.number = -1  -- a copy: nobody else sees that
            if id ~= ME then events.send(ME .. ":echo", { to = id }) end
        end)
        events.on(id .. ":echo", function(news)
            assert(news.to ~= id)
            if news.to == ME then answered = answered + 1 end
        end)
    end

    events.onStep(function()
        local rider = race.riders()[1]
        if race.step() % 25 == 0 then
            for _, id in ipairs(OTHERS) do
                local other = mods.get(id)
                if other and id ~= ME then
                    local count, more = other.count(rider, 1000)
                    assert(count >= 1000 and more.by == id and other.nothing == nil)
                    asked = asked + 1
                end
            end
            rider.playFrom("band:joy")
        end
        if race.step() % 50 == 0 then
            beats = beats + 1
            events.send(ME .. ":beat", { rider = rider, number = beats })
        end
        shared.beats, shared.heard, shared.answered, shared.asked = beats, heard, answered, asked
    end)
)lua";
constexpr const char* UI = R"lua(
    local ME = "@"
    mods.offer("row", function() return ME end)
    hud.add(ME .. ":beats", function(view)
        local row, drum = 0, mods.get("drum")
        assert(not drum or drum.row() == "drum")
        for i, id in ipairs({ "bell", "drum", "horn" }) do row = id == ME and i or row end
        draw.text(ME .. " " .. (shared.beats or 0), 10, 60 + 12 * row, { size = 8, shadow = true })
    end)
    world.addDrawing(ME .. ":mark", function(view)
        local x, y, z = draw.placeOf(view.rider)
        if x then draw.line(x, y, z, x, y, z + 3, { width = 0.1 }) end
    end)
)lua";

std::string scriptOf(std::string script, const std::string& id) {
    for (std::size_t at = script.find('@'); at != std::string::npos; at = script.find('@')) {
        script.replace(at, 1, id);
    }
    return script;
}

Mod makeOne(const std::string& id) {
    Mod mod = testMod(id, 1, "");
    mod.files["main.lua"] = scriptOf(MAIN, id);
    mod.files["ui.lua"] = scriptOf(UI, id);
    mod.files["anims/anim_wave.glb"] = movingGlb({{"torso", -1, {}, 0}, {"right_upper_arm", 0, {}, 0}}, "right_upper_arm");
    return unpackMod(packMod(mod)).value();
}

std::string namesOf(const std::vector<Mod>& mods) {
    std::string names;
    for (const Mod& mod : mods) {
        names += (names.empty() ? "" : ", ") + mod.info.id;
    }
    return names;
}

int sharedOf(const World& world, const std::string& mod, const char* name) {
    const auto found = world.shared_values.find(*TextId::parse(mod + ":" + name));
    const double* const number = found != world.shared_values.end() ? std::get_if<double>(&found->second) : nullptr;
    return number != nullptr ? static_cast<int>(*number) : -1;
}

void expectNoProblems(const std::string& what) {
    for (const std::string& problem : g_problems) {
        check(false, problem);
    }
    check(g_problems.empty(), what + ": no error and no warning");
    g_problems.clear();
}

// Each has beaten so often, heard everybody's beats, got an answer from each of the others, and asked each of them in every second.
bool haveAllTalked(const World& world, const std::vector<Mod>& mods, int beats) {
    const int count = static_cast<int>(mods.size());
    return std::ranges::all_of(mods, [&](const Mod& mod) {
        const int own = sharedOf(world, mod.info.id, "beats");
        return own >= beats && std::abs(sharedOf(world, mod.info.id, "heard") - own * count) <= count &&
               std::abs(sharedOf(world, mod.info.id, "answered") - own * (count - 1)) <= count && sharedOf(world, mod.info.id, "asked") >= own * 2 * (count - 1) - count;
    });
}

void testAlone(const std::vector<Mod>& mods) {
    World world;
    world.content = madeUpContent();
    world.content.map = &madeUpMap();
    world.rules.computer_riders.count = 3;
    const std::unique_ptr<RaceScripts> scripts = makeLuaScripts();
    std::string error;
    const bool is_loaded = scripts->load(mods, world, error);
    check(is_loaded, namesOf(mods) + " load " + error);
    const auto& groups = world.content.gestures.groups;
    const auto joy = groups.find(*TextId::parse("band:joy"));
    const bool are_all_in = joy != groups.end() && joy->second.size() == mods.size();
    expect(are_all_in, "all are in the same group");
    if (!is_loaded || !startRace(world, LONG_TRACK)) {
        expect(false, "a race");
        return;
    }
    const RiderId ann = addRider(world, "Ann", SPORT_BIKE, RiderControl::PLAYER);
    const std::unique_ptr<UiScripts> ui = makeUiScripts();
    std::vector<std::string> problems;
    ui->load(mods, problems);
    std::ranges::copy(problems, std::back_inserter(g_problems));
    ui->setRace(&world, {&ann, 1});

    ScriptSteps steps;
    steps.raceBegins();
    for (int i = 0; i < 20 * RATE; i++) {
        std::vector<RiderInput> inputs(world.riders.slotCount());
        inputs[ann.index] = roadInput(world, *world.riders.find(ann), 0);
        std::vector<RideEvent> now;
        stepRace(world, madeUpMap(), inputs, now);
        steps.run(*scripts, world, {}, now);
        tidyWorld(world);
    }
    expect(haveAllTalked(world, mods, 9), "each has talked with all others that are there");

    UiView view;
    view.rider = ann;
    const PicturePlaces places = {.rider = [&](RiderId id) { return std::optional(world.riders.find(id)->machine.body.pos); }, .person = {}, .vehicle = {}, .object = {}};
    WorldEye eye;
    expect(ui->drawHud(view, false).size() == mods.size() && ui->drawWorld(view, eye, places).lines.size() == mods.size(), "each draws its own");
    expectNoProblems(namesOf(mods));
}

// The joiner has them in another order, but the host's counts.
void testOnline(const std::vector<Mod>& hosts, const std::vector<Mod>& joiners) {
    std::puts("Online:");
    HostSettings settings = raceSettings(3);
    settings.mods = hosts;
    settings.make_scripts = makeLuaScripts;
    Session session(settings, GOOD_NETWORK);
    for (const char* const name : {"Host", "Bob"}) {
        const bool is_host = session.clients().empty();
        JoinSettings how;
        how.names = {name};
        how.mods = is_host ? hosts : joiners;
        how.make_scripts = makeLuaScripts;
        how.network = is_host ? GOOD_NETWORK : FAR_NETWORK;
        session.join(std::move(how));
    }
    session.race(40);
    session.checkAgreement();
    std::vector<Mod> three = hosts;
    std::erase_if(three, [](const Mod& mod) { return mod.info.id == "base"; });
    expect(haveAllTalked(session.host().world(), three, 15) && haveAllTalked(session.client(1).world(), three, 15), "they have talked, and the joiner sees it");
    expectNoProblems("online");
}

}  // namespace

int main(int argument_count, char** arguments) {
    startTests(argument_count, arguments);
    addLogListener([](const LogRecord& record) {
        if (record.category == "lua" || record.level >= LOG_LEVEL_WARNING) {
            g_problems.push_back("log: " + std::string(record.message));
        }
    });
    for (unsigned set = 1; set < 8; set++) {
        std::vector<std::string> ids;
        for (unsigned i = 0; i < IDS.size(); i++) {
            if ((set >> i & 1) != 0) {
                ids.push_back(IDS[i]);
            }
        }
        do {
            std::vector<Mod> mods;
            std::ranges::transform(ids, std::back_inserter(mods), makeOne);
            testAlone(mods);
        } while (std::ranges::next_permutation(ids).found);
    }
    testOnline({baseMod(), makeOne("horn"), makeOne("bell"), makeOne("drum")}, {baseMod(), makeOne("drum"), makeOne("horn"), makeOne("bell")});
    return finishTest("three_mods_test");
}
