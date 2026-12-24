#include <bit>
#include <format>
#include <initializer_list>
#include <utility>

#include "debug/log.hpp"
#include "mods/lua_api.hpp"
#include "mods/lua_console.hpp"
#include "mods/race_scripts.hpp"

namespace {

constexpr int MAX_COSTLY_ERRORS = 3;  // then the mod is switched off, or every step would be slow
constexpr std::string_view MAIN_FILE = "main.lua";

#if OR64_DEV_TOOLS
// Of a table also what is in it, such as race.riders().
std::string describeResult(lua_State* lua, int index) {
    constexpr int MAX_SHOWN = 20;
    if (lua_type(lua, index) != LUA_TTABLE || luaL_getmetafield(lua, index, "__tostring") != LUA_TNIL) {
        return luaToText(lua, index);
    }
    std::string entries;
    int count = 0;
    for (lua_pushnil(lua); lua_next(lua, index) != 0; lua_pop(lua, 1)) {
        if (++count > MAX_SHOWN) {
            entries += ", ...";
            lua_pop(lua, 2);
            break;
        }
        const std::string name = lua_isinteger(lua, -2) ? "" : luaToText(lua, lua_gettop(lua) - 1) + " = ";
        entries += (count > 1 ? ", " : "") + name + luaToText(lua, lua_gettop(lua));
    }
    return "{ " + entries + " }";
}

// Calls the function it is given and returns what came back as one text. Lua calls this too, so
// that a result with a broken __tostring is an error in the script like any other.
int runAndDescribe(lua_State* lua) {
    lua_call(lua, 0, LUA_MULTRET);
    std::string shown;
    for (int i = 1, count = lua_gettop(lua); i <= count; i++) {
        shown += (i > 1 ? "  " : "") + describeResult(lua, i);
    }
    lua_pushlstring(lua, shown.data(), shown.size());
    return 1;
}
#endif

class LuaScripts final : public RaceScripts {
public:
    bool load(const std::vector<Mod>& mods, World& world, std::string& error) override {
        m_state = std::make_unique<ScriptState>();
        m_failures.clear();
        const Content before = world.content;
        for (const Mod& mod : mods) {
            if (const std::optional<ScriptError> problem = loadMod(mod, world)) {
                report(m_state->mods.back(), *problem);
                error = problem->text;
                world.content = before;
                m_state.reset();
                return false;
            }
        }
        return true;
    }

    void onRaceStart(World& world) override {
        if (m_state != nullptr) {
            m_state->world = &world;
            forgetOldRiders(*m_state);
        }
        send(world, RaceEvent::RACE_START, {});
    }
    void onStep(World& world) override { send(world, RaceEvent::STEP, {}); }
    void onHit(World& world, RiderId attacker, RiderId victim) override { send(world, RaceEvent::HIT, {attacker, victim}); }
    void onFinish(World& world, RiderId rider) override { send(world, RaceEvent::FINISH, {rider}); }

#if OR64_DEV_TOOLS
    std::string runLine(World& world, const std::string& line) {
        if (m_state == nullptr) {
            return "no mods are loaded";
        }
        ScriptMod& console = consoleMod();
        enter(world, console, Moment::RACE);
        lua_State* const lua = m_state->sandbox.lua().lua_state();
        const int before = lua_gettop(lua);
        lua_pushcfunction(lua, runAndDescribe);
        // A line that is a value, such as race.track(), shows it.
        std::optional<ScriptError> error = m_state->sandbox.compile(*console.memory, "return " + line, CONSOLE_NAME, console.globals);
        if (error) {
            error = m_state->sandbox.compile(*console.memory, line, CONSOLE_NAME, console.globals);
        }
        if (!error) {
            error = m_state->sandbox.call(*console.memory, 1, 1, EVENT_LIMIT);
        }
        std::string shown;
        if (error) {
            report(console, *error);
            shown = error->text;
        } else {
            shown = luaToText(lua, -1);
        }
        lua_settop(lua, before);
        leave();
        return shown;
    }
#endif

private:
    ScriptMod& addMod(const std::string& id, ModKind kind) {
        ScriptMod& mod = m_state->mods.emplace_back();
        mod.id = id;
        mod.kind = kind;
        mod.memory = &m_state->sandbox.addMemory(MAX_SCRIPT_MEMORY);
        addGameFunctions(*m_state, mod);
        return mod;
    }

