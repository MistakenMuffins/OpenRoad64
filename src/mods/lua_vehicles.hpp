// The vehicles in Lua, those of the traffic and free ones: docs/modding.md. See game/traffic and game/cars. Only for the .cpp files in
// this folder, as sol2 compiles slowly.
#pragma once

#include <span>

#include "game/cars/vehicle_hits.hpp"
#include "mods/lua_api.hpp"

std::span<const GameFunction> vehicleFunctions();
std::span<const RiderFunction> vehicleRiderFunctions();

// The vehicle as scripts see it, or nil for none.
sol::object vehicleForLua(ScriptState& state, VehicleId id);
// What events.onVehicleHit gives.
sol::table vehicleHitForLua(ScriptState& state, const VehicleHit& hit);
