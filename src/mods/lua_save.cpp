#include "mods/lua_save.hpp"

#include <cmath>
#include <map>

#include "mods/mod_files.hpp"
#include "mods/mod_saves.hpp"

namespace {

constexpr int DEEPEST = 8;             // tables in tables
constexpr int STEPS_PER_VALUE = 10;    // both count as fast as one of Lua's steps
constexpr int BYTES_PER_STEP = 20;

// While main.lua loads, every player's PC has to make the same of it, and each has something else saved.
void expectTime(const ScriptState& state, const CallName& call) {
    if (!state.is_ui && state.moment != Moment::RACE) {
        fail("{} only works in an event, such as events.onRaceStart: every player's PC runs main.lua, but only the host's saves count", call.text());
    }
}

std::string toKey(const CallName& call, const sol::object& given) {
    const std::string key = toText(call, "a name", given);
    if (key.empty() || key.size() > MAX_SAVE_KEY || !isPlainText(key)) {
        fail("{}: a name has 1 to {} bytes of plain text", call.text(), MAX_SAVE_KEY);
    }
    return key;
}

Json toJson(ScriptState& state, const CallName& call, const sol::object& given, int depth);

// With the numbers 1, 2, 3 ... it is a list, else all have names.
Json tableToJson(ScriptState& state, const CallName& call, const sol::table& table, int depth) {
    if (depth >= DEEPEST) {
        fail("{}: at most {} tables in one another", call.text(), DEEPEST);
    }
    if (table[sol::metatable_key].get_type() == sol::type::table) {
        fail("{} can't keep {}: save its name or its values", call.text(), describe(table));
    }
    std::map<lua_Integer, Json> list;
    Json::Object object;
    for (const auto& [key, value] : table) {
        if (key.get_type() == sol::type::string) {
            object.emplace_back(toKey(call, key), toJson(state, call, value, depth + 1));
        } else if (key.is<lua_Integer>()) {
            list.emplace(key.as<lua_Integer>(), toJson(state, call, value, depth + 1));
        } else {
            fail("{}: a table needs names or the numbers 1, 2, 3 ..., got {}", call.text(), describe(key));
        }
    }
    if (list.empty()) {
        return {std::move(object)};
    }
    if (!object.empty() || list.begin()->first != 1 || list.rbegin()->first != static_cast<lua_Integer>(list.size())) {
        fail("{}: a table has either names or the numbers 1, 2, 3 ... without a gap", call.text());
    }
    Json::List values;
    for (auto& [number, value] : list) {
        values.push_back(std::move(value));
    }
    return {std::move(values)};
}

Json toJson(ScriptState& state, const CallName& call, const sol::object& given, int depth) {
    state.sandbox.useSteps(STEPS_PER_VALUE);
    if (given.get_type() == sol::type::boolean) {
        return {given.as<bool>()};
    }
    if (given.get_type() == sol::type::number && std::isfinite(given.as<double>())) {
        return {given.as<double>()};
    }
    if (given.get_type() == sol::type::table) {
        return tableToJson(state, call, given.as<sol::table>(), depth);
    }
    if (given.get_type() != sol::type::string) {
        fail("{} can keep true, false, numbers, texts and tables of these, got {}", call.text(), describe(given));
    }
    std::string text = given.as<std::string>();
    state.sandbox.useSteps(static_cast<std::int64_t>(text.size()) / BYTES_PER_STEP);
    if (text.size() > MAX_MOD_SAVE || !isPlainText(text)) {
        fail("{}: a text can have {} bytes of plain text", call.text(), MAX_MOD_SAVE);
    }
    return {std::move(text)};
}

sol::object toLua(ScriptState& state, const Json& json) {
    state.sandbox.useSteps(STEPS_PER_VALUE);
    sol::state_view lua = state.sandbox.lua();
    if (const bool* const flag = json.as<bool>()) {
        return sol::make_object(lua, *flag);
    }
    if (const double* const number = json.as<double>()) {
        const bool is_whole = *number == std::floor(*number) && std::abs(*number) < 1e15;
        return is_whole ? sol::make_object(lua, static_cast<lua_Integer>(*number)) : sol::make_object(lua, *number);
    }
    if (const std::string* const text = json.as<std::string>()) {
        return sol::make_object(lua, *text);
    }
    sol::table table = lua.create_table();
    if (const Json::List* const list = json.as<Json::List>()) {
        for (const Json& value : *list) {
            table.raw_set(table.size() + 1, toLua(state, value));
        }
        return table;
    }
    if (const Json::Object* const object = json.as<Json::Object>()) {
        for (const auto& [name, value] : *object) {
            table.raw_set(name, toLua(state, value));
        }
        return table;
    }
    return sol::make_object(lua, sol::lua_nil);
}

int saveGet(ScriptState& state, const Args& args) {
    expectTime(state, args.call());
    const std::optional<Json> value = savedValue(state.mod->id, toKey(args.call(), args.only()));
    return giveBack(args, value ? toLua(state, *value) : sol::make_object(args.lua(), sol::lua_nil));
}

int saveSet(ScriptState& state, const Args& args) {
    expectTime(state, args.call());
    args.expectCount(2);
    const std::string key = toKey(args.call(), args[0]);
    const bool is_nil = args[1].get_type() == sol::type::lua_nil;
    if (!saveValue(state.mod->id, key, is_nil ? std::nullopt : std::optional(toJson(state, args.call(), args[1], 0)))) {
        fail("{}: a mod can save {} KB altogether", args.call().text(), MAX_MOD_SAVE / 1024);
    }
    writeModSaves(false);
    return 0;
}

int saveKeys(ScriptState& state, const Args& args) {
    expectTime(state, args.call());
    args.expectCount(0);
    sol::table list = state.sandbox.lua().create_table();
    for (const std::string& key : savedKeys(state.mod->id)) {
        state.sandbox.useSteps(STEPS_PER_VALUE);
        list.add(key);
    }
    return giveBack(args, list);
}

constexpr GameFunction SAVE_FUNCTIONS[] = {
    {"save", "get", saveGet},
    {"save", "set", saveSet},
    {"save", "keys", saveKeys},
};

}  // namespace

std::span<const GameFunction> saveFunctions() { return SAVE_FUNCTIONS; }
