// The people at the road in Lua, and going for them: docs/modding.md. See game/people/people.hpp.
// Only for the .cpp files in this folder, as sol2 compiles slowly.
#pragma once

#include <span>

#include "mods/lua_api.hpp"

std::span<const RiderFunction> peopleRiderFunctions();
std::span<const GameFunction> peopleFunctions();
