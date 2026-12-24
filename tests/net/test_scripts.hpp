// Mods and scripts for the tests of the network: a few plain rules instead of Lua.
#pragma once

#include <functional>
#include <memory>
#include <string>

#include "net/messages.hpp"

TextId textId(const std::string& text);

// The file rules.txt has lines like
//   bike base:starter 45 14        with top speed and acceleration
//   track base:track_1 5000        with the length
//   broken                         and the mod doesn't load
Mod testMod(const std::string& id, std::uint32_t version, const std::string& rules, ModKind kind = ModKind::GAMEPLAY);
Mod baseMod();
// Text that fills this many bytes, none of it alike.
std::string filler(std::size_t bytes);

// What the test wants the host's scripts to do, and what was called.
struct ScriptPlan {
    std::function<void(World&)> on_step;
    int race_starts = 0;
    int hits = 0;
    int finishes = 0;
};
MakeScripts makeTestScripts(std::shared_ptr<ScriptPlan> plan = std::make_shared<ScriptPlan>());
