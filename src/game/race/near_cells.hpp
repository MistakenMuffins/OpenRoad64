// Which part of the map is there for the players. The original has only the cells around its cameras in its memory:
// vehicles and people elsewhere are gone. From RR_worldUpdate in the decomp's src/world/world.c, for one view.
//
// The original goes by where the camera looks. Here it is where the road goes, as every PC has to come to the same.
#pragma once

#include <vector>

#include "game/race/track_path.hpp"
#include "game/world.hpp"

class NearCells {
public:
    // Around every player, or around all riders if nobody plays.
    NearCells(const World& world, const TrackPath& path, const WorldMap& map);
    bool has(const Vec3f& place) const;

private:
    struct Area {
        int min_x = 0, max_x = 0, min_y = 0, max_y = 0;  // cells of the map
    };
    Area around(const TrackPath& path, const Rider& rider) const;
    int cellAt(float place) const;  // one of its two numbers

    const WorldMap& m_map;
    std::vector<Area> m_areas;
};
