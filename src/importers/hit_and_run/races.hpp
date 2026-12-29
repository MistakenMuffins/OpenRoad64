// The street races of the game, as ways over the ground of a level. The game only knows places that one has to get to in turn;
// the way between them follows its roads.
#pragma once

#include <string>
#include <vector>

#include "game/core/vec.hpp"
#include "game_disc.hpp"
#include "level.hpp"

struct StreetRace {
    std::string name;
    bool is_loop = false;
    float width = 0;
    std::vector<Vec3f> way;  // in the game's own axes
};

// All of them that are long enough. `number` is that of the level.
std::vector<StreetRace> streetRacesOf(GameDisc& disc, const Level& level, int number);
