#include "game/riders/clear_line.hpp"

#include <algorithm>
#include <cmath>

#include "game/core/numbers.hpp"
#include "game/things/taken_things.hpp"

namespace {

constexpr float LOW = 0.4f;           // metres above the ground: a bike rides over what is lower ...
constexpr float HIGH = 2;             // ... and under what is higher

struct Line {
    Vec2f from;
    Vec2f to;
};

float cross(const Vec2f& a, const Vec2f& b) { return a.x * b.y - a.y * b.x; }

bool areCrossing(const Line& a, const Line& b) {
    const auto are_apart = [](const Line& line, const Vec2f& p, const Vec2f& q) {
        const Vec2f way = RR_vec2Sub(line.to, line.from);
        return (cross(way, RR_vec2Sub(p, line.from)) > 0) != (cross(way, RR_vec2Sub(q, line.from)) > 0);
    };
    return are_apart(a, b.from, b.to) && are_apart(b, a.from, a.to);
}

float distanceBetween(const Line& a, const Line& b) {
    if (areCrossing(a, b)) {
        return 0;
    }
    return std::min({RR_vec2SegmentDistance(a.from, a.to, b.from), RR_vec2SegmentDistance(a.from, a.to, b.to), RR_vec2SegmentDistance(b.from, b.to, a.from),
                     RR_vec2SegmentDistance(b.from, b.to, a.to)});
}

bool isInHeight(float bottom, float top, float ground) { return bottom < ground + HIGH && top > ground + LOW; }

bool stopsAt(const Wall& wall, const Line& line, float ground, float half_width) {
    const Vec2f a = RR_vec3ToVec2(wall.a);
    const Vec2f b = RR_vec3ToVec2(wall.b);
    if (wall.kind == WallKind::TRIANGLE) {
        const Vec2f c = RR_vec3ToVec2(wall.c);
        const float bottom = std::min({wall.a.z, wall.b.z, wall.c.z});
        const float top = std::max({wall.a.z, wall.b.z, wall.c.z});
        return isInHeight(bottom, top, ground) && std::min({distanceBetween(line, {a, b}), distanceBetween(line, {b, c}), distanceBetween(line, {c, a})}) < half_width;
    }
    return isInHeight(RR_minF(wall.a.z, wall.b.z), RR_maxF(wall.a.z, wall.b.z) + wall.height, ground) && distanceBetween(line, {a, b}) < half_width + wall.thickness;
}

// Of the square of the map that the piece ends in: the pieces are much shorter than a square.
bool isSquareClear(const Ride& ride, const Line& piece, float ground, float half_width) {
    const WorldMap& map = ride.ground.map;
    constexpr int SQUARES = WorldCell::SQUARES;
    const int half = map.width * map.cell_size >> 1;
    const int square_size = map.cell_size / SQUARES;
    const auto square_at = [&](float place) { return static_cast<int>(std::floor((place * GROUND_UNITS_PER_METRE + static_cast<float>(half)) / static_cast<float>(square_size))); };
    const int x = square_at(piece.to.x);
    const int y = square_at(piece.to.y);
    const int most = map.width * SQUARES;
    if (x < 0 || y < 0 || x >= most || y >= most) {
        return false;
    }
    const WorldCell& cell = map.cells[static_cast<std::size_t>(x / SQUARES * map.width + y / SQUARES)];
    if (!cell.exists) {
        return false;
    }
    const CellSquare& things = cell.square(x % SQUARES, y % SQUARES);
    for (std::uint32_t i = 0; i < things.walls.count; i++) {
        if (stopsAt(cell.walls[cell.wall_numbers[things.walls.first + i]], piece, ground, half_width)) {
            return false;
        }
    }
    for (std::uint32_t i = 0; i < things.scenery.count; i++) {
        const SceneryItem& item = cell.scenery[cell.scenery_numbers[things.scenery.first + i]];
        if (std::fabs(item.position.z - ground) < 4 && RR_vec2SegmentDistance(piece.from, piece.to, RR_vec3ToVec2(item.position)) < item.radius + half_width && !isTaken(ride.world, item)) {
            return false;
        }
    }
    return true;
}

bool isForBikes(Surface surface) {
    return surface != Surface::NONE && surface != Surface::WATER && surface != Surface::BUILDING && surface != Surface::TREES && surface != Surface::FENCE_BRICK &&
           surface != Surface::FENCE_METAL && surface != Surface::FENCE_WOOD;
}

}  // namespace

bool isClearLine(const Ride& ride, const Vec3f& from, const Vec2f& to, float half_width) {
    constexpr float PIECE = 2;        // metres
    constexpr float STEEPEST = 0.5f;  // up or down for each metre
    constexpr float ABOVE = 1.5f;     // from so high above the last piece it looks down for the next
    constexpr float FARTHEST = 500;
    const Vec2f start = RR_vec3ToVec2(from);
    const float length = RR_vec2Distance(start, to);
    if (!(length < FARTHEST)) {
        return false;
    }
    const int pieces = std::max(1, static_cast<int>(std::ceil(length / PIECE)));
    Line piece = {start, start};
    float height = from.z;
    for (int i = 0; i <= pieces; i++) {
        const float part = static_cast<float>(i) / static_cast<float>(pieces);
        piece.from = piece.to;
        piece.to = {start.x + (to.x - start.x) * part, start.y + (to.y - start.y) * part};
        GroundPoint point;
        point.x = piece.to.x * GROUND_UNITS_PER_METRE;
        point.y = piece.to.y * GROUND_UNITS_PER_METRE;
        point.z = (height + ABOVE) * GROUND_UNITS_PER_METRE;
        if (!RR_objUpdateGround(ride.ground, point) || !isForBikes(point.now.surface)) {
            return false;
        }
        const float ground = point.z / GROUND_UNITS_PER_METRE;
        if ((i > 0 && std::fabs(ground - height) > PIECE * STEEPEST) || !isSquareClear(ride, piece, ground, half_width)) {
            return false;
        }
        height = ground;
    }
    return true;
}
