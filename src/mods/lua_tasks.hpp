// The ready-made tasks for the computer's riders in Lua: docs/modding.md. See game/riders/tasks.hpp.
// Only for the .cpp files in this folder, as sol2 compiles slowly.
#pragma once

#include <span>

#include "mods/lua_api.hpp"

std::span<const RiderFunction> taskRiderFunctions();
std::span<const GameFunction> taskFunctions();
