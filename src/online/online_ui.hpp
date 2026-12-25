// What scripts see and do in an online game: online.players(), online.say() and so on, in the lobby and during a race. How
// one gets into a game is the race page's.
#pragma once

#include <functional>

#include "game/world.hpp"
#include "mods/ui_scripts.hpp"
#include "online_game.hpp"

// Before the scripts load. `game` gives null while there is none.
void addLobbyFunctions(UiScripts& scripts, std::function<OnlineGame*()> game);

// A race as setup.race() and online.race() give it.
UiValue::Fields raceFields(const TextId& track, const RaceRules& rules);
