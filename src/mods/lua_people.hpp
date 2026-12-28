// The people at the road in Lua, and whom riders go for: docs/modding.md. See game/people/people.hpp and
// game/riders/ordered_target.hpp.
// Only for the .cpp files in this folder, as sol2 compiles slowly.
#pragma once

#include <span>

#include "mods/lua_api.hpp"

std::span<const RiderFunction> peopleRiderFunctions();
std::span<const GameFunction> peopleFunctions();

// The person as scripts see them, or nil for nobody.
sol::object personForLua(ScriptState& state, PersonId id);
