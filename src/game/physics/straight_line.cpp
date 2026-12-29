#include "game/physics/straight_line.hpp"

#include <algorithm>
#include <cmath>

#include "game/core/numbers.hpp"
#include "game/physics/ground.hpp"
#include "game/physics/static_things.hpp"

namespace {

constexpr Vec3f UP = {0, 0, 1};

Vec3f higher(const Vec3f& place, float metres) { return {place.x, place.y, place.z + metres}; }

class Line {
public:
    Line(const World& world, const WorldMap& map, const Vec3f& from, const Vec3f& to) : m_world(world), m_map(map), m_from(from), m_way(RR_vec3Sub(to, from)) {}

    LineSearch run() {
        for (const PlacedObject& object : m_world.placed_objects) {
            const ObjectKind& kind = m_map.object_kinds[static_cast<std::size_t>(object.kind)];
            if (kind.is_box && !kind.is_pickup) {
                meetBox(boxOf(kind, object.position, object.rotation));
            }
        }
        // Column after column of the world's squares, and in each those that the line goes through.
        const int first = nearestStaticSquare(m_map, m_from.x);
        const int last = nearestStaticSquare(m_map, m_from.x + m_way.x);
        const int step = last < first ? -1 : 1;
        for (int x = first;; x += step) {
            const float leaves = x == last ? 1 : partAt(x + (step > 0 ? 1 : 0));
            const float enters = x == first ? 0 : partAt(x + (step > 0 ? 0 : 1));
            meetColumn(x, enters, leaves);
            if (x == last || m_nearest <= leaves) {
                break;
            }
        }
        LineSearch search;
        search.looked_at = m_looked_at;
        if (m_nearest <= 1) {
            search.met = RR_vec3Add(m_from, RR_vec3Scale(m_way, m_nearest));
        }
        return search;
    }

private:
    // The part of the way after which it crosses the western edge of a column.
    float partAt(int column) const {
        const float half = static_cast<float>(m_map.width * m_map.cell_size) * 0.5f / GROUND_UNITS_PER_METRE;
        return m_way.x != 0 ? RR_clampF((static_cast<float>(column) * STATIC_SQUARE_SIZE - half - m_from.x) / m_way.x, 0, 1) : 0;
    }

    void meetColumn(int x, float enters, float leaves) {
        constexpr float ROOM = 0.5f;  // metres: rather one square too many
        const float a = m_from.y + m_way.y * enters;
        const float b = m_from.y + m_way.y * leaves;
        const int last = nearestStaticSquare(m_map, RR_maxF(a, b) + ROOM);
        for (int y = nearestStaticSquare(m_map, RR_minF(a, b) - ROOM); y <= last; y++) {
            const int cell_number = x / WorldCell::SQUARES * m_map.width + y / WorldCell::SQUARES;
            const WorldCell& cell = m_map.cells[static_cast<std::size_t>(cell_number)];
            if (cell.exists) {
                const CellSquare& square = cell.square(x % WorldCell::SQUARES, y % WorldCell::SQUARES);
                meetGround(cell, cell_number, square.ground);
                meetWalls(cell, square.walls);
                meetScenery(cell, square.scenery);
            }
        }
    }

    void meetGround(const WorldCell& cell, int cell_number, const ListPart& list) {
        constexpr float CORNER_UNIT = 0.5f / GROUND_UNITS_PER_METRE;
        constexpr float SEEN_FROM_BELOW = 0.14f;  // as in ground.cpp; its corners go round clockwise
        for (std::uint32_t i = 0; i < list.count; i++) {
            const GroundGroup& group = cell.ground_groups[list.first + i];
            const float height = m_world.content.ride_tuning.surfaces[group.surface].height;
            for (std::uint32_t j = 0; j < group.triangle_count; j++) {
                const std::array<std::uint32_t, 3>& corners = cell.ground_triangles[group.first_triangle + j];
                const auto placeOfCorner = [&](std::uint32_t number) {
                    const GroundCorner& corner = cell.ground_corners[number];
                    return Vec3f{cell.middle.x + static_cast<float>(corner.x) / GROUND_UNITS_PER_METRE, cell.middle.y + static_cast<float>(corner.y) / GROUND_UNITS_PER_METRE,
                                 static_cast<float>(corner.z) * CORNER_UNIT + height};
                };
                const Vec3f a = placeOfCorner(corners[0]), b = placeOfCorner(corners[1]), c = placeOfCorner(corners[2]);
                const std::optional<float> part = meet(a, b, c);
                if (!part) {
                    continue;
                }
                Vec3f normal = RR_vec3Cross(RR_vec3Sub(b, a), RR_vec3Sub(c, a));
                RR_vec3Normalize(normal);
                const Vec3f place = RR_vec3Add(m_from, RR_vec3Scale(m_way, *part));
                if (normal.z <= SEEN_FROM_BELOW && !isUnderRoad(m_map, {cell_number, corners}, place.x * GROUND_UNITS_PER_METRE, place.y * GROUND_UNITS_PER_METRE, place.z)) {
                    m_nearest = *part;
                }
            }
        }
    }

