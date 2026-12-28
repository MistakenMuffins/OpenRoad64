// Puts a prop into the map as if it had always stood there. So it is drawn, one crashes into it, the computer's riders keep
// away from it and its lamps shine, all by the same code as for the original's own.
#pragma once

#include <functional>
#include <optional>

#include "assets/world_map.hpp"
#include "world_file.hpp"

// Gives a cell that is to be changed.
using CellToChange = std::function<WorldCell&(std::size_t number)>;

// Which kind of thing this model is. None: it isn't solid, or nothing stands beside the roads that looks so.
std::optional<int> solidKindOf(const WorldMap& map, const TextId& model);
// A post has the same scale each way across, as it is round.
Vec3f possibleScale(const ObjectKind& kind, Vec3f scale);
SceneryItem sceneryOf(const WorldMap& map, int kind, const WorldProp& prop);

// The number of a cell and one of its squares, at a place in metres.
struct SquarePlace {
    std::size_t cell = 0;
    std::size_t square = 0;
};
std::optional<SquarePlace> squareAt(const WorldMap& map, float x, float y);

// False if there is no such kind of thing, or no ground at all there.
bool addProp(const WorldMap& map, const WorldProp& prop, const CellToChange& change);
