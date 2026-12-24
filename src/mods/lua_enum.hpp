// C++ enums and read-only tables in Lua. Weather::RAIN is Weather.RAIN in a script, and there it is
// the text "Weather.RAIN": it can be compared, printed and shared with other players as it is.
// Only for the .cpp files in this folder, as sol2 compiles slowly.
#pragma once

#include <array>
#include <cstddef>
#include <iterator>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

#include <sol/sol.hpp>

#include "game/world.hpp"

// The names of an enum's values, in one place for each enum. A new value in world.hpp doesn't
// compile until it has a name here.
template <typename Enum>
struct EnumNames;

template <>
struct EnumNames<Weather> {
    static constexpr const char* NAME = "Weather";
    static constexpr int COUNT = WEATHER_COUNT;
    static constexpr std::pair<const char*, Weather> VALUES[] = {
        {"CLEAR", Weather::CLEAR}, {"RAIN", Weather::RAIN}, {"SNOW", Weather::SNOW}};
};

template <>
struct EnumNames<RiderControl> {
    static constexpr const char* NAME = "RiderControl";
    static constexpr int COUNT = RIDER_CONTROL_COUNT;
    static constexpr std::pair<const char*, RiderControl> VALUES[] = {
        {"PLAYER", RiderControl::PLAYER}, {"COMPUTER", RiderControl::COMPUTER}};
};

// Every value has a name, in the enum's order.
template <typename Enum>
constexpr bool hasAllNames() {
    int number = 0;
    for (const auto& [name, value] : EnumNames<Enum>::VALUES) {
        if (static_cast<int>(value) != number++) {
            return false;
        }
    }
    return number == EnumNames<Enum>::COUNT;
}

template <typename Enum>
std::string enumToText(Enum value) {
    static_assert(hasAllNames<Enum>(), "a value has no name for scripts, or they are out of order");
    return std::string(EnumNames<Enum>::NAME) + "." + EnumNames<Enum>::VALUES[static_cast<std::size_t>(value)].first;
}

// Nothing if it isn't one of the enum's values.
template <typename Enum>
std::optional<Enum> enumFromText(std::string_view text) {
    for (const auto& [name, value] : EnumNames<Enum>::VALUES) {
        if (enumToText(value) == text) {
            return value;
        }
    }
    return std::nullopt;
}

// What scripts see of a table that all mods share: they can't change it, and a name that it
// doesn't have is an error that says so. `missing` can make such an entry instead.
inline sol::table strictTable(sol::state_view lua, const std::string& name, sol::table content, sol::object missing = {}) {
    if (!missing.valid()) {
        missing = sol::make_object(lua, sol::as_function([name](const sol::object&, const sol::object& key) -> sol::object {
            throw std::runtime_error(name + " has no " + (key.is<std::string>() ? "'" + key.as<std::string>() + "'" : "such entry"));
        }));
    }
    sol::table content_rules = lua.create_table();
    content_rules.raw_set("__index", missing);
    content[sol::metatable_key] = content_rules;

    sol::table rules = lua.create_table();
    rules.raw_set("__index", content);  // straight to the table, so that reading is fast
    rules.set_function("__newindex", [name](const sol::object&, const sol::object& key, const sol::object&) {
        throw std::runtime_error(name + (key.is<std::string>() ? "." + key.as<std::string>() : "") + " can't be changed");
    });
    rules.raw_set("__metatable", false);  // scripts can't get at these rules
    rules.raw_set("__name", name);
    rules.set_function("__tostring", [name](const sol::object&) { return name; });
    sol::table strict = lua.create_table();
    strict[sol::metatable_key] = rules;
    return strict;
}

template <typename Enum>
void addEnum(sol::state_view lua, sol::table& globals) {
    sol::table values = lua.create_table();
    for (const auto& [name, value] : EnumNames<Enum>::VALUES) {
        values.raw_set(name, enumToText(value));
    }
    globals.raw_set(EnumNames<Enum>::NAME, strictTable(lua, EnumNames<Enum>::NAME, values));
}
