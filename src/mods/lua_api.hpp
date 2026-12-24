// The game's functions in Lua: race, riders, sky, content, shared, events, random, log, langText.
// Mods and the console get the same ones. docs/modding.md lists them all.
// Only for the .cpp files in this folder, as sol2 compiles slowly.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

#include "game/world.hpp"
#include "mods/lua_sandbox.hpp"
#include "mods/mod.hpp"

constexpr std::size_t MAX_SCRIPT_LOG = 4096;    // of one line
constexpr const char* CONSOLE_NAME = "console";

// What scripts can react to. The names for Lua are in lua_api.cpp.
enum class RaceEvent { RACE_START, STEP, HIT, FINISH };
constexpr std::size_t RACE_EVENT_COUNT = 4;

// One mod's part of the Lua state, or the console's.
struct ScriptMod {
    std::string id;
    ModKind kind = ModKind::GAMEPLAY;
    bool is_console = false;
    std::map<std::string, std::string> files;   // only its scripts
    LuaSandbox::Memory* memory = nullptr;
    sol::table globals;
    std::map<std::string, sol::object> modules;  // what its own files returned; null while one is loading
    int costly_errors = 0;
    bool is_off = false;
};

// Adding content works only while loading, changing the race only during it.
enum class Moment { NOTHING, LOADING, RACE };

struct EventHandler {
    ScriptMod* mod;
    sol::object function;
};

// Everything the functions work on.
struct ScriptState {
    LuaSandbox sandbox;
    std::deque<ScriptMod> mods;  // a deque, because handlers point into it
    std::array<std::vector<EventHandler>, RACE_EVENT_COUNT> handlers;
    std::unordered_map<std::uint64_t, sol::table> riders;  // each rider's table, so it is the same one every time
    // Set for the time of each call:
    World* world = nullptr;
    ScriptMod* mod = nullptr;
    Moment moment = Moment::NOTHING;
};

// Gives a mod its globals.
void addGameFunctions(ScriptState& state, ScriptMod& mod);

// The rider as scripts see it, or nil for nobody.
sol::object riderForLua(ScriptState& state, RiderId id);

// Drops the tables of riders that have left.
void forgetOldRiders(ScriptState& state);
