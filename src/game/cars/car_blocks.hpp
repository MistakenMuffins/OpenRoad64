// What stands on the road ahead of a free car and never moves: walls, pillars, buildings. From the RoadMap, so only along roads. Only for
// car_others.cpp.
#pragma once

#include <vector>

#include "game/cars/car_road.hpp"

struct BlockAhead {
    float along = 0;        // metres ahead of the car, to its middle
    float half_length = 0;
    float offset = 0;       // metres to the right of the road's middle, as the car sees it
    float half_width = 0;
    CarSpot spot;           // of the road beside it
};

// Those that the car would touch, up to so many metres ahead. Those on the shoulders only if it asks for them.
std::vector<BlockAhead> blocksAhead(const CarSelf& self, const CarRoad& road, float metres, bool with_shoulders);
