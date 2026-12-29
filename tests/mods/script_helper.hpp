// A race with scripts, for the tests: mods written in the test itself, and what they log.
#pragma once

#include "../debug/quiet.hpp"

#include <map>
#include <memory>
#include <string>
#include <vector>

#include "../check_test.hpp"
#include "../game/made_up_world.hpp"
#include "debug/log.hpp"
#include "game/world.hpp"
#include "mods/lua_console.hpp"
#include "mods/race_scripts.hpp"

inline std::vector<std::string> g_log;  // every line of the category "lua"

inline Mod makeMod(const std::string& id, const std::string& main, std::map<std::string, std::string> more = {}) {
    Mod mod;
    mod.info.id = id;
    mod.info.version = 1;
    mod.name = id;
    mod.files = std::move(more);
    mod.files["main.lua"] = main;
    return mod;
}

inline void startTest() {
    keepErrorsQuiet();
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    addLogListener([](const LogRecord& record) {
        if (record.category == "lua") {
            g_log.emplace_back(record.message);
        }
    });
}

inline bool contains(const std::string& text, const std::string& part) {
    return text.find(part) != std::string::npos;
}

inline int countLogged(const std::string& part) {
    int count = 0;
    for (const std::string& line : g_log) {
        count += contains(line, part) ? 1 : 0;
    }
    return count;
}

// The log only counts a line that comes again within a second. Enough other lines make it forget
// what earlier tests logged.
inline void forgetLog() {
    static int s_line = 0;
    for (int i = 0; i < 64; i++) {
        writeLog(LOG_LEVEL_DEBUG, "filler", "", 0, std::to_string(s_line++));
    }
    g_log.clear();
}

inline Content scriptContent() {
    Content content;
    BikeKind bike = madeUpContent().bikes[0].value;
    bike.name_key = "bike";
    content.bikes.add(*TextId::parse("base:starter"), bike);
    content.riders = madeUpContent().riders;
    content.road_map = madeUpContent().road_map;
    for (const auto& [id, profile] : madeUpContent().riders.profiles) {
        content.riders.profiles.find(id)->bike = *TextId::parse("base:starter");
    }
    for (const char* track : {"base:track_1", "base:track_7"}) {
        content.tracks.add(*TextId::parse(track), {"track", madeUpContent().tracks[0].value.path});
    }
    return content;
}

struct TestRace {
    World world;
    std::unique_ptr<RaceScripts> scripts = makeLuaScripts();
    std::string error;
    RiderId axle;
    RiderId crank;

    // With a bike, two tracks and two riders. Look at `error` to see whether it loaded.
    explicit TestRace(std::vector<Mod> mods) {
        forgetLog();
        world.content = scriptContent();
        mods.insert(mods.begin(), makeMod("base", ""));
        if (!scripts->load(mods, world, error)) {
            return;
        }
        startRace(world, *TextId::parse("base:track_1"));
        axle = addRider(world, "Axle", *TextId::parse("base:starter"), RiderControl::PLAYER);
        crank = addRider(world, "Crank", *TextId::parse("base:starter"), RiderControl::COMPUTER);
        for (auto [id, rider] : world.riders) {
            rider.machine.max_health = rider.machine.health = 100;  // as after the first step
        }
        scripts->onRaceStart(world);
    }
    explicit TestRace(const std::string& main) : TestRace(std::vector<Mod>{makeMod("test_mod", main)}) {}

    float health(RiderId id) { return healthOf(*world.riders.find(id)); }
};

inline void expectText(const std::string& found, const std::string& wanted, const char* what) {
    const bool is_right = wanted.empty() ? found.empty() : contains(found, wanted);
    expect(is_right, what);
    if (!is_right) {
        std::printf("      wanted: %s\n      got:    %s\n", wanted.c_str(), found.c_str());
    }
}

// Runs the code in onRaceStart. Without `wanted` it must work, else fail with that in the log.
inline void expectInRace(const std::string& code, const std::string& wanted) {
    const TestRace race("events.onRaceStart(function() " + code + "\nend)");
    std::string log;
    for (const std::string& line : g_log) {
        log += line;
    }
    expectText(race.error + log, wanted, code.substr(0, 110).c_str());
}

// Runs the code while the mod loads.
inline void expectWhileLoading(const std::string& code, const std::string& wanted) {
    const TestRace race(code);
    expectText(race.error, wanted, code.substr(0, 110).c_str());
}
