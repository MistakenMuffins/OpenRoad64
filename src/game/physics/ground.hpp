// Finding the ground under a point. From the decomp's src/world/ground.c and ground_update.c, where a
// GroundPoint is called Obj.
//
// The original keeps only the cells near the players in memory, and somebody far away from them has no
// ground: he rides at height 0. We always have the whole world, so everybody has ground.
#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include "assets/world_map.hpp"
#include "game/physics/tuning.hpp"

// Where to look for ground.
struct Ground {
    const WorldMap& map;
    const SurfaceTunings& surfaces;
};

// One triangle of the ground, by the numbers of its corners in its cell.
struct GroundTriangle {
    static constexpr int NO_CELL = -1;

    int cell = NO_CELL;  // in WorldMap::cells
    std::array<std::uint32_t, 3> corners{};

    explicit operator bool() const { return cell != NO_CELL; }
};

struct GroundFind {
    GroundTriangle triangle = {};
    Vec3f normal = {0, 0, 1};
    Surface surface = Surface::ROAD;
};

// A point that looks for the ground below it, and what it found. x, y and z are in ground units: 4 times
// a position. z is where the point is before a search and the height of the ground after it.
struct GroundPoint {
    float x = 0, y = 0, z = 0;
    // Where it was at the last search. What was found then can lie in another cell, next to this one.
    int searched_cell = GroundTriangle::NO_CELL;
    GroundFind now;
    GroundFind before;  // is tried first if it isn't on `now` any more
    std::array<std::uint8_t, 3> color = {0x80, 0x80, 0x80};  // of the ground there
};

constexpr float LOWEST_GROUND = -250;  // metres; all ground is above it, so a search from there finds the lowest

// Whether a road of a mod lies over a triangle of a cell at this place. The place is in ground units, and `height` is that of
// the triangle there, in metres. Always false in the original's world.
bool isUnderRoad(const WorldMap& map, const GroundTriangle& triangle, float x, float y, float height);

void RR_objInit(GroundPoint& point);   // nothing found yet; x, y and z stay
void RR_objReset(GroundPoint& point);  // forgets only what was found before
// Hands on what `from` has found as the thing that `to` tries first. For points close to each other, like
// a bike's wheels.
void RR_objCopy(const GroundPoint& from, GroundPoint& to);

// False if there is no ground: then z is 0 and the normal points up.
bool RR_objUpdateGround(const Ground& ground, GroundPoint& point);
// With `reset` it forgets the triangles it knows and searches anew.
bool RR_objUpdateGroundReset(const Ground& ground, GroundPoint& point, bool reset);

// All ground at a place, also what is below a bridge, in no order. In metres, and for whoever asks once: the race's own search is above.
struct GroundLevel {
    float height = 0;
    Surface surface = Surface::ROAD;
};
std::vector<GroundLevel> groundLevels(const Ground& ground, float x, float y);
