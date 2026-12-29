// What a mod changes about riders and the race without riding for them: their values, who is in the race, and places on the track, in
// Lua: docs/modding.md.
// Only for the .cpp files in this folder, as sol2 compiles slowly.
#pragma once

#include <span>

#include "mods/lua_api.hpp"

std::span<const RiderFunction> valueRiderFunctions();
std::span<const GameFunction> riderFunctions();

// The options of race.addRider that say where they join and whether they race.
void readJoining(const Options& options, Rider& rider);
