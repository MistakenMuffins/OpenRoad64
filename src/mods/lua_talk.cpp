#include "mods/lua_talk.hpp"

#include <algorithm>
#include <utility>

#include "mods/lua_enum.hpp"

namespace {

constexpr int DEEPEST_TABLE = 32;
constexpr std::int64_t STEPS_PER_COPY = 10;

// "my_mod:arrived", or only "arrived" for the script's own mod.
TextId fullName(const ScriptState& state, const Args& args, const char* what) {
    const std::string name = toText(args.call(), what, args[0]);
    std::optional<TextId> id = TextId::parse(name);
    id = id ? id : TextId::parse(state.mod->id + ":" + name);
    if (!id) {
        fail("{} needs {} of small letters, digits and '_', got {}", args.call().text(), what, describe(args[0]));
    }
    return *id;
}

void expectOwn(const ScriptState& state, const Args& args, const TextId& id) {
    if (id.mod() != state.mod->id && !state.mod->is_console) {
        fail("{}: '{}' belongs to another mod", args.call().text(), id.text());
    }
}

void expectLoading(const ScriptState& state, const Args& args) {
    if (state.moment != Moment::LOADING && !state.mod->is_console) {
        fail("{} only works while the mod loads", args.call().text());
    }
}

// Puts a copy of the value at `index` on the stack. The new tables belong to the mod whose memory is in use.
void pushCopy(ScriptState& state, lua_State* lua, int index, const std::string& call, int depth = 0) {
    index = lua_absindex(lua, index);
    luaL_checkstack(lua, 4, "too many values");
    state.sandbox.useSteps(STEPS_PER_COPY);
    const int type = lua_type(lua, index);
    const bool is_rider = type == LUA_TTABLE && state.rider_tables.contains(lua_topointer(lua, index));
    if (type == LUA_TNIL || type == LUA_TBOOLEAN || type == LUA_TNUMBER || type == LUA_TSTRING || is_rider) {
        lua_pushvalue(lua, index);
        return;
    }
    if (type != LUA_TTABLE || lua_getmetatable(lua, index) != 0) {
        fail("{}: only numbers, texts, true, false, riders and plain tables of them go to another mod, not a {}", call, type == LUA_TTABLE ? "table with a metatable" : lua_typename(lua, type));
    }
    if (depth >= DEEPEST_TABLE) {
        fail("{}: a table can't go to another mod if it is in itself, or {} deep", call, DEEPEST_TABLE);
    }
    lua_createtable(lua, static_cast<int>(std::min<lua_Unsigned>(lua_rawlen(lua, index), 4096)), 0);
    for (lua_pushnil(lua); lua_next(lua, index) != 0; lua_pop(lua, 1)) {
        const int key = lua_type(lua, -2);
        if (key != LUA_TNUMBER && key != LUA_TSTRING && key != LUA_TBOOLEAN) {
            fail("{}: the names in a table that goes to another mod have to be numbers or texts", call);
        }
        lua_pushvalue(lua, -2);
        pushCopy(state, lua, -2, call, depth + 1);
        lua_rawset(lua, -5);
    }
}

// Lets a function of another mod run inside the call that goes on, as that mod. The function is on the stack with `arguments`
// below the top, all of them already the other mod's. False if it failed: then the log has it under that mod's name, nothing is left
// on the stack, and the one who called goes on.
bool runAs(ScriptState& state, ScriptMod& mod, int arguments, int results) {
    class Turn {
    public:
        Turn(ScriptState& state, ScriptMod& mod) : m_state(state), m_before(std::exchange(state.mod, &mod)) { state.callers.push_back(m_before); }
        ~Turn() {
            m_state.callers.pop_back();
            m_state.mod = m_before;
        }
        Turn(const Turn&) = delete;
        Turn& operator=(const Turn&) = delete;

    private:
        ScriptState& m_state;
        ScriptMod* m_before;
    };
    std::optional<ScriptError> error;
    {
        const Turn turn(state, mod);
        error = state.sandbox.callInside(*mod.memory, arguments, results);
    }
    if (!error) {
        return true;
    }
    if (state.stopped_in == nullptr) {
        reportScriptError(state, mod, *error);
        state.stopped_in = state.sandbox.isStopped() ? &mod : nullptr;
    }
    state.sandbox.useSteps(0);  // if the time is up, it is for everybody
    return false;
}

void expectNotTooDeep(const ScriptState& state, const std::string& call) {
    if (state.callers.size() < MOST_CALLS_DEEP) {
        return;
    }
    std::string chain;
    for (std::size_t i = state.callers.size() - 4; i < state.callers.size(); i++) {
        chain += state.callers[i]->id + " > ";
    }
    fail("{}: the mods call each other in a circle, {} deep: ... {}{}", call, MOST_CALLS_DEEP, chain, state.mod->id);
}

// Pushes the function, then copies of so many values from `first` on.
void pushCall(ScriptState& state, lua_State* lua, const EventHandler& handler, int first, int count, const std::string& call) {
    luaL_checkstack(lua, count + 8, "too many values");
    const LuaSandbox::Owner owner(state.sandbox, *handler.mod->memory);
    handler.function.push(lua);
    for (int i = 0; i < count; i++) {
        pushCopy(state, lua, first + i, call);
    }
}

int callOffered(lua_State* lua) {
    return runForLua(lua, [lua] {
        ScriptState& state = *static_cast<ScriptState*>(lua_touserdata(lua, lua_upvalueindex(1)));
        const auto& [name, offer] = *static_cast<const std::pair<const TextId, EventHandler>*>(lua_touserdata(lua, lua_upvalueindex(2)));
        const std::string module(name.mod());
        const std::string function = name.text().substr(module.size() + 1);
        const Args args(lua, module.c_str(), function.c_str());
        if (offer.mod->is_off) {
            return 0;
        }
        const std::string call = args.call().text();
        expectNotTooDeep(state, call);
        const int top = lua_gettop(lua);
        pushCall(state, lua, offer, top - args.count() + 1, args.count(), call);
        if (!runAs(state, *offer.mod, args.count(), LUA_MULTRET)) {
            return 0;
        }
        const int results = lua_gettop(lua) - top;
        luaL_checkstack(lua, results + 8, "too many values");
        for (int i = 1; i <= results; i++) {
            pushCopy(state, lua, top + i, call);
        }
        return results;
    });
}

bool isThere(const ScriptState& state, const std::string& id) {
    const auto loaded = std::ranges::find_if(state.mods, [&id](const ScriptMod& mod) { return mod.id == id && !mod.is_console; });
    return loaded != state.mods.end() ? !loaded->is_off : std::ranges::any_of(state.loading, [&id](const Mod& mod) { return mod.info.id == id; });
}

}  // namespace

