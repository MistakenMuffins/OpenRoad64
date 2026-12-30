// C++ enums and read-only tables in Lua. Gang::COPS is Gang.COPS in a script, and there it is
// the text "Gang.COPS": it can be compared, printed and shared with other players as it is.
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
        {"UNKNOWN", Gang::UNKNOWN},       {"THRASHERS", Gang::THRASHERS},
        {"THRASHERS_2", Gang::THRASHERS_2}, {"RUMBLERS", Gang::RUMBLERS},
        {"RUMBLERS_2", Gang::RUMBLERS_2}, {"SOLO_THRASHER_BIKE", Gang::SOLO_THRASHER_BIKE},
        {"SOLO_RUMBLER_BIKE", Gang::SOLO_RUMBLER_BIKE}, {"COPS", Gang::COPS},
        {"NONE", Gang::NONE}};
};

template <>
struct EnumNames<GameMode> {
    static constexpr const char* NAME = "GameMode";
    static constexpr int COUNT = GAME_MODE_COUNT;
    static constexpr std::pair<const char*, GameMode> VALUES[] = {
        {"THRASH", GameMode::THRASH},         {"ONE_LAP", GameMode::ONE_LAP},       {"THREE_LAPS", GameMode::THREE_LAPS},
        {"SEVEN_LAPS", GameMode::SEVEN_LAPS}, {"PED_HUNT", GameMode::PED_HUNT},     {"DEATHMATCH", GameMode::DEATHMATCH},
        {"TAG", GameMode::TAG},               {"COP", GameMode::COP},               {"FREE_ROAM", GameMode::FREE_ROAM}};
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
struct EnumNames<Surface> {
    static constexpr const char* NAME = "Surface";
    static constexpr int COUNT = SURFACE_COUNT;
    static constexpr std::pair<const char*, Surface> VALUES[] = {
        {"NONE", Surface::NONE}, {"BUILDING", Surface::BUILDING}, {"FENCE_BRICK", Surface::FENCE_BRICK}, {"FENCE_METAL", Surface::FENCE_METAL}, {"FENCE_WOOD", Surface::FENCE_WOOD},
        {"ROAD", Surface::ROAD}, {"SHOULDER_DIRT", Surface::SHOULDER_DIRT}, {"SHOULDER_GRASS", Surface::SHOULDER_GRASS}, {"SHOULDER_ROCK", Surface::SHOULDER_ROCK},
        {"DIRT", Surface::DIRT}, {"GRASS", Surface::GRASS}, {"ROCK", Surface::ROCK}, {"TREES", Surface::TREES}, {"WATER", Surface::WATER}, {"DIRT_ROAD", Surface::DIRT_ROAD}};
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
        {"HIT_VEHICLE", RideEventKind::HIT_VEHICLE},
        {"RIDER_HIT_VEHICLE", RideEventKind::RIDER_HIT_VEHICLE},
        {"ROADKILL", RideEventKind::ROADKILL},
        {"HIT_PERSON", RideEventKind::HIT_PERSON},
        {"PERSON_STRUCK", RideEventKind::PERSON_STRUCK},
        {"PERSON_KNOCKED_DOWN", RideEventKind::PERSON_KNOCKED_DOWN},
        {"PERSON_RUN_OVER", RideEventKind::PERSON_RUN_OVER},
        {"PERSON_HIT_BY_VEHICLE", RideEventKind::PERSON_HIT_BY_VEHICLE},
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
        {"ATTACK_SWING", RideEventKind::ATTACK_SWING},
        {"BLOW", RideEventKind::BLOW},
        {"STUNNED", RideEventKind::STUNNED},
        {"BLINDED", RideEventKind::BLINDED},
        {"BIKE_KICKED", RideEventKind::BIKE_KICKED},
        {"WHEEL_JAMMED", RideEventKind::WHEEL_JAMMED},
        {"BLOW_ON_THING", RideEventKind::BLOW_ON_THING},
        {"WEAPON_STOLEN", RideEventKind::WEAPON_STOLEN},
        {"WEAPON_SELECTED", RideEventKind::WEAPON_SELECTED},
        {"PICKED_UP", RideEventKind::PICKED_UP},
        {"COP_COMES", RideEventKind::COP_COMES},
        {"COP_NEAR", RideEventKind::COP_NEAR},
        {"COP_SHOUT", RideEventKind::COP_SHOUT},
        {"SIREN_ON", RideEventKind::SIREN_ON},
        {"SIREN_OFF", RideEventKind::SIREN_OFF},
        {"BUSTED", RideEventKind::BUSTED},
        {"TAGGED", RideEventKind::TAGGED},
        {"VEHICLE_HIT_THING", RideEventKind::VEHICLE_HIT_THING},
        {"VEHICLES_CRASH", RideEventKind::VEHICLES_CRASH},
        {"VEHICLE_LANDS", RideEventKind::VEHICLE_LANDS},
        {"TIRES_SLIDE", RideEventKind::TIRES_SLIDE},
    };
};

