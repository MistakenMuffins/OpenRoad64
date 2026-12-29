#include "game/race/near_cells.hpp"

#include <algorithm>
#include <cmath>

#include "game/core/numbers.hpp"
#include "game/race/rules.hpp"

NearCells::NearCells(const World& world, const TrackPath& path, const WorldMap& map) : m_map(map) {
    const bool has_players = playerCount(world) > 0;
    for (const auto [id, rider] : world.riders) {
        if (rider.control == RiderControl::PLAYER || !has_players) {
            m_areas.push_back(around(path, rider));
        }
    }
}

bool NearCells::has(const Vec3f& place) const {
    const int x = cellAt(place.x);
    const int y = cellAt(place.y);
    return std::ranges::any_of(m_areas, [&](const Area& area) { return area.min_x <= x && x <= area.max_x && area.min_y <= y && y <= area.max_y; });
}

NearCells::Area NearCells::around(const TrackPath& path, const Rider& rider) const {
    constexpr int AHEAD = 3;
    constexpr int BEHIND = 1;
    constexpr int BESIDE = 2;
    constexpr float SLANTED = 0.38268343f;  // the sine of 22.5 degrees
    const Vec2f way = RR_bezier2Tangent(path.nodeCurve(rider.info.node), RR_clampF(rider.info.t, 0, 1));
    const bool is_slanted = std::fabs(way.x) > SLANTED && std::fabs(way.y) > SLANTED;
    const auto range = [&](int cell, float part, bool is_along, int& low, int& high) {
        const int ahead = is_slanted ? AHEAD - 1 : is_along ? AHEAD : BESIDE;
        const int behind = is_slanted || is_along ? BEHIND : BESIDE;
        low = cell - (part < 0 ? ahead : behind);
        high = cell + (part < 0 ? behind : ahead);
    };
    const bool is_along_x = std::fabs(way.x) > std::fabs(way.y);
    const Vec3f& place = rider.machine.body.pos;
    Area area;
    range(cellAt(place.x), way.x, is_along_x, area.min_x, area.max_x);
    range(cellAt(place.y), way.y, !is_along_x, area.min_y, area.max_y);
    return area;
}

int NearCells::cellAt(float place) const {
    const auto half = static_cast<float>(m_map.width * m_map.cell_size >> 1);
    return wholePart((place * GROUND_UNITS_PER_METRE + half) / static_cast<float>(m_map.cell_size));
}
