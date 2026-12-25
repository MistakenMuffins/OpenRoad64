// The bikes and tracks of the player's ROM, ready to be ridden.
#pragma once

#include "assets/assets.hpp"
#include "game/world.hpp"

// All bikes and all tracks with the path through each: once, after loadAssets(). It takes a moment. A track whose roads
// don't lead to its finish is left out. The names for players are langText(kind.name_key).
Content raceContent(const Assets& assets);
