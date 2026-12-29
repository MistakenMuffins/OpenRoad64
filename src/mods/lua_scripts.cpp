#include <algorithm>
#include <format>
#include <initializer_list>
#include <type_traits>
#include <utility>

#include "debug/log.hpp"
#include "mods/lua_api.hpp"
#include "mods/lua_console.hpp"
#include "mods/lua_objects.hpp"
#include "mods/lua_people.hpp"
#include "mods/lua_police.hpp"
#include "mods/lua_vehicles.hpp"
#include "mods/mod_saves.hpp"
#include "mods/race_scripts.hpp"

namespace {

constexpr const char* MAIN_FILE = "main.lua";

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
    LuaScripts() = default;
    LuaScripts(const LuaScripts&) = delete;
    LuaScripts& operator=(const LuaScripts&) = delete;
    ~LuaScripts() override {
        if (m_has_run) {
            writeModSaves(true);
        }
    }

    bool load(const std::vector<Mod>& mods, World& world, std::string& error) override {
        m_state = std::make_unique<ScriptState>();
        m_state->loading = mods;
        const Content before = world.content;
        takeOptions(*m_state, mods);
        world.content.mod_options.clear();
        for (const auto& [name, option] : m_state->options) {
            if (!option.is_personal) {
                world.content.mod_options.emplace(name, option.value);
            }
        }
        world.content.mod_inputs.clear();
        for (const Mod& mod : mods) {
            for (const ModInput& input : mod.inputs) {
                world.content.mod_inputs.push_back(*TextId::parse(mod.info.id + ":" + input.id));
            }
        }
        if (world.content.mod_inputs.size() > MAX_MOD_INPUTS) {
            error = "the mods have more than " + std::to_string(MAX_MOD_INPUTS) + " inputs";
            world.content = before;
            m_state.reset();
            return false;
        }
        for (const Mod& mod : mods) {
            if (const std::optional<ScriptError> problem = loadMod(mod, world)) {
                report(m_state->mods.back(), *problem);
                error = problem->text;
                world.content = before;
                m_state.reset();
                return false;
            }
        }
        m_state->loading = {};
        return true;
    }

    bool wantsEvents() const override {
        return m_state != nullptr && std::ranges::any_of(m_state->handlers, [](const auto& handlers) { return !handlers.empty(); });
    }

    void onRaceStart(World& world) override {
        if (m_state != nullptr) {
            m_state->world = &world;
            forgetOldRiders(*m_state);
        }
        m_has_run = true;
        send(world, RaceEvent::RACE_START, {});
    }
    void onStep(World& world) override {
        // People, vehicles and objects come and go all the time.
        constexpr std::size_t FEW = 200;
        if (m_state != nullptr && m_state->people.tables.size() + m_state->vehicles.tables.size() + m_state->objects.tables.size() > (world.people.size() + world.vehicles.size() + world.objects.size()) * 2 + FEW) {
            m_state->world = &world;
            forgetOldRiders(*m_state);
        }
        send(world, RaceEvent::STEP, {});
        writeModSaves(false);
    }
    void onHit(World& world, RiderId attacker, RiderId victim) override { send(world, RaceEvent::HIT, {attacker, victim}); }
    void onBlow(World& world, const RideEvent& blow) override { sendRideEvent(world, RaceEvent::BLOW, blow); }
    void onPickup(World& world, const RideEvent& pickup) override { sendRideEvent(world, RaceEvent::PICKUP, pickup); }
    void onPersonHit(World& world, const RideEvent& hit) override { sendRideEvent(world, RaceEvent::PERSON_HIT, hit); }
    void onVehicleHit(World& world, const VehicleHit& hit) override {
        send(world, RaceEvent::VEHICLE_HIT, [&](lua_State* lua) {
            vehicleHitForLua(*m_state, hit).push(lua);
            return 1;
        });
    }
    void onObjectHit(World& world, const ObjectHit& hit) override {
        send(world, RaceEvent::OBJECT_HIT, [&](lua_State* lua) {
            objectHitForLua(*m_state, hit).push(lua);
            return 1;
        });
    }
    bool watchesAllInZones() const override {
        constexpr RaceEvent EVENTS[] = {RaceEvent::ZONE_ENTER, RaceEvent::ZONE_LEAVE};
        return m_state != nullptr && std::ranges::any_of(EVENTS, [this](RaceEvent event) { return std::ranges::any_of(m_state->handlers[static_cast<std::size_t>(event)], &EventHandler::wants_all); });
    }
    void onFinish(World& world, RiderId rider) override { send(world, RaceEvent::FINISH, {rider}); }
    void onZone(World& world, const Zone& zone, const ZoneEvent& event) override {
        send(world, event.enters ? RaceEvent::ZONE_ENTER : RaceEvent::ZONE_LEAVE, [&](lua_State* lua) {
            m_state->sandbox.lua().create_table_with("zone", zone.id.text(), "rider", riderForLua(*m_state, event.rider), "vehicle", vehicleForLua(*m_state, event.vehicle), "person",
                                                     personForLua(*m_state, event.person), "object", objectForLua(*m_state, event.object)).push(lua);
            return 1;
        }, !event.rider);
    }

