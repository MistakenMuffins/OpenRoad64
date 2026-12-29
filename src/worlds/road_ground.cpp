#include "road_ground.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>

#include "game/physics/ground.hpp"

namespace {

// In the units of the ground's corners: x and y a quarter of a metre, z half of that. From the world's middle, or from a
// cell's where it says so.
using Triangle = std::array<Vec3f, 3>;  // clockwise seen from above
constexpr float HEIGHTS_PER_METRE = 2 * GROUND_UNITS_PER_METRE;

// Above 0 if c is to the right of the way from a to b.
double rightOf(const Vec2f& a, const Vec2f& b, const Vec2f& c) {
    return (static_cast<double>(b.y) - a.y) * (static_cast<double>(c.x) - a.x) - (static_cast<double>(b.x) - a.x) * (static_cast<double>(c.y) - a.y);
}

Vec3f cornerAt(const Vec3f& place) { return {place.x * GROUND_UNITS_PER_METRE, place.y * GROUND_UNITS_PER_METRE, place.z * HEIGHTS_PER_METRE}; }

struct RoadTriangle {
    Triangle corners;
    Surface surface;
    bool covers;
};

void addTriangle(const Triangle& triangle, Surface surface, bool covers, std::vector<RoadTriangle>& pieces) {
    // In a sharp bend its inner side is folded: what lies upside down doesn't count.
    if (rightOf(RR_vec3ToVec2(triangle[0]), RR_vec3ToVec2(triangle[1]), RR_vec3ToVec2(triangle[2])) > 0) {
        pieces.push_back({triangle, surface, covers});
    }
}

// From the edge out: the corners of a side up to where it still covers the ground, and then the end of the overlap.
constexpr std::size_t SIDE = SIDE_CORNERS.size() + 1;
std::array<Vec3f, SIDE> sideOf(const Vec3f& edge, const Vec2f& out, const RoadSection::Side& side) {
    std::array<Vec3f, SIDE> corners;
    const float covers = std::max(side.meets - ROAD_OVERLAP, 0.0f) / side.run;
    for (std::size_t i = 0; i < SIDE; i++) {
        const float part = i < SIDE_CORNERS.size() ? std::min(SIDE_CORNERS[i].out, covers) : std::min((side.meets + ROAD_OVERLAP) / side.run, 1.0f);
        corners[i] = cornerAt({edge.x + out.x * side.run * part, edge.y + out.y * side.run * part, sideHeight(side, part)});
    }
    return corners;
}

void addBetween(const std::vector<Vec3f>& from, const std::vector<Vec3f>& to, Surface surface, bool covers, std::vector<RoadTriangle>& pieces) {
    for (const std::array<RowCorner, 3>& numbers : trianglesBetween(from.size(), to.size())) {
        Triangle triangle;
        for (std::size_t i = 0; i < 3; i++) {
            triangle[i] = cornerAt((numbers[i].is_second ? to : from)[numbers[i].number]);
        }
        addTriangle(triangle, surface, covers, pieces);
    }
}

// A place on the way from the last section into the ground.
RoadSection between(const RoadSection& road, const RoadSection& end, float part) {
    RoadSection section = end;
    section.middle = {road.middle.x + (end.middle.x - road.middle.x) * part, road.middle.y + (end.middle.y - road.middle.y) * part};
    for (RoadSection::Side RoadSection::*const side : {&RoadSection::left, &RoadSection::right}) {
        const float height = (road.*side).height + ((end.*side).height - (road.*side).height) * part;
        section.*side = {height, 1, height - 2 * HEIGHT_STEP, 0};
    }
    return section;
}

std::vector<RoadTriangle> piecesOf(const WorldMap& map, const RoadShape& shape) {
    std::vector<RoadRow> rows = rowsOf(shape);
    // Each free end in two pieces: only the first one covers the ground.
    const auto endsIn = [&](const RoadSection& road, const RoadSection& end, float meets) {
        const float overlap = ROAD_OVERLAP / std::max(RR_vec2Distance(road.middle, end.middle), 0.1f);
        return std::pair(rowOf(between(road, end, std::clamp(meets - overlap, 0.0f, 1.0f)), shape.half_width), rowOf(between(road, end, std::clamp(meets + overlap, 0.0f, 1.0f)), shape.half_width));
    };
    const bool has_free_start = !shape.is_loop && !shape.start_mouth, has_free_end = !shape.is_loop && !shape.end_mouth;
    if (has_free_start) {
        const auto [start, before_start] = endsIn(shape.sections[1], shape.sections[0], shape.start_meets);
        rows.front() = start;
        rows.insert(rows.begin(), before_start);
    }
    if (has_free_end) {
        const auto [end, behind_end] = endsIn(shape.sections[shape.sections.size() - 2], shape.sections.back(), shape.end_meets);
        rows.back() = end;
        rows.push_back(behind_end);
    }
    std::vector<RoadTriangle> pieces;
    for (std::size_t i = 0; i + 1 < rows.size(); i++) {
        const RoadRow &from = rows[i], &to = rows[i + 1];
        const bool covers = !(has_free_start && i == 0) && !(has_free_end && i + 2 == rows.size());
        addBetween(from.across, to.across, shape.surface, covers, pieces);
        for (const bool is_left : {true, false}) {
            const RoadSection::Side& side = is_left ? from.left : from.right;
            const Vec3f& edge = is_left ? from.across.front() : from.across.back();
            const Vec2f& out = is_left ? from.left_out : from.right_out;
            // The sides are of what is beside them.
            const std::optional<GroundSample> ground = groundNear(map, edge.x + out.x * side.run, edge.y + out.y * side.run, side.foot);
            const bool is_usual = ground && ground->surface >= Surface::SHOULDER_DIRT && ground->surface <= Surface::ROCK;
            const Surface surface = is_usual ? ground->surface : Surface::SHOULDER_DIRT;
            const std::array<Vec3f, SIDE> a = sideOf(edge, out, side);
            const std::array<Vec3f, SIDE> b = is_left ? sideOf(to.across.front(), to.left_out, to.left) : sideOf(to.across.back(), to.right_out, to.right);
            for (std::size_t corner = 0; corner + 1 < SIDE; corner++) {
                const bool is_rim = corner + 2 == SIDE;
                // Divided as the drawn road is.
                const Triangle first = is_left ? Triangle{a[corner + 1], b[corner + 1], a[corner]} : Triangle{a[corner], b[corner], a[corner + 1]};
                const Triangle second = is_left ? Triangle{b[corner + 1], b[corner], a[corner]} : Triangle{b[corner], b[corner + 1], a[corner + 1]};
                addTriangle(first, surface, covers && !is_rim, pieces);
                addTriangle(second, surface, covers && !is_rim, pieces);
            }
        }
    }
    // Both the old road and the new one are there for a little way, so that a wheel never is between them.
    if (shape.start_mouth) {
        addBetween(shape.start_mouth->rim, rows.front().across, shape.surface, false, pieces);
    }
    if (shape.end_mouth) {
        std::vector<Vec3f> rim = shape.end_mouth->rim;
        std::ranges::reverse(rim);
        addBetween(rows.back().across, rim, shape.surface, false, pieces);
    }
    return pieces;
}

struct Box {
    float left, right, bottom, top;
};
Box boxAround(const Triangle& triangle) {
    const auto [left, right] = std::minmax({triangle[0].x, triangle[1].x, triangle[2].x});
    const auto [bottom, top] = std::minmax({triangle[0].y, triangle[1].y, triangle[2].y});
    return {left, right, bottom, top};
}

// Adds the road to one cell. `squares`: of each one the numbers of the pieces that reach into it.
void layInCell(const WorldMap& map, WorldCell& cell, const std::vector<RoadTriangle>& pieces, const std::vector<std::vector<std::size_t>>& squares, int number) {
    constexpr std::array<std::uint8_t, 3> USUAL = {128, 128, 128};
    const Vec3f middle = cornerAt({cell.middle.x, cell.middle.y, 0});
    const auto first_corner = static_cast<std::uint32_t>(cell.ground_corners.size());
    // Each piece has its corners once in the cell, so that a wheel that rolls into the next square stays on it.
    std::vector<std::optional<std::array<std::uint32_t, 3>>> added(pieces.size());
    const auto cornersOf = [&](std::size_t piece) {
        if (!added[piece]) {
            std::array<std::uint32_t, 3>& numbers = added[piece].emplace();
            for (std::size_t i = 0; i < 3; i++) {
                const Vec3f& corner = pieces[piece].corners[i];
                const std::optional<GroundSample> ground =
                    groundNear(map, corner.x / GROUND_UNITS_PER_METRE, corner.y / GROUND_UNITS_PER_METRE, corner.z / HEIGHTS_PER_METRE);
                numbers[i] = static_cast<std::uint32_t>(cell.ground_corners.size());
                cell.ground_corners.push_back({corner.x - middle.x, corner.y - middle.y, corner.z, ground ? ground->color : USUAL});
            }
        }
        return *added[piece];
    };
    for (std::size_t square = 0; square < squares.size(); square++) {
        if (squares[square].empty()) {
            continue;
        }
        ListPart& list = cell.squares[square].ground;
        std::vector<GroundGroup> groups(cell.ground_groups.begin() + list.first, cell.ground_groups.begin() + list.first + list.count);
        std::set<std::pair<Surface, bool>> kinds;
        for (const std::size_t piece : squares[square]) {
            kinds.insert({pieces[piece].surface, pieces[piece].covers});
        }
        for (const auto& [surface, covers] : kinds) {
            const auto first = static_cast<std::uint32_t>(cell.ground_triangles.size());
            for (const std::size_t piece : squares[square]) {
                if (pieces[piece].surface == surface && pieces[piece].covers == covers) {
                    cell.ground_triangles.push_back(cornersOf(piece));
                }
            }
            groups.push_back({surface, first, static_cast<std::uint32_t>(cell.ground_triangles.size()) - first, number, covers});
        }
        list = {static_cast<std::uint32_t>(cell.ground_groups.size()), static_cast<std::uint32_t>(groups.size())};
        cell.ground_groups.insert(cell.ground_groups.end(), groups.begin(), groups.end());
    }
    cell.road_corners.push_back({first_corner, number});
}

}  // namespace

