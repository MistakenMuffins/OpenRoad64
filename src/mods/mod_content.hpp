// What the gameplay mods have for a race, such as bikes, for whoever only wants to choose from it.
#pragma once

#include <span>

#include "game/world.hpp"
#include "mods/mod.hpp"

// In the order to load. If a mod is broken nothing is added, as no race would begin with it either: gives back what is wrong, or "".
std::string addModContent(std::span<const Mod> mods, Content& content);
