// The buildings of the world. In the original they are only walls and roofs among the triangles of the ground, a cell at a time.
// Here those that touch each other are put together again, so that one can look at a whole building.
#pragma once

#include <vector>

#include "model.hpp"
#include "world_map.hpp"

struct Building {
    TextId texture;  // the one that covers most of its walls
    Model model;     // it stands on 0, with its middle over 0 0; only what is drawn, in one bone
};
// Of those with the same pictures only one, whatever their size, in the order of their pictures' names.
std::vector<Building> findBuildings(const WorldMap& world);
