// Reading what a script gives to a function of ours, and what is told when it is wrong: the same for all scripts.
// Only for the .cpp files in this folder, as sol2 compiles slowly.
#pragma once

#include <algorithm>
#include <cmath>
#include <format>
#include <initializer_list>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

#include "core/text_id.hpp"
#include "mods/lua_enum.hpp"
#include "mods/lua_sandbox.hpp"

// Thrown by our functions. Lua gets it as an error with the script's file and line.
struct ScriptProblem : std::runtime_error {
    using std::runtime_error::runtime_error;
};

template <typename... Values>
[[noreturn]] void fail(std::format_string<Values...> format, Values&&... values) {
    throw ScriptProblem(std::format(format, std::forward<Values>(values)...));
}

// "number 5", "'fast'", "nil": what the script gave us instead of the right thing.
std::string describe(lua_State* lua, int index);
std::string describe(const sol::object& object);

// Which function a message is about: "race.addRider", or "race.addRider: name" for one of its
// options. Only put together when something is wrong, as that is slower than most of the calls.
struct CallName {
    const char* module;  // empty for none
    const char* function;
    const char* option = "";

    std::string text() const {
        return std::string(module) + (*module != '\0' ? "." : "") + function + (*option != '\0' ? ": " : "") + option;
    }
};

// --- Reading values. `what` completes "race.change needs ..." ---

float toFloat(const CallName& call, const char* what, const sol::object& value);
bool toBool(const CallName& call, const char* what, const sol::object& value);
std::string toText(const CallName& call, const char* what, const sol::object& value);
TextId toId(const CallName& call, const char* what, const sol::object& value);
void expectFunction(const CallName& call, const sol::object& value);

template <typename Enum>
Enum toEnum(const CallName& call, const sol::object& value) {
    const std::optional<Enum> found =
        value.get_type() == sol::type::string ? enumFromText<Enum>(value.as<std::string>()) : std::nullopt;
    if (!found) {
        fail("{} needs a {}, got {}", call.text(), EnumNames<Enum>::NAME, describe(value));
    }
    return *found;
}

// The values given to one of our functions.
class Args {
public:
    // Both rider.addDamage(20) and Lua's usual rider:addDamage(20) work: with the colon, Lua passes
    // the table before it as the first value, and that is skipped. `self` is that table where there are several of the kind, as
    // rider.chase(other) is given a rider too.
    Args(lua_State* lua, const char* module, const char* function, const void* self = nullptr)
        : m_lua(lua), m_call{module, function} {
        if (lua_type(lua, 1) == LUA_TTABLE && (self == nullptr || lua_topointer(lua, 1) == self) && *module != '\0' && luaL_getmetafield(lua, 1, "__name") != LUA_TNIL) {
            m_skipped = lua_type(lua, -1) == LUA_TSTRING && std::string_view(lua_tostring(lua, -1)) == module ? 1 : 0;
            lua_pop(lua, 1);
        }
        m_count = lua_gettop(lua) - m_skipped;
    }

    lua_State* lua() const { return m_lua; }
    const CallName& call() const { return m_call; }
    int count() const { return m_count; }
    // From 0; nil if there are fewer.
    sol::object operator[](int number) const {
        return number < m_count ? sol::object(m_lua, number + 1 + m_skipped) : sol::make_object(m_lua, sol::lua_nil);
    }
    void expectCount(int wanted) const {
        if (m_count != wanted) {
            fail("{} takes {} value{}, got {}", m_call.text(), wanted, wanted == 1 ? "" : "s", m_count);
        }
    }
    void expectAtMost(int most) const {
        if (m_count > most) {
            expectCount(most);
        }
    }

    // The only value, in its kinds.
    float number(const char* what) const { return toFloat(m_call, what, only()); }
    TextId id(const char* what) const { return toId(m_call, what, only()); }
    sol::object only() const {
        expectCount(1);
        return (*this)[0];
    }

private:
    lua_State* m_lua;
    CallName m_call;
    int m_skipped = 0;
    int m_count = 0;
};

// Values with names: { name = "Axle", bike = "base:bike_dumoto_500" }. One that we don't know is most
// likely a typing mistake, so it is an error.
class Options {
public:
    Options(const Args& args, int number, std::initializer_list<const char*> known) : Options(args.call(), args[number], known) {}
    Options(const CallName& call, const sol::object& given, std::initializer_list<const char*> known) : m_call(call) {
        if (given.get_type() != sol::type::table) {
            fail("{} needs its options as {{ name = value }}, got {}", m_call.text(), describe(given));
        }
        m_table = given.as<sol::table>();
        for (const auto& [key, value] : m_table) {
            const std::string name = key.get_type() == sol::type::string ? key.as<std::string>() : describe(key);
            if (std::none_of(known.begin(), known.end(), [&name](const char* each) { return name == each; })) {
                fail("{} has no option '{}'", m_call.text(), name);
            }
        }
    }

    bool has(const char* name) const { return get(name).get_type() != sol::type::lua_nil; }
    sol::object get(const char* name) const { return m_table.raw_get<sol::object>(name); }
    CallName placeOf(const char* name) const { return {m_call.module, m_call.function, name}; }

    std::string text(const char* name) const { return toText(placeOf(name), "a text", get(name)); }
    // It has to be given, and within these.
    float number(const char* name, float least, float most) const {
        const float given = toFloat(placeOf(name), "a number", get(name));
        if (!(given >= least && given <= most)) {
            fail("{} must be from {} to {}, got {}", placeOf(name).text(), least, most, given);
        }
        return given;
    }
    float number(const char* name, float least, float most, float usual) const { return has(name) ? number(name, least, most) : usual; }
    // False if it isn't given.
    bool isOn(const char* name) const { return has(name) && toBool(placeOf(name), "true or false", get(name)); }
    // Keeps the value there is if the option isn't given.
    void readPositive(const char* name, float& value) const {
        if (has(name)) {
            value = toFloat(placeOf(name), "a number", get(name));
            if (value <= 0) {
                fail("{} must be more than 0", placeOf(name).text());
            }
        }
    }

private:
    CallName m_call;
    sol::table m_table;
};

// --- Giving values back ---

template <typename Value>
int giveBack(const Args& args, const Value& value) {
    return sol::stack::push(args.lua(), value);
}

// Whole numbers without ".0", as a modder would write them.
inline int giveNumber(const Args& args, double number) {
    return number == std::floor(number) && std::abs(number) < 1e15 ? giveBack(args, static_cast<lua_Integer>(number)) : giveBack(args, number);
}

// Runs our code for Lua: what it throws becomes an error in the script. Lua's own errors are
// exceptions of another type and go through.
template <typename Code>
int runForLua(lua_State* lua, const Code& code) {
    try {
        return code();
    } catch (const std::exception& problem) {
        luaL_where(lua, 1);
        lua_pushstring(lua, problem.what());
        lua_concat(lua, 2);
    }
    return lua_error(lua);
}