std::optional<GroundSample> groundNear(const WorldMap& map, float x, float y, float height) {
    const std::optional<SquarePlace> place = squareAt(map, x, y);
    if (!place) {
        return std::nullopt;
    }
    const WorldCell& cell = map.cells[place->cell];
    const Vec2f point = {(x - cell.middle.x) * GROUND_UNITS_PER_METRE, (y - cell.middle.y) * GROUND_UNITS_PER_METRE};
    std::optional<GroundSample> nearest;
    const ListPart& list = cell.squares[place->square].ground;
    for (std::uint32_t i = 0; i < list.count; i++) {
        const GroundGroup& group = cell.ground_groups[list.first + i];
        for (std::uint32_t j = 0; j < group.triangle_count; j++) {
            const std::array<std::uint32_t, 3>& numbers = cell.ground_triangles[group.first_triangle + j];
            const GroundCorner &a = cell.ground_corners[numbers[0]], &b = cell.ground_corners[numbers[1]], &c = cell.ground_corners[numbers[2]];
            const auto flatten = [](const GroundCorner& corner) { return Vec2f{corner.x, corner.y}; };
            const double by_c = rightOf(flatten(a), flatten(b), point), by_a = rightOf(flatten(b), flatten(c), point), by_b = rightOf(flatten(c), flatten(a), point);
            const double area = rightOf(flatten(a), flatten(b), flatten(c));
            if (area <= 0 || by_a < 0 || by_b < 0 || by_c < 0) {
                continue;  // also those that are only seen from below
            }
            const auto found = static_cast<float>((a.z * by_a + b.z * by_b + c.z * by_c) / area / HEIGHTS_PER_METRE);
            const bool is_nearer = !nearest || std::fabs(found - height) < std::fabs(nearest->height - height);
            if (is_nearer && !isUnderRoad(map, {static_cast<int>(place->cell), numbers}, x * GROUND_UNITS_PER_METRE, y * GROUND_UNITS_PER_METRE, found)) {
                nearest = {found, group.surface, a.color};
            }
        }
    }
    return nearest;
}

