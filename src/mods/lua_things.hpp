// People and vehicles in Lua: each is a table with functions of its own, as a rider is, and the same one every time. And who or
// what a script means when it names somebody to go for.
// Only for the .cpp files in this folder, as sol2 compiles slowly.
#pragma once

#include <cstdint>
#include <functional>
#include <span>
#include <string>

#include "game/riders/orders.hpp"
#include "mods/lua_api.hpp"

template <typename T>
std::uint64_t keyOf(Id<T> id) { return static_cast<std::uint64_t>(id.index) << 32 | id.generation; }
template <typename T>
Id<T> idOf(std::uint64_t key) { return {static_cast<std::uint32_t>(key >> 32), static_cast<std::uint32_t>(key)}; }

// `what` is its name in errors, such as "person". The list has to stay.
sol::object thingForLua(ScriptState& state, LuaThings& things, const char* what, std::uint64_t key, std::span<const ThingFunction> functions);
// 0 if it is none of these.
std::uint64_t thingFromLua(const LuaThings& things, const sol::object& given);
// Drops the tables of those that `is_there` doesn't know any more.
void forgetOldThings(LuaThings& things, const std::function<bool(std::uint64_t key)>& is_there);

// A rider, a person, a vehicle, or a place as { x =, y =, z = }. Anything else, and whoever has left the race, is an error.
Aim aimFromLua(const ScriptState& state, const CallName& call, const sol::object& given);
// Only a rider.
RiderId toRider(const ScriptState& state, const CallName& call, const sol::object& given);
// The other way round. nil for nobody.
sol::object aimForLua(ScriptState& state, const Aim& aim);
