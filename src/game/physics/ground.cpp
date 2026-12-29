#include "game/physics/ground.hpp"

#include <cmath>
#include <optional>

#include "game/core/numbers.hpp"
#include "game/physics/static_things.hpp"

namespace {

constexpr float HEIGHT_TO_GROUND_UNITS = GROUND_UNITS_PER_METRE;  // for SurfaceTuning::height
constexpr float CORNER_HEIGHT = 0.5f;                             // a corner's z counts half
constexpr float SEEN_FROM_BELOW = -0.14f;                         // a normal that points down more than this

struct Sample {
    float height = 0;  // in ground units, without that of the surface
    std::array<std::uint8_t, 3> color{};
};

// The original blends in whole numbers, and makes 64 to 255 of 0 to 255.
std::uint8_t blendColor(int p, int o, int q, float u, float v) {
    const auto mean = static_cast<std::uint8_t>(RR_barycentric(static_cast<float>(p), static_cast<float>(o), static_cast<float>(q), u, v));
    return static_cast<std::uint8_t>((mean * 3 >> 2) + 64);
}

// Height and light of a triangle at (x, y) from its cell's middle. Nothing if that is outside of it, or
// if its corners go round the wrong way. `margin`: so far around it counts too, in ground units.
std::optional<Sample> RR_vtxTriangleSample(const GroundCorner& p, const GroundCorner& o, const GroundCorner& q, float x, float y, float margin) {
    const float px = p.x - o.x;
    const float qx = q.x - o.x;
    const float py = p.y - o.y;
    const float qy = q.y - o.y;
    const float area = qy * px - py * qx;
    if (area == 0) {
        return std::nullopt;
    }
    const float dx = o.x - x;
    const float dy = o.y - y;
    float u = dy * qx - dx * qy;
    float v = py * dx - px * dy;
    const float outside = margin > 0 ? -margin * (std::fabs(px) + std::fabs(py) + std::fabs(qx) + std::fabs(qy)) : 0;
    if (!(u >= outside && v >= outside && u + v <= area - outside)) {
        return std::nullopt;
    }
    const float inverse = 1 / area;
    u *= inverse;
    v *= inverse;
    Sample sample;
    sample.height = RR_barycentric(p.z, o.z, q.z, u, v) * CORNER_HEIGHT;
    for (std::size_t i = 0; i < sample.color.size(); i++) {
        sample.color[i] = blendColor(p.color[i], o.color[i], q.color[i], u, v);
    }
    return sample;
}

// The number of the mod's road that a corner belongs to, or 0.
int roadOf(const WorldCell& cell, std::uint32_t corner) {
    int road = 0;
    for (const RoadCorners& corners : cell.road_corners) {
        road = corner >= corners.first ? corners.road : road;
    }
    return road;
}

std::optional<Sample> sampleAlone(const WorldCell& cell, const std::array<std::uint32_t, 3>& corners, const GroundPoint& point) {
    // The corners of a mod's road aren't whole numbers: between two of its triangles a point might be in neither.
    constexpr float MARGIN = 0.002f;
    const float margin = roadOf(cell, corners[0]) > 0 ? MARGIN : 0;
    return RR_vtxTriangleSample(cell.ground_corners[corners[0]], cell.ground_corners[corners[1]], cell.ground_corners[corners[2]],
                                point.x - cell.middle.x * GROUND_UNITS_PER_METRE, point.y - cell.middle.y * GROUND_UNITS_PER_METRE, margin);
}

float cornerHeight(const GroundCorner& from, const GroundCorner& to) {
    return (to.z - from.z) * CORNER_HEIGHT;
}

Vec3f triangleNormal(const GroundCorner& a, const GroundCorner& b, const GroundCorner& c) {
    const Vec3f to_a = {a.x - b.x, a.y - b.y, cornerHeight(b, a)};
    const Vec3f to_c = {c.x - b.x, c.y - b.y, cornerHeight(b, c)};
    Vec3f normal = RR_vec3Cross(to_a, to_c);
    RR_vec3Normalize(normal);
    return normal;
}

// The number of the cell under the point, or NO_CELL if nothing is there.
int RR_objFindCell(const WorldMap& map, const GroundPoint& point) {
    const int half = map.width * map.cell_size >> 1;
    const auto column = [&](float place) {
        // Cut down to a byte, as in the original.
        return static_cast<std::uint8_t>(wholePart((place + static_cast<float>(half)) / static_cast<float>(map.cell_size)));
    };
    const int x = column(point.x);
    const int y = column(point.y);
    if (x >= map.width || y >= map.width || !map.cell(x, y).exists) {
        return GroundTriangle::NO_CELL;
    }
    return x * map.width + y;
}

// The triangles of the point's square of its cell.
ListPart RR_objFindItem(const WorldMap& map, const WorldCell& cell, const GroundPoint& point) {
    const int half = map.width * map.cell_size >> 1;
    const int square_size = map.cell_size / WorldCell::SQUARES;
    const auto square = [&](float place) {
        return static_cast<std::uint8_t>(wholePart(place + static_cast<float>(half)) % map.cell_size / square_size);
    };
    const int x = square(point.x);
    const int y = square(point.y);
    // Just outside of the world the numbers are too large, and the original takes the last list.
    constexpr int LAST = WorldCell::SQUARES - 1;
    return x <= LAST && y <= LAST ? cell.square(x, y).ground : cell.square(LAST, LAST).ground;
}

// Not where a road of a mod covers the triangle.
std::optional<Sample> sampleTriangle(const WorldMap& map, const GroundTriangle& triangle, const GroundPoint& point) {
    const std::optional<Sample> sample = sampleAlone(map.cells[triangle.cell], triangle.corners, point);
    return sample && isUnderRoad(map, triangle, point.x, point.y, sample->height / GROUND_UNITS_PER_METRE) ? std::nullopt : sample;
}

// Looks at all triangles of the square that (x, y) is in. In a group, the first one lower than the point
// ends the search there; of those from several groups the highest wins. If none is lower, it takes the
// lowest one above. Triangles seen from below don't count.
bool RR_objFindGround(const Ground& ground, int cell_number, GroundPoint& point) {
    const WorldCell& cell = ground.map.cells[cell_number];
    const ListPart list = RR_objFindItem(ground.map, cell, point);
    const float start_z = point.z;
    bool is_above = false;  // found one at the point's height or above
    bool is_below = false;  // found one below it
    float highest = -12000;
    float lowest = 12000;

    for (std::uint32_t i = 0; i < list.count; i++) {
        const GroundGroup& group = cell.ground_groups[list.first + i];
        for (std::uint32_t j = 0; j < group.triangle_count; j++) {
            const std::array<std::uint32_t, 3>& corners = cell.ground_triangles[group.first_triangle + j];
            const std::optional<Sample> sample = sampleTriangle(ground.map, {cell_number, corners}, point);
            if (!sample) {
                continue;
            }
            float ground_z = sample->height;
            if (is_below) {
                if (ground_z > start_z) {
                    continue;
                }
                if (ground_z < highest) {
                    break;
                }
            } else if (is_above && ground_z > lowest) {
                continue;
            }
            const Vec3f normal =
                triangleNormal(cell.ground_corners[corners[0]], cell.ground_corners[corners[1]], cell.ground_corners[corners[2]]);
            if (normal.z < SEEN_FROM_BELOW) {
                continue;
            }
            highest = ground_z > highest ? ground_z : highest;
            lowest = ground_z < lowest ? ground_z : lowest;
            ground_z += ground.surfaces[group.surface].height * HEIGHT_TO_GROUND_UNITS;
            point.now = {{cell_number, corners}, normal, group.surface};
            point.color = sample->color;
            point.z = ground_z;
            if (ground_z >= start_z) {
                is_above = true;
            } else {
                is_below = true;
                highest = ground_z;
            }
            if (is_below) {
                break;
            }
        }
    }
    return is_above || is_below;
}

}  // namespace

