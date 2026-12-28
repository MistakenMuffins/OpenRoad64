// Mods and scripts for the tests of the network: a few plain rules instead of Lua.
#pragma once

#include <functional>
#include <memory>
#include <string>

#include "net/messages.hpp"

TextId textId(const std::string& text);

// The file rules.txt has lines like
//   bike base:starter 90           with the engine's torque; else it is as the first bike
//   track base:other               the same way as the first track
//   broken                         and the mod doesn't load
Mod testMod(const std::string& id, std::uint32_t version, const std::string& rules, ModKind kind = ModKind::GAMEPLAY);
Mod baseMod();  // adds nothing: the bikes and tracks are those of made_up_world.hpp
// Text that fills this many bytes, none of it alike.
std::string filler(std::size_t bytes);

// What the test wants the host's scripts to do, and what was called.
struct ScriptPlan {
    std::function<void(World&)> on_step;
    std::function<void(World&, RiderId attacker, RiderId victim)> on_hit;
    int race_starts = 0;
    int hits = 0;
    int blows = 0;
    int pickups = 0;
    int people_hit = 0;
    int finishes = 0;
};
MakeScripts makeTestScripts(std::shared_ptr<ScriptPlan> plan = std::make_shared<ScriptPlan>());