template <>
struct EnumNames<Weapon> {
    static constexpr const char* NAME = "Weapon";
    static constexpr int COUNT = WEAPON_COUNT;
    static constexpr std::pair<const char*, Weapon> VALUES[] = {
        {"NONE", Weapon::NONE}, {"HANDS", Weapon::HANDS}, {"SPIKED_CLUB", Weapon::SPIKED_CLUB}, {"LEAD_PIPE", Weapon::LEAD_PIPE},
        {"BASEBALL_BAT", Weapon::BASEBALL_BAT}, {"BATON", Weapon::BATON}, {"HAMMER", Weapon::HAMMER}, {"POOL_CUE", Weapon::POOL_CUE},
        {"PIPE_WRENCH", Weapon::PIPE_WRENCH}, {"BANANA", Weapon::BANANA}, {"CATTLE_PROD", Weapon::CATTLE_PROD}, {"TAZER", Weapon::TAZER},
        {"MACE_SPRAY", Weapon::MACE_SPRAY}, {"NUNCHAKU", Weapon::NUNCHAKU}, {"CHAIN", Weapon::CHAIN}};
};

template <>
struct EnumNames<AttackMove> {
    static constexpr const char* NAME = "AttackMove";
    static constexpr int COUNT = ATTACK_MOVE_COUNT;
    static constexpr std::pair<const char*, AttackMove> VALUES[] = {
        {"NONE", AttackMove::NONE}, {"PUNCH_TAP", AttackMove::PUNCH_TAP}, {"BACKHAND_TAP", AttackMove::BACKHAND_TAP},
        {"PUNCH", AttackMove::PUNCH}, {"BACKHAND", AttackMove::BACKHAND}, {"KICK_TAP", AttackMove::KICK_TAP}, {"KICK", AttackMove::KICK},
        {"WEAPON", AttackMove::WEAPON}, {"WEAPON_BACK", AttackMove::WEAPON_BACK}, {"WHEEL_JAM", AttackMove::WHEEL_JAM},
        {"NUNCHAKU", AttackMove::NUNCHAKU}, {"NUNCHAKU_BACK", AttackMove::NUNCHAKU_BACK}, {"CHAIN", AttackMove::CHAIN},
        {"CHAIN_BACK", AttackMove::CHAIN_BACK}, {"TAUNT_1", AttackMove::TAUNT_1}, {"TAUNT_2", AttackMove::TAUNT_2},
        {"TAUNT_3", AttackMove::TAUNT_3}, {"TAUNT_4", AttackMove::TAUNT_4}, {"CATTLE_PROD", AttackMove::CATTLE_PROD},
        {"CATTLE_PROD_BACK", AttackMove::CATTLE_PROD_BACK}, {"TAZER", AttackMove::TAZER}, {"TAZER_BACK", AttackMove::TAZER_BACK},
        {"MACE_SPRAY", AttackMove::MACE_SPRAY}, {"MACE_SPRAY_BACK", AttackMove::MACE_SPRAY_BACK}};
};

template <>
struct EnumNames<PowerUp> {
    static constexpr const char* NAME = "PowerUp";
    static constexpr int COUNT = POWER_UP_COUNT;
    static constexpr std::pair<const char*, PowerUp> VALUES[] = {
        {"NONE", PowerUp::NONE}, {"DOUBLE_DAMAGE", PowerUp::DOUBLE_DAMAGE}, {"QUAD_DAMAGE", PowerUp::QUAD_DAMAGE}};
};