bool isUnderRoad(const WorldMap& map, const GroundTriangle& triangle, float x, float y, float height) {
    constexpr float FAR_ABOVE = 2.5f, FAR_BELOW = 6.5f;  // metres: a bridge over the road stays, and what it leads over
    GroundPoint point;
    point.x = x;
    point.y = y;
    const int cell_number = RR_objFindCell(map, point);
    if (cell_number == GroundTriangle::NO_CELL || map.cells[cell_number].road_corners.empty()) {
        return false;
    }
    const WorldCell& cell = map.cells[cell_number];
    const int own_road = roadOf(map.cells[triangle.cell], triangle.corners[0]);
    const ListPart list = RR_objFindItem(map, cell, point);
    for (std::uint32_t i = 0; i < list.count; i++) {
        const GroundGroup& group = cell.ground_groups[list.first + i];
        for (std::uint32_t j = 0; group.covers && group.road > own_road && j < group.triangle_count; j++) {
            if (const std::optional<Sample> road = sampleAlone(cell, cell.ground_triangles[group.first_triangle + j], point)) {
                const float above = height - road->height / GROUND_UNITS_PER_METRE;
                if (above < FAR_ABOVE && above > -FAR_BELOW) {
                    return true;
                }
            }
        }
    }
    return false;
}

