// Runs one line of Lua that somebody typed, for the console. It can do all that a mod can do during
// a race. Not in the final build: without OR64_DEV_TOOLS none of it is compiled.
#pragma once

#include "debug/log.hpp"

#if OR64_DEV_TOOLS

#include <string>

#include "game/world.hpp"
#include "mods/race_scripts.hpp"

// Returns what to show: the line's value, an error, or nothing. Only for the host's scripts, after
// load(), on the thread that runs the race and between two steps. If the line asked for another
// race, world.request is set, as with a mod.
std::string runScriptLine(RaceScripts& scripts, World& world, const std::string& line);

#endif