template <>
struct EnumNames<PickupKind> {
    static constexpr const char* NAME = "Pickup";
    static constexpr int COUNT = PICKUP_KIND_COUNT;
    static constexpr std::pair<const char*, PickupKind> VALUES[] = {
        {"DOUBLE_DAMAGE", PickupKind::DOUBLE_DAMAGE}, {"QUAD_DAMAGE", PickupKind::QUAD_DAMAGE}, {"REPAIR", PickupKind::REPAIR},
        {"SPIKED_CLUB", PickupKind::SPIKED_CLUB}, {"LEAD_PIPE", PickupKind::LEAD_PIPE}, {"BASEBALL_BAT", PickupKind::BASEBALL_BAT},
        {"BATON", PickupKind::BATON}, {"HAMMER", PickupKind::HAMMER}, {"POOL_CUE", PickupKind::POOL_CUE},
        {"PIPE_WRENCH", PickupKind::PIPE_WRENCH}, {"BANANA", PickupKind::BANANA}, {"CATTLE_PROD", PickupKind::CATTLE_PROD},
        {"TAZER", PickupKind::TAZER}, {"MACE_SPRAY", PickupKind::MACE_SPRAY}, {"NUNCHAKU", PickupKind::NUNCHAKU},
        {"CHAIN", PickupKind::CHAIN}};
};

template <>
struct EnumNames<RideButton> {
    static constexpr const char* NAME = "RideButton";
    static constexpr int COUNT = RIDE_BUTTON_COUNT;
    static constexpr std::pair<const char*, RideButton> VALUES[] = {
        {"BRAKE", RideButton::BRAKE}, {"WHEELIE", RideButton::WHEELIE}, {"TAUNT", RideButton::TAUNT}, {"NEXT_WEAPON", RideButton::NEXT_WEAPON},
        {"PUNCH", RideButton::PUNCH}, {"BACKHAND", RideButton::BACKHAND}, {"KICK", RideButton::KICK},
        {"LIGHTS", RideButton::LIGHTS}};
};

template <>
struct EnumNames<SeatKind> {
    static constexpr const char* NAME = "SeatKind";
    static constexpr int COUNT = static_cast<int>(SEAT_KIND_COUNT);
    static constexpr std::pair<const char*, SeatKind> VALUES[] = {{"SPORT", SeatKind::SPORT}, {"CRUISER", SeatKind::CRUISER}};
};

template <>
struct EnumNames<AttachTo> {
    static constexpr const char* NAME = "AttachTo";
    static constexpr int COUNT = 2;
    static constexpr std::pair<const char*, AttachTo> VALUES[] = {{"RIDER", AttachTo::RIDER}, {"BIKE", AttachTo::BIKE}};
};

template <>
struct EnumNames<LightKind> {
    static constexpr const char* NAME = "LightKind";
    static constexpr int COUNT = LIGHT_KIND_COUNT;
    static constexpr std::pair<const char*, LightKind> VALUES[] = {
        {"HEAD", LightKind::HEAD}, {"TAIL", LightKind::TAIL}, {"STREET", LightKind::STREET}, {"LANTERN", LightKind::LANTERN}, {"GLOW", LightKind::GLOW},
        {"RED", LightKind::RED}, {"AMBER", LightKind::AMBER}, {"GREEN", LightKind::GREEN}, {"CROSSING_LEFT", LightKind::CROSSING_LEFT}, {"CROSSING_RIGHT", LightKind::CROSSING_RIGHT},
        {"WARNING", LightKind::WARNING}, {"ARROW", LightKind::ARROW}, {"BLINKER", LightKind::BLINKER}, {"SPOT", LightKind::SPOT}};
};

template <>
struct EnumNames<RideTask> {
    static constexpr const char* NAME = "RideTask";
    static constexpr int COUNT = RIDE_TASK_COUNT;
    static constexpr std::pair<const char*, RideTask> VALUES[] = {{"NONE", RideTask::NONE},         {"FOLLOW", RideTask::FOLLOW}, {"CHASE", RideTask::CHASE},
                                                                  {"OVERTAKE", RideTask::OVERTAKE}, {"FLEE", RideTask::FLEE},     {"GO_TO", RideTask::GO_TO},
                                                                  {"TURN_ROUND", RideTask::TURN_ROUND}, {"STOP", RideTask::STOP}, {"PATROL", RideTask::PATROL}};
};

