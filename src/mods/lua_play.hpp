// sound, music and effects in Lua, for main.lua and ui.lua: docs/modding.md. What they want becomes a Cue: main.lua's are in the
// race, so everybody hears and sees them, ui.lua's only for this PC.
// Only for the .cpp files in this folder, as sol2 compiles slowly.
#pragma once

#include <span>

#include "mods/lua_api.hpp"

std::span<const GameFunction> playFunctions();
// What this mod brings along for them, so that a wrong name is an error at once.
void takePlayable(ScriptState& state, const Mod& mod);
