// What a mod keeps for the next time, in Lua: save.get, save.set and save.keys. See mod_saves.hpp.
// Only for the .cpp files in this folder, as sol2 compiles slowly.
#pragma once

#include <span>

#include "mods/lua_api.hpp"

std::span<const GameFunction> saveFunctions();