    void meetWalls(const WorldCell& cell, const ListPart& list) {
        for (std::uint32_t i = 0; i < list.count; i++) {
            const Wall& wall = cell.walls[cell.wall_numbers[list.first + i]];
            switch (wall.kind) {
                case WallKind::SHEET: meetFlat(wall.a, wall.b, higher(wall.b, wall.height), higher(wall.a, wall.height)); break;
                case WallKind::BOX: meetBox(wall); break;
                case WallKind::TRIANGLE: note(meet(wall.a, wall.b, wall.c)); break;
            }
        }
    }

    void meetScenery(const WorldCell& cell, const ListPart& list) {
        for (std::uint32_t i = 0; i < list.count; i++) {
            const SceneryItem& item = cell.scenery[cell.scenery_numbers[list.first + i]];
            const ObjectKind& kind = m_map.object_kinds[static_cast<std::size_t>(item.kind)];
            if (kind.is_box && !kind.is_pickup && !isTaken(item)) {
                meetBox(boxOf(kind, item.position, item.rotation, item.scale));
            }
        }
    }

    bool isTaken(const SceneryItem& item) const {
        return std::ranges::any_of(m_world.taken_things, [&](std::uint32_t number) {
            const StandingThing& thing = m_world.content.things->standing[number];
            return thing.model == item.model && RR_vec3DistanceSq(thing.position, item.position) == 0;
        });
    }

    void meetBox(const Wall& box) {
        Vec3f along = RR_vec3Sub(box.a, box.b);
        RR_vec3Normalize(along);
        const Vec3f back = RR_vec3Scale(RR_vec3Cross(UP, along), -box.thickness);
        const std::array<Vec3f, 4> low = {box.a, {box.b.x, box.b.y, box.a.z}, {box.b.x + back.x, box.b.y + back.y, box.a.z}, {box.a.x + back.x, box.a.y + back.y, box.a.z}};
        for (std::size_t i = 0; i < low.size(); i++) {
            const Vec3f& next = low[(i + 1) % low.size()];
            meetFlat(low[i], next, higher(next, box.height), higher(low[i], box.height));
        }
        meetFlat(higher(low[0], box.height), higher(low[1], box.height), higher(low[2], box.height), higher(low[3], box.height));
    }

    // Four corners, one after the other.
    void meetFlat(const Vec3f& a, const Vec3f& b, const Vec3f& c, const Vec3f& d) {
        note(meet(a, b, c));
        note(meet(a, c, d));
    }

    void note(const std::optional<float>& part) { m_nearest = part.value_or(m_nearest); }

    // The part of the way after which it goes through the triangle, from either side. Nothing if something nearer is known.
    std::optional<float> meet(const Vec3f& a, const Vec3f& b, const Vec3f& c) {
        m_looked_at++;
        const Vec3f ab = RR_vec3Sub(b, a), ac = RR_vec3Sub(c, a);
        const Vec3f across = RR_vec3Cross(m_way, ac);
        const float facing = RR_vec3Dot(ab, across);
        if (facing == 0) {
            return std::nullopt;
        }
        const Vec3f from_a = RR_vec3Sub(m_from, a);
        const float u = RR_vec3Dot(from_a, across) / facing;
        const Vec3f up = RR_vec3Cross(from_a, ab);
        const float v = RR_vec3Dot(m_way, up) / facing;
        const float part = RR_vec3Dot(ac, up) / facing;
        return u >= 0 && v >= 0 && u + v <= 1 && part >= 0 && part <= 1 && part < m_nearest ? std::optional(part) : std::nullopt;
    }

    const World& m_world;
    const WorldMap& m_map;
    Vec3f m_from;
    Vec3f m_way;
    float m_nearest = 2;  // more than 1: nothing yet
    int m_looked_at = 0;
};

}  // namespace

LineSearch lookAlong(const World& world, const WorldMap& map, const Vec3f& from, const Vec3f& to) { return Line(world, map, from, to).run(); }
