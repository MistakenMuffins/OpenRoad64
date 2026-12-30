// The lights of single things in Lua, with the same words for all of them: setLights(on, kind), hasLights(kind) and lights().
// Only for the .cpp files in this folder, as sol2 compiles slowly.
#pragma once

#include "game/object_lights.hpp"
#include "game/things/placed_lights.hpp"
#include "mods/lua_api.hpp"
#include "mods/lua_args.hpp"

// What the values from number `first` on say: true, false or nil, and for which kind. Without one it is for all lamps.
struct LightOrder {
    std::optional<bool> is_on;  // nothing: as the switches for all
    LightKinds kinds = ALL_LAMPS;
};
LightOrder readLights(const Args& args, int first = 0);
int setLights(const Args& args, LightRules& rules);
// Whether that kind is on, or without one any lamp. `lit`: all kinds that are.
int giveLights(const Args& args, LightKinds lit, int first = 0);

// --- Where they are ---

sol::table lightForLua(ScriptState& state, const PlacedLight& light);
sol::table lightsForLua(ScriptState& state, std::span<const PlacedLight> lights);
