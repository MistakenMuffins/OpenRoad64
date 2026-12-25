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

#include "game/physics/ride.hpp"
#include "game/race/track_path.hpp"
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

template <>
struct EnumNames<Gang> {
    static constexpr const char* NAME = "Gang";
    static constexpr int COUNT = GANG_COUNT;
    static constexpr std::pair<const char*, Gang> VALUES[] = {
        {"NOBODY", Gang::NOBODY},         {"THRASHERS", Gang::THRASHERS},
        {"THRASHERS_2", Gang::THRASHERS_2}, {"RUMBLERS", Gang::RUMBLERS},
        {"RUMBLERS_2", Gang::RUMBLERS_2}, {"SOLO_THRASHER_BIKE", Gang::SOLO_THRASHER_BIKE},
        {"SOLO_RUMBLER_BIKE", Gang::SOLO_RUMBLER_BIKE}, {"POLICE", Gang::POLICE},
        {"NONE", Gang::NONE}};
};

template <>
struct EnumNames<GameMode> {
    static constexpr const char* NAME = "GameMode";
    static constexpr int COUNT = GAME_MODE_COUNT;
    static constexpr std::pair<const char*, GameMode> VALUES[] = {
        {"THRASH", GameMode::THRASH},         {"ONE_LAP", GameMode::ONE_LAP},       {"THREE_LAPS", GameMode::THREE_LAPS},
        {"SEVEN_LAPS", GameMode::SEVEN_LAPS}, {"PED_HUNT", GameMode::PED_HUNT},     {"DEATHMATCH", GameMode::DEATHMATCH},
        {"TAG", GameMode::TAG},               {"COP", GameMode::COP}};
};

template <>
struct EnumNames<RaceLevel> {
    static constexpr const char* NAME = "RaceLevel";
    static constexpr int COUNT = static_cast<int>(RACE_LEVEL_COUNT);
    static constexpr std::pair<const char*, RaceLevel> VALUES[] = {
        {"LEVEL_1", RaceLevel::LEVEL_1}, {"LEVEL_2", RaceLevel::LEVEL_2}, {"LEVEL_3", RaceLevel::LEVEL_3},   {"LEVEL_4", RaceLevel::LEVEL_4},
        {"LEVEL_5", RaceLevel::LEVEL_5}, {"SCOOTER", RaceLevel::SCOOTER}, {"INSANITY", RaceLevel::INSANITY}, {"COP", RaceLevel::COP}};
};

template <>
struct EnumNames<RacePhase> {
    static constexpr const char* NAME = "RacePhase";
    static constexpr int COUNT = RACE_PHASE_COUNT;
    static constexpr std::pair<const char*, RacePhase> VALUES[] = {
        {"COUNTDOWN", RacePhase::COUNTDOWN}, {"RACING", RacePhase::RACING}, {"OVER", RacePhase::OVER}};
};

template <>
struct EnumNames<Handling> {
    static constexpr const char* NAME = "Handling";
    static constexpr int COUNT = HANDLING_COUNT;
    static constexpr std::pair<const char*, Handling> VALUES[] = {{"ORIGINAL", Handling::ORIGINAL}, {"QUICK", Handling::QUICK}};
};

template <>
struct EnumNames<TurnKind> {
    static constexpr const char* NAME = "Turn";
    static constexpr int COUNT = TURN_KIND_COUNT;
    static constexpr std::pair<const char*, TurnKind> VALUES[] = {
        {"NONE", TurnKind::NONE}, {"STRAIGHT", TurnKind::STRAIGHT}, {"BACK", TurnKind::BACK}, {"LEFT", TurnKind::LEFT}, {"LEFT_SHARP", TurnKind::LEFT_SHARP}, {"RIGHT", TurnKind::RIGHT}, {"RIGHT_SHARP", TurnKind::RIGHT_SHARP}};
};

template <>
struct EnumNames<RideEventKind> {
    static constexpr const char* NAME = "RideEvent";
    static constexpr int COUNT = RIDE_EVENT_KIND_COUNT;
    static constexpr std::pair<const char*, RideEventKind> VALUES[] = {
        {"HIT_GROUND", RideEventKind::HIT_GROUND},
        {"HIT_DEBRIS", RideEventKind::HIT_DEBRIS},
        {"SCRAPE", RideEventKind::SCRAPE},
        {"WHEELS_LAND", RideEventKind::WHEELS_LAND},
        {"TIRE_SMOKE", RideEventKind::TIRE_SMOKE},
        {"WHEEL_SPRAY", RideEventKind::WHEEL_SPRAY},
        {"TAKE_OFF", RideEventKind::TAKE_OFF},
        {"LAND", RideEventKind::LAND},
        {"RIDER_IMPACT", RideEventKind::RIDER_IMPACT},
        {"RIDER_SPRAY", RideEventKind::RIDER_SPRAY},
        {"RIDER_THROWN_OFF", RideEventKind::RIDER_THROWN_OFF},
        {"BIKES_TOUCH", RideEventKind::BIKES_TOUCH},
        {"HIT_WALL", RideEventKind::HIT_WALL},
        {"HIT_OBJECT", RideEventKind::HIT_OBJECT},
        {"HIT_RIDER", RideEventKind::HIT_RIDER},
        {"HOP", RideEventKind::HOP},
        {"WALL_SPARKS", RideEventKind::WALL_SPARKS},
        {"RIDER_HIT_WALL", RideEventKind::RIDER_HIT_WALL},
        {"RIDER_HIT_OBJECT", RideEventKind::RIDER_HIT_OBJECT},
        {"RIDERS_TOUCH", RideEventKind::RIDERS_TOUCH},
        {"KNOCKED_OUT", RideEventKind::KNOCKED_OUT},
        {"CRASH", RideEventKind::CRASH},
        {"SLIDE_START", RideEventKind::SLIDE_START},
        {"SLIDE_SAVED", RideEventKind::SLIDE_SAVED},
        {"WHEELIE", RideEventKind::WHEELIE},
        {"ROTATION", RideEventKind::ROTATION},
        {"ENDO", RideEventKind::ENDO},
        {"BARREL_ROLL", RideEventKind::BARREL_ROLL},
        {"PUT_BACK", RideEventKind::PUT_BACK},
        {"SHORTCUT", RideEventKind::SHORTCUT},
        {"FINISH", RideEventKind::FINISH},
        {"DRAMATIC_FINISH", RideEventKind::DRAMATIC_FINISH},
        {"WRECKED", RideEventKind::WRECKED},
    };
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
