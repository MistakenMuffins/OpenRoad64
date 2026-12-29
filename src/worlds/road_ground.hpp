// The ground as the physics knows it, and how a drawn road becomes a part of it.
#pragma once

#include <vector>

#include "added_props.hpp"
#include "road_maker.hpp"

constexpr float HEIGHT_STEP = 0.125f;  // metres: the corners of the original's ground have no finer heights

// So far a drawn road reaches over the ground beside it, and the ground below the road. A wheel changes from one to the other
// there, and there never is a gap between them through which one would fall out of the world.
constexpr float ROAD_OVERLAP = 0.12f;

struct GroundSample {
    float height = 0;  // in metres
    Surface surface = Surface::NONE;
    std::array<std::uint8_t, 3> color{};
};
// The ground at that place whose height comes nearest to `height`. Nothing where there is none.
std::optional<GroundSample> groundNear(const WorldMap& map, float x, float y, float height);

// Puts the road into the squares that it goes through. The original's triangles stay as they are; the road only covers them.
// `number`: from 1, above those of the roads that are there already.
void layRoad(const WorldMap& map, const RoadShape& shape, int number, const CellToChange& change);