void RR_objReset(GroundPoint& point) {
    point.before = {};
}

void RR_objInit(GroundPoint& point) {
    const GroundPoint fresh;
    point.searched_cell = fresh.searched_cell;
    point.now = fresh.now;
    point.color = fresh.color;
    RR_objReset(point);
}

void RR_objCopy(const GroundPoint& from, GroundPoint& to) {
    to.before = from.now;
}

// It is called all the time, so it tries the cheap things first: the triangle it was on, if it still is in
// the same cell, then the one from before. Only then does it search.
bool RR_objUpdateGround(const Ground& ground, GroundPoint& point) {
    const int cell_number = RR_objFindCell(ground.map, point);
    if (cell_number != GroundTriangle::NO_CELL) {
        const bool is_same_cell = cell_number == point.searched_cell && cell_number == point.now.triangle.cell;
        point.searched_cell = cell_number;
        std::optional<Sample> sample;
        if (is_same_cell) {
            sample = sampleTriangle(ground.map, point.now.triangle, point);
        }
        if (!sample && point.before.triangle) {
            sample = sampleTriangle(ground.map, point.before.triangle, point);
            if (sample) {
                point.now = point.before;
            }
        }
        if (sample) {
            point.color = sample->color;
            point.z = sample->height + ground.surfaces[point.now.surface].height * HEIGHT_TO_GROUND_UNITS;
            return true;
        }
    }
    point.now.triangle = {};
    point.before.triangle = {};
    if (cell_number != GroundTriangle::NO_CELL && RR_objFindGround(ground, cell_number, point)) {
        return true;
    }
    point.z = 0;
    point.now.normal = {0, 0, 1};
    return false;
}

bool RR_objUpdateGroundReset(const Ground& ground, GroundPoint& point, bool reset) {
    if (reset) {
        point.now.triangle = {};
        point.before.triangle = {};
    }
    return RR_objUpdateGround(ground, point);
}

std::vector<GroundLevel> groundLevels(const Ground& ground, float x, float y) {
    std::vector<GroundLevel> levels;
    if (staticSquareAt(ground.map, x) == NO_STATIC_SQUARE || staticSquareAt(ground.map, y) == NO_STATIC_SQUARE) {
        return levels;  // RR_objFindCell goes round the world there
    }
    GroundPoint point;
    point.x = x * GROUND_UNITS_PER_METRE;
    point.y = y * GROUND_UNITS_PER_METRE;
    const int cell_number = RR_objFindCell(ground.map, point);
    if (cell_number == GroundTriangle::NO_CELL) {
        return levels;
    }
    const WorldCell& cell = ground.map.cells[cell_number];
    const ListPart list = RR_objFindItem(ground.map, cell, point);
    for (std::uint32_t i = 0; i < list.count; i++) {
        const GroundGroup& group = cell.ground_groups[list.first + i];
        for (std::uint32_t j = 0; j < group.triangle_count; j++) {
            const std::array<std::uint32_t, 3>& corners = cell.ground_triangles[group.first_triangle + j];
            const std::optional<Sample> sample = sampleTriangle(ground.map, {cell_number, corners}, point);
            const auto normalUp = [&] { return triangleNormal(cell.ground_corners[corners[0]], cell.ground_corners[corners[1]], cell.ground_corners[corners[2]]).z; };
            if (sample && normalUp() >= SEEN_FROM_BELOW) {
                levels.push_back({sample->height / GROUND_UNITS_PER_METRE + ground.surfaces[group.surface].height, group.surface});
            }
        }
    }
    return levels;
}
