// Riders who sit in vehicles and objects, and what a player holds, in Lua: docs/modding.md. See game/things/seats.hpp.
// Only for the .cpp files in this folder, as sol2 compiles slowly.
#pragma once

#include <span>

#include "mods/lua_api.hpp"

std::span<const RiderFunction> seatRiderFunctions();
