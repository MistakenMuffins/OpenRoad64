// The police in Lua, on bikes and in cars, and the vehicles on the road: docs/modding.md. See game/race/police.hpp and patrol.hpp.
// Only for the .cpp files in this folder, as sol2 compiles slowly.
#pragma once

#include <span>

#include "game/race/police_watch.hpp"
#include "mods/lua_api.hpp"

std::span<const RiderFunction> policeRiderFunctions();
std::span<const GameFunction> policeFunctions();

// The vehicle as scripts see it, or nil for none.
sol::object vehicleForLua(ScriptState& state, VehicleId id);
// What events.onPoliceSight and so on are given.
sol::table policeEventForLua(ScriptState& state, const PoliceEvent& event);