void layRoad(const WorldMap& map, const RoadShape& shape, int number, const CellToChange& change) {
    if (shape.sections.size() < 2) {
        return;
    }
    const std::vector<RoadTriangle> pieces = piecesOf(map, shape);
    std::map<std::size_t, std::vector<std::vector<std::size_t>>> cells;  // by cell and square
    const int half = map.width * map.cell_size / 2, square_size = map.cell_size / WorldCell::SQUARES, most = map.width * WorldCell::SQUARES - 1;
    for (std::size_t piece = 0; piece < pieces.size(); piece++) {
        const Box box = boxAround(pieces[piece].corners);
        const auto column = [&](float place) { return std::clamp((static_cast<int>(std::floor(place)) + half) / square_size, 0, most); };
        for (int x = column(box.left - 1); x <= column(box.right + 1); x++) {
            for (int y = column(box.bottom - 1); y <= column(box.top + 1); y++) {
                const auto cell = static_cast<std::size_t>(x / WorldCell::SQUARES * map.width + y / WorldCell::SQUARES);
                if (map.cells[cell].exists) {
                    auto& squares = cells[cell];
                    squares.resize(static_cast<std::size_t>(WorldCell::SQUARES) * WorldCell::SQUARES);
                    squares[static_cast<std::size_t>(x % WorldCell::SQUARES * WorldCell::SQUARES + y % WorldCell::SQUARES)].push_back(piece);
                }
            }
        }
    }
    for (const auto& [cell, squares] : cells) {
        layInCell(map, change(cell), pieces, squares, number);
    }
}