    std::optional<ScriptError> loadMod(const Mod& source, World& world) {
        ScriptMod& mod = addMod(source.info.id, source.info.kind);
        for (const auto& [path, contents] : source.files) {
            if (path.ends_with(".lua")) {
                mod.files.emplace(path, contents);
            }
        }
        const auto main = mod.files.find(std::string(MAIN_FILE));
        if (main == mod.files.end()) {
            return std::nullopt;  // only pictures or words
        }
        enter(world, mod, Moment::LOADING);
        std::optional<ScriptError> error = m_state->sandbox.compile(*mod.memory, main->second, mod.id + "/" + main->first, mod.globals);
        if (!error) {
            error = m_state->sandbox.call(*mod.memory, 0, 0, LOAD_LIMIT);
        }
        leave();
        return error;
    }

    void enter(World& world, ScriptMod& mod, Moment moment) {
        m_state->world = &world;
        m_state->mod = &mod;
        m_state->moment = moment;
    }
    void leave() {
        m_state->world = nullptr;
        m_state->mod = nullptr;
        m_state->moment = Moment::NOTHING;
    }

    void send(World& world, RaceEvent event, std::initializer_list<RiderId> riders) {
        if (m_state == nullptr) {
            return;
        }
        lua_State* const lua = m_state->sandbox.lua().lua_state();
        for (const EventHandler& handler : m_state->handlers[static_cast<std::size_t>(event)]) {
            if (handler.mod->is_off) {
                continue;
            }
            enter(world, *handler.mod, Moment::RACE);
            handler.function.push(lua);
            for (const RiderId rider : riders) {
                riderForLua(*m_state, rider).push(lua);
            }
            if (const auto error = m_state->sandbox.call(*handler.mod->memory, static_cast<int>(riders.size()), 0, EVENT_LIMIT)) {
                report(*handler.mod, *error);
            }
        }
        leave();
    }

    // At once, with Lua's call stack. A script that fails in every step would fill the log, so of
    // each place only the 1st, 2nd, 4th, 8th... time.
    void report(ScriptMod& mod, const ScriptError& error) {
        const unsigned failures = ++m_failures[error.file + ":" + std::to_string(error.line)];
        if (std::has_single_bit(failures)) {
            const std::string times = failures > 1 ? std::format(" (failed here {} times)", failures) : "";
            writeLog(LOG_LEVEL_ERROR, "lua", error.file, error.line, std::format("{}: {}{}\n{}", mod.id, error.text, times, error.stack));
        }
        if (error.is_costly && ++mod.costly_errors == MAX_COSTLY_ERRORS && !mod.is_console) {
            mod.is_off = true;
            writeLog(LOG_LEVEL_ERROR, "lua", error.file, error.line,
                     mod.id + " used too much time or memory " + std::to_string(MAX_COSTLY_ERRORS) +
                         " times: its events are off until the mods are loaded again");
        }
    }

#if OR64_DEV_TOOLS
    // Made when the first line is typed. A mod could have the same ID, so it isn't found by that.
    ScriptMod& consoleMod() {
        for (ScriptMod& mod : m_state->mods) {
            if (mod.is_console) {
                return mod;
            }
        }
        ScriptMod& console = addMod(CONSOLE_NAME, ModKind::GAMEPLAY);
        console.is_console = true;
        return console;
    }
#endif

    std::unique_ptr<ScriptState> m_state;
    std::map<std::string, unsigned> m_failures;  // at each file and line
};

}  // namespace

std::unique_ptr<RaceScripts> makeLuaScripts() {
    return std::make_unique<LuaScripts>();
}

#if OR64_DEV_TOOLS
std::string runScriptLine(RaceScripts& scripts, World& world, const std::string& line) {
    auto* const lua_scripts = dynamic_cast<LuaScripts*>(&scripts);
    return lua_scripts != nullptr ? lua_scripts->runLine(world, line) : "these scripts have no console";
}
#endif
