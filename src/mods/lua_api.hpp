// The game's functions in Lua: race, riders, sky, content, shared, events, random, log, langText.
// Mods and the console get the same ones, and so does ui.lua, which can only look at the race with them; what else that has
// is in ui_api.hpp. docs/modding.md lists them all.
// Only for the .cpp files in this folder, as sol2 compiles slowly.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <initializer_list>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

#include "game/physics/ride.hpp"
#include "game/world.hpp"
#include "mods/lua_args.hpp"
#include "mods/lua_sandbox.hpp"
#include "mods/mod.hpp"

constexpr std::size_t MAX_SCRIPT_LOG = 4096;    // of one line
constexpr const char* CONSOLE_NAME = "console";

// What scripts can react to. The names for Lua are in lua_api.cpp.
enum class RaceEvent { RACE_START, STEP, HIT, BLOW, PICKUP, FINISH, ZONE_ENTER, ZONE_LEAVE, RIDE, RACE_END, PERSON_HIT, POLICE_SIGHT, CHASE_START, CHASE_END, VEHICLE_HIT, OBJECT_HIT };
constexpr std::size_t RACE_EVENT_COUNT = 16;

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

// Which functions work now. Adding content works only while loading, changing the race only in its events.
enum class Moment {
    NOTHING,
    LOADING,
    RACE,
    // Only for ui.lua, with or without a race:
    SHOWING,  // it makes a part of the picture
    INPUT,    // the player did something in a menu
};

struct EventHandler {
    ScriptMod* mod;
    sol::object function;
    bool wants_all = false;  // of zones: also hears of vehicles, people and objects
};

// What ui.lua's functions for sounds and music need of the program.
struct ProgramSound {
    std::function<bool(const std::string& name)> play_page;  // of the pages, such as "notice"; false if there is none
    std::function<std::string()> song;                       // the ID of the one that plays; empty: none
    std::function<void()> next_song;
};

struct KnownOption {
    OptionValue value;
    bool is_personal = false;
};

// The tables of all people, vehicles or objects that a script has asked for: see lua_things.hpp.
struct LuaThings {
    std::unordered_map<std::uint64_t, sol::table> tables;
    std::unordered_map<const void*, std::uint64_t> keys;
};

// Everything the functions work on.
struct ScriptState {
    LuaSandbox sandbox;
    std::deque<ScriptMod> mods;  // a deque, because handlers point into it
    std::array<std::vector<EventHandler>, RACE_EVENT_COUNT> handlers;
    std::unordered_map<std::uint64_t, sol::table> riders;  // each rider's table, so it is the same one every time
    std::map<std::string, unsigned> failures;              // at each file and line
    std::map<TextId, KnownOption> options;                 // of all mods
    std::set<TextId> playable;                             // the mods' sounds, groups of them, songs and effects
    Cues own_cues;                                         // of ui.lua, for this PC alone
    ProgramSound program_sound;                            // the same
    std::map<TextId, EventHandler> offers;                 // what mods.offer() was given
    std::map<TextId, std::vector<EventHandler>> mod_events;  // the same of events.on()
    std::unordered_map<const void*, RiderId> rider_tables;  // whose each of those in `riders` is
    std::vector<ScriptMod*> callers;                       // while a mod runs that others have called: those, the first one first
    ScriptMod* stopped_in = nullptr;                       // the time was up in that one, which was called by the one that ran
    LuaThings people, vehicles, objects;
    bool is_ui = false;                                    // these are the mods' ui.lua
    std::vector<RiderId> own_riders;                       // of this PC's players; only ui.lua knows them
    // Set for the time of each call:
    const World* world = nullptr;  // ui.lua has none while there is no race
    World* changeable = nullptr;   // the same one; null for ui.lua
    ScriptMod* mod = nullptr;
    Moment moment = Moment::NOTHING;
    std::span<const Mod> loading;  // all mods in their order, while they load
};

struct GameFunction {
    const char* module;  // the table it is in; empty for none
    const char* name;
    int (*run)(ScriptState&, const Args&);
};
// One of a rider's. Only one of the functions is there, and in isInRace none.
struct RiderFunction {
    const char* name;
    int (*read)(const World&, const Rider&, const Args&);
    int (*change)(World&, Rider&, const Args&) = nullptr;
    int (*read_others)(ScriptState&, const Rider&, const Args&) = nullptr;  // that gives other riders, or a list, or needs to know the mod
    bool has_value = false;  // it reads something that it is given a name of
    int (*change_others)(ScriptState&, World&, Rider&, const Args&) = nullptr;  // that is given others
};
// The same for a person or a vehicle; `key` is their ID, see lua_things.hpp. Each checks by itself that they are still there.
struct ThingFunction {
    const char* name;
    int (*run)(ScriptState&, std::uint64_t key, const Args&);
};
// Adds these to a mod's globals; every module becomes a table that scripts can't change. The lists have to stay, and a module
// has to be in one call with all its functions.
void addModules(ScriptState& state, ScriptMod& mod, std::initializer_list<std::span<const GameFunction>> lists);

// For the functions of `events` that take one. Gives 0, as they do.
int addHandler(ScriptState& state, const Args& args, RaceEvent event);

// --- The mods in a state ---

// With its own memory and globals.
ScriptMod& addScriptMod(ScriptState& state, const std::string& id, ModKind kind);
// Before any of them is loaded, as one can read another's options.
void takeOptions(ScriptState& state, std::span<const Mod> mods);
// Takes over its scripts and runs one of them, if it has that. Set the state's `world` before.
std::optional<ScriptError> loadScripts(ScriptState& state, ScriptMod& mod, const Mod& source, const std::string& main_file);
// In the log at once, with Lua's call stack. A script that fails in every step or picture would fill it, so of each place
// only the 1st, 2nd, 4th, 8th... time.
void logScriptError(ScriptState& state, const ScriptMod& mod, const ScriptError& error);

// The same, and switches off a mod that uses too much time or memory again and again.
void reportScriptError(ScriptState& state, ScriptMod& mod, const ScriptError& error);

// The rider as scripts see it, or nil for nobody.
sol::object riderForLua(ScriptState& state, RiderId id);
// `event` with what goes for every kind of it, and `weapon`, `move` and so on where it has one.
sol::table rideEventForLua(ScriptState& state, const RideEvent& event);
sol::table ridersForLua(ScriptState& state, std::span<const RiderId> ids);

// Nobody if it isn't one.
RiderId riderFromLua(const ScriptState& state, const sol::object& given);

// The race for a function that only looks at it: an error if there is none now.
const World& raceFor(const ScriptState& state, const CallName& call);
// The race for a function that changes it: an error if that isn't possible now, or not for this mod.
World& raceToChange(const ScriptState& state, const CallName& call);

// What the mods add, for a function that adds something: an error if it is too late for that.
Content& contentToChange(const ScriptState& state, const CallName& call);
// The first value: an ID for something that the mod adds.
TextId readNewId(const ScriptState& state, const Args& args);
// One of the game's models, or a .glb file of this mod or of one that it needs. Such a file is looked at now, so that its mistakes are
// told here and not in the race. Gives how large it is; nothing for one of the game's if the content doesn't know.
std::optional<ModelBox> expectModel(ScriptState& state, const CallName& call, const TextId& model);

// Drops the tables of riders that have left.
void forgetOldRiders(ScriptState& state);