int modsOffer(ScriptState& state, const Args& args) {
    expectLoading(state, args);
    args.expectCount(2);
    const TextId id = fullName(state, args, "a name");
    expectOwn(state, args, id);
    expectFunction(args.call(), args[1]);
    if (!state.offers.emplace(id, EventHandler{state.mod, args[1]}).second) {
        fail("{}: '{}' is offered already", args.call().text(), id.text());
    }
    return 0;
}

// A table with the functions that the other mod offers. They are looked up when they are used, so it may still be loading.
int modsGet(ScriptState& state, const Args& args) {
    const std::string mod = toText(args.call(), "a mod's ID", args.only());
    if (!isThere(state, mod)) {
        return giveBack(args, sol::lua_nil);
    }
    sol::state_view lua(args.lua());
    const sol::object missing = sol::make_object(lua, sol::as_function([&state, mod](sol::table functions, const sol::object& name) -> sol::object {
        const std::optional<TextId> id = name.get_type() == sol::type::string ? TextId::parse(mod + ":" + name.as<std::string>()) : std::nullopt;
        const auto offer = id ? state.offers.find(*id) : state.offers.end();
        lua_State* const raw = functions.lua_state();
        if (offer == state.offers.end()) {
            return sol::make_object(raw, sol::lua_nil);
        }
        lua_pushlightuserdata(raw, &state);
        lua_pushlightuserdata(raw, &*offer);
        lua_pushcclosure(raw, callOffered, 2);
        const sol::object made(raw, -1);
        lua_pop(raw, 1);
        functions.raw_set(name, made);
        return made;
    }));
    return giveBack(args, strictTable(lua, mod, lua.create_table(), missing));
}

int eventsOn(ScriptState& state, const Args& args) {
    expectLoading(state, args);
    args.expectCount(2);
    const TextId id = fullName(state, args, "an event's name");
    expectFunction(args.call(), args[1]);
    state.mod_events[id].push_back({state.mod, args[1]});
    return 0;
}

int eventsSend(ScriptState& state, const Args& args) {
    if (state.moment == Moment::LOADING) {
        fail("{} doesn't work while the mods load, as not all of them listen yet", args.call().text());
    }
    if (args.count() != 1) {
        args.expectCount(2);
    }
    const TextId id = fullName(state, args, "an event's name");
    expectOwn(state, args, id);
    const auto found = state.mod_events.find(id);
    if (found == state.mod_events.end()) {
        return 0;
    }
    const std::string call = args.call().text() + "('" + id.text() + "')";
    expectNotTooDeep(state, call);
    lua_State* const lua = args.lua();
    const int data = lua_gettop(lua);
    // Each gets a copy of its own, so that none sees what another did to it.
    for (std::size_t i = 0; i < found->second.size(); i++) {
        const EventHandler& handler = found->second[i];
        if (!handler.mod->is_off) {
            pushCall(state, lua, handler, data, args.count() - 1, call);
            runAs(state, *handler.mod, args.count() - 1, 0);
        }
    }
    return 0;
}

void forgetOffers(ScriptState& state, const ScriptMod& mod) {
    std::erase_if(state.offers, [&mod](const auto& entry) { return entry.second.mod == &mod; });
    for (auto& [name, handlers] : state.mod_events) {
        std::erase_if(handlers, [&mod](const EventHandler& handler) { return handler.mod == &mod; });
    }
}
