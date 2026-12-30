// Objects that mods put into the race and what stands beside the roads, in Lua: docs/modding.md. See game/things.
// Only for the .cpp files in this folder, as sol2 compiles slowly.
#pragma once

#include <cstdint>
#include <span>

#include "game/things/object_hits.hpp"
#include "mods/lua_api.hpp"

std::span<const GameFunction> objectFunctions();
// The motion of riders: that of the others is with their other functions.
std::span<const RiderFunction> motionRiderFunctions();

// The object as scripts see it, or nil for none.
sol::object objectForLua(ScriptState& state, ObjectId id);
// What events.onObjectHit gives.
sol::table objectHitForLua(ScriptState& state, const ObjectHit& hit);

// The number of a thing that race.things gave.
std::uint32_t toThing(const CallName& call, const World& world, const sol::object& given);

// The clothes of a rider or somebody on foot, from 1 to 68, as RiderFigure::skin.
int skinFromLua(const CallName& call, const sol::object& given);
// An error if riders and people can't play it.
void expectFigureAnimation(const CallName& call, const Content& content, const TextId& animation);
