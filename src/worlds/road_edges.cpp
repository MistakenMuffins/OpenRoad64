#include "road_edges.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <map>
#include <span>
#include <tuple>

#include "road_maker.hpp"
#include "world_rays.hpp"

namespace {

constexpr float AROUND = 60;          // so far the line reaches to both sides, in metres
constexpr float OTHER_FLOOR = 4;      // so much higher or lower it is another road

// Where on the piece from a to b the place is nearest, from 0 to 1.
float nearestPart(const Vec3f& a, const Vec3f& b, const Vec3f& place) {
    const Vec2f way = {b.x - a.x, b.y - a.y};
    const float length = RR_vec2Dot(way, way);
    return length > 0 ? std::clamp(((place.x - a.x) * way.x + (place.y - a.y) * way.y) / length, 0.0f, 1.0f) : 0;
}
// The height counts less, as one points at the ground beside a road.
float farFrom(const Vec3f& on_edge, const Vec3f& place) { return RR_vec2Distance(RR_vec3ToVec2(on_edge), RR_vec3ToVec2(place)) + std::fabs(on_edge.z - place.z) / 2; }

float flatLength(const Vec3f& a, const Vec3f& b) { return RR_vec2Distance(RR_vec3ToVec2(a), RR_vec3ToVec2(b)); }

using CornerKey = std::array<int, 3>;
CornerKey keyOf(const Vec3f& place) {
    constexpr float FINENESS = 16;  // of a metre: the ground's corners are farther apart
    const auto whole = [](float value) { return static_cast<int>(std::round(value * FINENESS)); };
    return {whole(place.x), whole(place.y), whole(place.z)};
}

// One side of a triangle of a road, with the road to its left.
struct Side {
    Vec3f from, to;
    CornerKey from_key, to_key;
    std::array<std::uint8_t, 3> light{};
    RoadLook look = RoadLook::AUTOMATIC;
    float width = 0;
    bool is_end = false;
    int count = 0;  // of triangles that have it
};

// All sides of the game's roads around a place. Those of only one triangle are the edges.
std::vector<Side> sidesAround(const WorldMap& map, const Vec3f& place, float reach) {
    constexpr float SAME_U = 0.02f;  // across the picture
    std::map<std::pair<CornerKey, CornerKey>, Side> sides;
    const float half = static_cast<float>(map.width * map.cell_size) / (2 * GROUND_UNITS_PER_METRE), cell_size = static_cast<float>(map.cell_size) / GROUND_UNITS_PER_METRE;
    const auto column = [&](float at) { return std::clamp(static_cast<int>(std::floor((at + half) / cell_size)), 0, map.width - 1); };
    const float around = reach + AROUND;
    for (int x = column(place.x - around); x <= column(place.x + around); x++) {
        for (int y = column(place.y - around); y <= column(place.y + around); y++) {
            const WorldCell& cell = map.cell(x, y);
            for (const GroundPart& part : cell.mesh.parts) {
                const GroundRoad road = groundRoadOf(part.texture);
                for (std::uint32_t i = 0; road.is_road && i + 2 < part.index_count; i += 3) {
                    const std::uint32_t* const numbers = &cell.mesh.indices[part.first_index + i];
                    std::array<Vec3f, 3> corners;
                    for (std::size_t j = 0; j < 3; j++) {
                        corners[j] = RR_vec3Add(cell.mesh.vertices[numbers[j]].position, cell.middle);
                    }
                    const Vec2f ab = {corners[1].x - corners[0].x, corners[1].y - corners[0].y}, ac = {corners[2].x - corners[0].x, corners[2].y - corners[0].y};
                    const float area = ab.x * ac.y - ab.y * ac.x;
                    if (area <= 0) {
                        continue;  // the lower side of a bridge
                    }
                    const auto u = [&](std::size_t j) { return cell.mesh.vertices[numbers[j % 3]].u; };
                    const Vec2f per_metre = {((u(1) - u(0)) * ac.y - (u(2) - u(0)) * ab.y) / area, ((u(2) - u(0)) * ab.x - (u(1) - u(0)) * ac.x) / area};
                    for (std::size_t j = 0; j < 3; j++) {
                        Side side;
                        side.from = corners[j];
                        side.to = corners[(j + 1) % 3];
                        side.from_key = keyOf(side.from);
                        side.to_key = keyOf(side.to);
                        side.look = road.look;
                        side.width = road.look != RoadLook::AUTOMATIC ? 1 / std::max(RR_vec2Length(per_metre), 0.001f) : 0;
                        side.is_end = road.look != RoadLook::AUTOMATIC && std::fabs(u(j) - u(j + 1)) > SAME_U;
                        const std::uint8_t* const color = &cell.mesh.colors[static_cast<std::size_t>(numbers[j]) * 4];
                        side.light = {color[0], color[1], color[2]};
                        Side& known = sides.try_emplace(std::minmax(side.from_key, side.to_key), side).first->second;
                        known.count++;
                    }
                }
            }
        }
    }
    std::vector<Side> all;
    for (const auto& [corners, side] : sides) {
        all.push_back(side);
    }
    return all;
}

// The line goes on with the piece that begins (or ends) where this one ends, if that doesn't turn away too much.
const Side* nextSide(const std::vector<Side>& all, const Side& from, bool ahead) {
    constexpr float LEAST_AHEAD = 0.85f;  // cosine
    Vec2f way = {from.to.x - from.from.x, from.to.y - from.from.y};
    RR_vec2Normalize(way);
    const Side* best = nullptr;
    float most = LEAST_AHEAD;
    for (const Side& side : all) {
        if (side.count != 1 || side.is_end != from.is_end || (ahead ? side.from_key != from.to_key : side.to_key != from.from_key)) {
            continue;
        }
        Vec2f other = {side.to.x - side.from.x, side.to.y - side.from.y};
        RR_vec2Normalize(other);
        if (const float same = RR_vec2Dot(way, other); same > most) {
            most = same;
            best = &side;
        }
    }
    return best;
}

}  // namespace

