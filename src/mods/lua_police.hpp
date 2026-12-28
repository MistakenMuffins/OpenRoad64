// The police in Lua, on bikes and in cars: docs/modding.md. See game/race/police.hpp.
// Only for the .cpp files in this folder, as sol2 compiles slowly.
#pragma once

#include <span>

#include "mods/lua_api.hpp"

std::span<const RiderFunction> policeRiderFunctions();
std::span<const GameFunction> policeFunctions();
