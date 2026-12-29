// What scripts ask about the world itself: the ground, the track, and whether a way is free: docs/modding.md. Only for the .cpp files in
// this folder, as sol2 compiles slowly.
#pragma once

#include <span>

#include "mods/lua_api.hpp"

std::span<const GameFunction> worldFunctions();
