// What the computer's riders decide, and what a mod makes of it, in Lua: docs/modding.md. See game/riders/orders.hpp.
// Only for the .cpp files in this folder, as sol2 compiles slowly.
#pragma once

#include <span>

#include "mods/lua_api.hpp"

std::span<const RiderFunction> orderRiderFunctions();
std::span<const GameFunction> orderFunctions();
