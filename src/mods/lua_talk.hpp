// How mods work together: functions that one offers to the others, and events of their own. Every mod has its own memory and its
// own table of globals, so whatever goes across is copied, and an error stays with the mod in which it happened.
// Only for the .cpp files in this folder.
#pragma once

#include "mods/lua_api.hpp"

constexpr std::size_t MOST_CALLS_DEEP = 16;  // from mod to mod to mod: more is a circle

int modsOffer(ScriptState& state, const Args& args);
int modsGet(ScriptState& state, const Args& args);
int eventsSend(ScriptState& state, const Args& args);
int eventsOn(ScriptState& state, const Args& args);

// Of a mod that couldn't be loaded.
void forgetOffers(ScriptState& state, const ScriptMod& mod);