template <>
struct EnumNames<VehicleKind> {
    static constexpr const char* NAME = "VehicleKind";
    static constexpr int COUNT = VEHICLE_KIND_COUNT;
    static constexpr std::pair<const char*, VehicleKind> VALUES[] = {
        {"CAR", VehicleKind::CAR}, {"PICKUP_TRUCK", VehicleKind::PICKUP_TRUCK}, {"TRUCK", VehicleKind::TRUCK}, {"POLICE_CAR", VehicleKind::POLICE_CAR},
        {"AMBULANCE", VehicleKind::AMBULANCE}};
};

// As the riders' tasks where the two do the same.
template <>
struct EnumNames<CarTask> {
    static constexpr const char* NAME = "CarTask";
    static constexpr int COUNT = CAR_TASK_COUNT;
    static constexpr std::pair<const char*, CarTask> VALUES[] = {{"NONE", CarTask::NONE},     {"DRIVE", CarTask::DRIVE}, {"FOLLOW", CarTask::FOLLOW},
                                                                 {"CHASE", CarTask::CHASE},   {"FLEE", CarTask::FLEE},   {"GO_TO", CarTask::GO_TO},
                                                                 {"TURN_ROUND", CarTask::TURN_ROUND}, {"STOP", CarTask::PULL_OVER}, {"REJOIN", CarTask::REJOIN}};
};

template <>
struct EnumNames<PoliceDuty> {
    static constexpr const char* NAME = "PoliceDuty";
    static constexpr int COUNT = POLICE_DUTY_COUNT;
    static constexpr std::pair<const char*, PoliceDuty> VALUES[] = {
        {"NONE", PoliceDuty::NONE}, {"WAITING", PoliceDuty::WAITING}, {"PATROL", PoliceDuty::PATROL}, {"CHASE", PoliceDuty::CHASE}};
};

template <>
struct EnumNames<ChaseEnd> {
    static constexpr const char* NAME = "ChaseEnd";
    static constexpr int COUNT = CHASE_END_COUNT;
    static constexpr std::pair<const char*, ChaseEnd> VALUES[] = {
        {"GAVE_UP", ChaseEnd::GAVE_UP}, {"CAUGHT", ChaseEnd::CAUGHT}, {"CRASHED", ChaseEnd::CRASHED}, {"LOST", ChaseEnd::LOST}, {"CALLED_OFF", ChaseEnd::CALLED_OFF}};
};

template <>
struct EnumNames<PersonState> {
    static constexpr const char* NAME = "PersonState";
    static constexpr int COUNT = PERSON_STATE_COUNT;
    static constexpr std::pair<const char*, PersonState> VALUES[] = {
        {"STANDING", PersonState::STANDING}, {"DOWN", PersonState::DOWN}, {"WALKING", PersonState::WALKING}, {"AIR", PersonState::AIR}};
};

// The number of its first value: pickups and people's states begin with 1.
template <typename Enum>
constexpr int FIRST_VALUE = static_cast<int>(EnumNames<Enum>::VALUES[0].second);

// Every value has a name, in the enum's order.
template <typename Enum>
constexpr bool hasAllNames() {
    int number = FIRST_VALUE<Enum>;
    for (const auto& [name, value] : EnumNames<Enum>::VALUES) {
        if (static_cast<int>(value) != number++) {
            return false;
        }
    }
    return number == FIRST_VALUE<Enum> + EnumNames<Enum>::COUNT;
}

template <typename Enum>
std::string enumToText(Enum value) {
    static_assert(hasAllNames<Enum>(), "a value has no name for scripts, or they are out of order");
    return std::string(EnumNames<Enum>::NAME) + "." + EnumNames<Enum>::VALUES[static_cast<std::size_t>(value) - static_cast<std::size_t>(FIRST_VALUE<Enum>)].first;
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