float RoadEdge::length() const {
    float sum = 0;
    for (std::size_t i = 1; i < line.size(); i++) {
        sum += flatLength(line[i - 1], line[i]);
    }
    return sum;
}

Vec3f RoadEdge::pointAt(float along) const {
    for (std::size_t i = 1; i < line.size(); i++) {
        const float length = flatLength(line[i - 1], line[i]);
        if (along <= length || i + 1 == line.size()) {
            return length > 0 ? RR_vec3Lerp(line[i - 1], line[i], along / length) : line[i];
        }
        along -= length;
    }
    return line.front();
}

float RoadEdge::nearestTo(const Vec3f& place) const {
    float nearest = 0, least = 1e9f, before = 0;
    for (std::size_t i = 1; i < line.size(); i++) {
        const float part = nearestPart(line[i - 1], line[i], place), length = flatLength(line[i - 1], line[i]);
        if (const float away = farFrom(RR_vec3Lerp(line[i - 1], line[i], part), place); away < least) {
            least = away;
            nearest = before + part * length;
        }
        before += length;
    }
    return nearest;
}

std::optional<RoadEdge> edgeOfGame(const WorldMap& map, const Vec3f& place, float reach) {
    const std::vector<Side> all = sidesAround(map, place, reach);
    const Side* nearest = nullptr;
    float least = reach;
    for (const Side& side : all) {
        const Vec3f on_edge = RR_vec3Lerp(side.from, side.to, nearestPart(side.from, side.to, place));
        const float away = farFrom(on_edge, place);
        if (side.count == 1 && away < least && std::fabs(on_edge.z - place.z) < OTHER_FLOOR) {
            least = away;
            nearest = &side;
        }
    }
    if (nearest == nullptr) {
        return std::nullopt;
    }
    RoadEdge edge;
    edge.is_end = nearest->is_end;
    edge.light = nearest->light;
    // With the road to its left, it goes from right to left for whoever leaves the road.
    edge.line = {nearest->to, nearest->from};
    edge.at = nearestPart(nearest->to, nearest->from, place) * flatLength(nearest->from, nearest->to);
    const Side* side = nearest;
    for (float length = 0; length < AROUND && (side = nextSide(all, *side, false)) != nullptr && side != nearest;) {
        edge.line.push_back(side->from);
        length += flatLength(side->from, side->to);
    }
    side = nearest;
    for (float length = 0; length < AROUND && (side = nextSide(all, *side, true)) != nullptr && side != nearest;) {
        edge.line.insert(edge.line.begin(), side->to);
        const float piece = flatLength(side->from, side->to);
        length += piece;
        edge.at += piece;
    }
    // Where roads meet it has no lanes: then it is as the nearest one that has.
    const Side* lanes = nearest;
    float least_away = 1e9f;
    for (const Side& other : all) {
        const float away = RR_vec3Distance(other.from, place);
        if (nearest->look == RoadLook::AUTOMATIC && other.look != RoadLook::AUTOMATIC && away < least_away) {
            least_away = away;
            lanes = &other;
        }
    }
    edge.look = lanes->look != RoadLook::AUTOMATIC ? lanes->look : RoadLook::TWO_LANES;
    edge.width = lanes->width > 0 ? lanes->width : infoOf(edge.look).width;
    if (edge.is_end) {
        edge.width = edge.length();
        edge.at = edge.width / 2;
    }
    return edge;
}

