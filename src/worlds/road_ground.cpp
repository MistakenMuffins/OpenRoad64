#include "road_ground.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>

#include "game/physics/ground.hpp"

namespace {

// In the units of the ground's corners: x and y a quarter of a metre, z half of that. From the world's middle, or from a
// cell's where it says so.
struct Corner {
    int x = 0, y = 0, z = 0;
};
using Triangle = std::array<Corner, 3>;  // clockwise seen from above
constexpr double HEIGHTS_PER_METRE = 1 / static_cast<double>(HEIGHT_STEP);

// Above 0 if c is to the right of the way from a to b.
double rightOf(const Vec2f& a, const Vec2f& b, const Vec2f& c) {
    return (static_cast<double>(b.y) - a.y) * (static_cast<double>(c.x) - a.x) - (static_cast<double>(b.x) - a.x) * (static_cast<double>(c.y) - a.y);
}
Vec2f flat(const Corner& corner) { return {static_cast<float>(corner.x), static_cast<float>(corner.y)}; }

Corner cornerAt(const Vec2f& place, float height) {
    const auto whole = [](float value, double units) { return static_cast<int>(std::round(static_cast<double>(value) * units)); };
    return {whole(place.x, GROUND_UNITS_PER_METRE), whole(place.y, GROUND_UNITS_PER_METRE), whole(height, HEIGHTS_PER_METRE)};
}

// So far the road reaches over the ground beside it, and the ground below the road. A wheel changes from one to the other
// there, and there never is a gap between them through which one would fall out of the world.
constexpr float OVERLAP = 0.12f;

// From the edge out: the corners of a side up to where it still covers the ground, and then the end of the overlap.
constexpr std::size_t SIDE = SIDE_CORNERS.size() + 1;
using Row = std::array<Corner, 2 * SIDE>;       // from left to right
constexpr std::size_t ROAD_COLUMN = SIDE - 1;  // between this corner and the next is the road itself

Row rowOf(const RoadSection& section, float half_width) {
    Row row;
    const auto cornerOf = [&](const RoadSection::Side& side, float way, std::size_t i) {
        const float covers = std::max(side.meets - OVERLAP, 0.0f) / side.run;
        const float part = i < SIDE_CORNERS.size() ? std::min(SIDE_CORNERS[i].out, covers) : std::min((side.meets + OVERLAP) / side.run, 1.0f);
        const float out = way * (half_width + side.run * part);
        return cornerAt({section.middle.x + section.to_left.x * out, section.middle.y + section.to_left.y * out}, sideHeight(side, part));
    };
    for (std::size_t i = 0; i < SIDE; i++) {
        row[ROAD_COLUMN - i] = cornerOf(section.left, 1, i);
        row[SIDE + i] = cornerOf(section.right, -1, i);
    }
    return row;
}

struct RoadTriangle {
    Triangle corners;
    Surface surface;
    bool covers;
};

void addStrips(const Row& from, const Row& to, const std::array<Surface, 2>& sides, bool covers, std::vector<RoadTriangle>& pieces) {
    for (std::size_t i = 0; i + 1 < from.size(); i++) {
        const Surface surface = i == ROAD_COLUMN ? Surface::ROAD : sides[i < ROAD_COLUMN ? 0 : 1];
        const bool is_rim = i == 0 || i + 2 == from.size();
        // Divided as the drawn road is. In a sharp bend its inner side is folded: what lies upside down doesn't count.
        for (const Triangle& triangle : {Triangle{from[i], to[i], from[i + 1]}, Triangle{to[i], to[i + 1], from[i + 1]}}) {
            if (rightOf(flat(triangle[0]), flat(triangle[1]), flat(triangle[2])) > 0) {
                pieces.push_back({triangle, surface, covers && !is_rim});
            }
        }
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
    std::vector<RoadSection> sections = shape.sections;
    if (!shape.is_loop) {
        // Each end in two pieces: only the first one covers the ground.
        const auto ends = [&](const RoadSection& road, const RoadSection& end, float meets) {
            const float overlap = OVERLAP / std::max(RR_vec2Distance(road.middle, end.middle), 0.1f);
            return std::pair(between(road, end, std::clamp(meets - overlap, 0.0f, 1.0f)), between(road, end, std::clamp(meets + overlap, 0.0f, 1.0f)));
        };
        const auto [start, before_start] = ends(sections[1], sections[0], shape.start_meets);
        const auto [end, behind_end] = ends(sections[sections.size() - 2], sections.back(), shape.end_meets);
        sections.front() = start;
        sections.insert(sections.begin(), before_start);
        sections.back() = end;
        sections.push_back(behind_end);
    }
    std::vector<RoadTriangle> pieces;
    for (std::size_t i = 0; i + 1 < sections.size(); i++) {
        // The sides are of what is beside them.
        const auto surfaceAt = [&](const RoadSection::Side& side, float way) {
            const float out = way * (shape.half_width + side.run);
            const RoadSection& section = sections[i];
            const std::optional<GroundSample> ground = groundNear(map, section.middle.x + section.to_left.x * out, section.middle.y + section.to_left.y * out, side.foot);
            const bool is_usual = ground && ground->surface >= Surface::SHOULDER_DIRT && ground->surface <= Surface::ROCK;
            return is_usual ? ground->surface : Surface::SHOULDER_DIRT;
        };
        const bool is_end = !shape.is_loop && (i == 0 || i + 2 == sections.size());
        addStrips(rowOf(sections[i], shape.half_width), rowOf(sections[i + 1], shape.half_width), {surfaceAt(sections[i].left, 1), surfaceAt(sections[i].right, -1)}, !is_end, pieces);
    }
    return pieces;
}

struct Box {
    int left, right, bottom, top;
};
Box boxAround(const Triangle& triangle) {
    const auto [left, right] = std::minmax({triangle[0].x, triangle[1].x, triangle[2].x});
    const auto [bottom, top] = std::minmax({triangle[0].y, triangle[1].y, triangle[2].y});
    return {left, right, bottom, top};
}

// Adds the road to one cell. `squares`: of each one the numbers of the pieces that reach into it.
void layInCell(const WorldMap& map, WorldCell& cell, const std::vector<RoadTriangle>& pieces, const std::vector<std::vector<std::size_t>>& squares, int number) {
    constexpr std::array<std::uint8_t, 3> USUAL = {128, 128, 128};
    const Corner middle = cornerAt({cell.middle.x, cell.middle.y}, 0);
    const auto first_corner = static_cast<std::uint32_t>(cell.ground_corners.size());
    // Each piece has its corners once in the cell, so that a wheel that rolls into the next square stays on it.
    std::vector<std::optional<std::array<std::uint32_t, 3>>> added(pieces.size());
    const auto cornersOf = [&](std::size_t piece) {
        if (!added[piece]) {
            std::array<std::uint32_t, 3>& numbers = added[piece].emplace();
            for (std::size_t i = 0; i < 3; i++) {
                const Corner& corner = pieces[piece].corners[i];
                const std::optional<GroundSample> ground =
                    groundNear(map, static_cast<float>(corner.x) / GROUND_UNITS_PER_METRE, static_cast<float>(corner.y) / GROUND_UNITS_PER_METRE, static_cast<float>(corner.z) * HEIGHT_STEP);
                numbers[i] = static_cast<std::uint32_t>(cell.ground_corners.size());
                const auto small = [](int value) { return static_cast<std::int16_t>(std::clamp(value, -32768, 32767)); };
                cell.ground_corners.push_back({small(corner.x - middle.x), small(corner.y - middle.y), small(corner.z), ground ? ground->color : USUAL});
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
            const auto flatten = [](const GroundCorner& corner) { return Vec2f{static_cast<float>(corner.x), static_cast<float>(corner.y)}; };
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
        const auto column = [&](int place) { return std::clamp((place + half) / square_size, 0, most); };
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
