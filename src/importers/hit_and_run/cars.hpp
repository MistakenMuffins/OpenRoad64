// The game's cars, as models that stand on the ground.
#pragma once

#include <optional>
#include <string>
#include <vector>

#include "game_disc.hpp"

// "famil_v" and so on.
std::vector<std::string> carNames(const GameDisc& disc);
// A .glb file. Null if the file has no car that our models can hold.
std::optional<std::string> readCar(GameDisc& disc, const std::string& name);