bool isOnGameRoad(const WorldMap& map, const Vec3f& place) {
    const std::optional<WorldHit> ground = standsOn(map, place.x, place.y, place.z);
    return ground && std::fabs(ground->position.z - place.z) < 1 && groundRoadOf(ground->part->texture).is_road;
}

std::optional<RoadEdge> edgeOfRoad(const LaidRoad& road, const Vec3f& place, float reach) {
    const RoadShape& shape = *road.shape;
    // Where it stops, its last section is in the ground.
    const bool has_free_start = !shape.is_loop && !shape.start_mouth, has_free_end = !shape.is_loop && !shape.end_mouth;
    const std::span<const RoadSection> sections = std::span(shape.sections).subspan(has_free_start ? 1 : 0, shape.sections.size() - (has_free_start ? 1 : 0) - (has_free_end ? 1 : 0));
    if (sections.size() < 2) {
        return std::nullopt;
    }
    const auto edgeFrom = [&](std::vector<Vec3f> line, float at) {
        RoadEdge edge;
        edge.line = std::move(line);
        edge.at = at;
        edge.look = road.look;
        edge.paint = road.paint;
        edge.width = shape.half_width * 2;
        return edge;
    };
    std::optional<RoadEdge> best;
    float least = reach;
    const auto placeOf = [&](const RoadSection& section, bool is_left) {
        const float out = is_left ? shape.half_width : -shape.half_width;
        return Vec3f{section.middle.x + section.to_left.x * out, section.middle.y + section.to_left.y * out, is_left ? section.left.height : section.right.height};
    };
    for (const bool is_left : {true, false}) {
        std::vector<Vec3f> line;
        std::ranges::transform(sections, std::back_inserter(line), [&](const RoadSection& section) { return placeOf(section, is_left); });
        if (!is_left) {
            std::ranges::reverse(line);
        }
        for (std::size_t i = 1; i < line.size(); i++) {
            const float part = nearestPart(line[i - 1], line[i], place);
            const float away = farFrom(RR_vec3Lerp(line[i - 1], line[i], part), place);
            if (away >= least) {
                continue;
            }
            least = away;
            std::size_t first = i - 1, last = i;
            float before = part * flatLength(line[i - 1], line[i]), behind = 0;
            for (; first > 0 && before < AROUND; first--) {
                before += flatLength(line[first - 1], line[first]);
            }
            for (; last + 1 < line.size() && behind < AROUND; last++) {
                behind += flatLength(line[last], line[last + 1]);
            }
            best = edgeFrom({line.begin() + static_cast<std::ptrdiff_t>(first), line.begin() + static_cast<std::ptrdiff_t>(last) + 1}, before);
        }
    }
    // Where it stops, one can go straight on.
    for (const auto& [is_free, section, is_start] : {std::tuple(has_free_start, &sections.front(), true), std::tuple(has_free_end, &sections.back(), false)}) {
        const Vec3f left = placeOf(*section, !is_start), right = placeOf(*section, is_start);
        const float away = farFrom(RR_vec3Lerp(left, right, nearestPart(left, right, place)), place);
        if (is_free && away <= least) {
            least = away;
            best = edgeFrom({left, right}, shape.half_width);
            best->is_end = true;
        }
    }
    return best;
}