    void onPolice(World& world, const PoliceEvent& event) override {
        constexpr RaceEvent KINDS[] = {RaceEvent::POLICE_SIGHT, RaceEvent::CHASE_START, RaceEvent::CHASE_END};
        send(world, KINDS[static_cast<std::size_t>(event.kind)], [&](lua_State* lua) {
            policeEventForLua(*m_state, event).push(lua);
            return 1;
        });
    }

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
    std::optional<ScriptError> loadMod(const Mod& source, World& world) {
        ScriptMod& mod = addScriptMod(*m_state, source.info.id, source.info.kind);
        enter(world, mod, Moment::LOADING);
        const std::optional<ScriptError> error = loadScripts(*m_state, mod, source, MAIN_FILE);
        leave();
        return error;
    }

    void enter(World& world, ScriptMod& mod, Moment moment) {
        m_state->world = m_state->changeable = &world;
        m_state->mod = &mod;
        m_state->moment = moment;
    }
    void leave() {
        m_state->world = m_state->changeable = nullptr;
        m_state->mod = nullptr;
        m_state->moment = Moment::NOTHING;
    }

    void send(World& world, RaceEvent event, std::initializer_list<RiderId> riders) {
        send(world, event, [&](lua_State* lua) {
            for (const RiderId rider : riders) {
                riderForLua(*m_state, rider).push(lua);
            }
            return static_cast<int>(riders.size());
        });
    }

    // Each mod gets a table of its own, so that none sees what another did to it.
    void sendRideEvent(World& world, RaceEvent event, const RideEvent& what) {
        send(world, event, [&](lua_State* lua) {
            rideEventForLua(*m_state, what).push(lua);
            return 1;
        });
    }

    // `pushArguments` puts them on Lua's stack and returns how many there are. `is_only_for_all`: only for handlers with EventHandler::wants_all.
    template <typename Push>
        requires std::is_invocable_r_v<int, Push, lua_State*>
    void send(World& world, RaceEvent event, const Push& pushArguments, bool is_only_for_all = false) {
        if (m_state == nullptr) {
            return;
        }
        lua_State* const lua = m_state->sandbox.lua().lua_state();
        for (const EventHandler& handler : m_state->handlers[static_cast<std::size_t>(event)]) {
            if (handler.mod->is_off || (is_only_for_all && !handler.wants_all)) {
                continue;
            }
            enter(world, *handler.mod, Moment::RACE);
            handler.function.push(lua);
            const int count = pushArguments(lua);
            if (const auto error = m_state->sandbox.call(*handler.mod->memory, count, 0, EVENT_LIMIT)) {
                report(*handler.mod, *error);
            }
        }
        leave();
    }

    // Not if it was another mod that this one had called: that is in the log already.
    void report(ScriptMod& mod, const ScriptError& error) {
        if (std::exchange(m_state->stopped_in, nullptr) == nullptr) {
            reportScriptError(*m_state, mod, error);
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
        ScriptMod& console = addScriptMod(*m_state, CONSOLE_NAME, ModKind::GAMEPLAY);
        console.is_console = true;
        return console;
    }
#endif

    std::unique_ptr<ScriptState> m_state;
    bool m_has_run = false;  // not only to fill the content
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
