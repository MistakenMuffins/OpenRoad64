#include "road_maker.hpp"

#include <algorithm>
#include <cmath>
#include <map>

#include "game/core/angles.hpp"
#include "road_ground.hpp"
#include "world_rays.hpp"

namespace {

// Nothing here may use std::sin and the like, which differ from one PC to the next. See game/core/angles.hpp.

constexpr float SECTION_LENGTH = 5;  // metres, about
constexpr float RAISE = 0.1f;        // so much it lies above the highest ground below it, at least
constexpr float BURIED = 0.35f;      // so deep the feet of its sides are in the ground
constexpr float MARGIN = 0.5f;       // beside the road, what else has to be below it
constexpr float MOST_BANK = 0.1f;    // how far it may lean, as a slope
constexpr float BRIDGE_DROP = 6;     // from so high up its sides don't reach the ground any more

Vec2f direction(const Vec2f& from, const Vec2f& to) {
    Vec2f way = RR_vec2Sub(to, from);
    RR_vec2Normalize(way);
    return way;
}

Vec2f along(const Vec2f& from, const Vec2f& way, float length) { return {from.x + way.x * length, from.y + way.y * length}; }

// Points at the same place would have no direction between them.
std::vector<RoadPoint> usefulPoints(const WorldRoad& road) {
    constexpr float NEAREST = 1;
    const auto areApart = [](const RoadPoint& a, const RoadPoint& b) { return RR_vec2Distance(RR_vec3ToVec2(a.position), RR_vec3ToVec2(b.position)) >= NEAREST; };
    std::vector<RoadPoint> points;
    for (const RoadPoint& point : road.points) {
        if (points.empty() || areApart(points.back(), point)) {
            points.push_back(point);
        }
    }
    while (road.is_loop && points.size() > 1 && !areApart(points.front(), points.back())) {
        points.pop_back();
    }
    return points;
}

bool isLoop(const WorldRoad& road, std::size_t points) { return road.is_loop && points >= 3; }

// Two between each point and the next. They meet halfway, where both go the same way.
std::vector<Bezier2> curvesThrough(const std::vector<RoadPoint>& points, bool is_loop) {
    constexpr float REACH = 0.27f;  // of the way to the next point: with it a ring of points becomes nearly a circle
    const std::size_t count = points.size();
    if (count < 2) {
        return {};
    }
    const auto place = [&](std::size_t i) { return RR_vec3ToVec2(points[i % count].position); };
    std::vector<Vec2f> ways(count);
    for (std::size_t i = 0; i < count; i++) {
        if (!is_loop && (i == 0 || i == count - 1)) {
            continue;
        }
        const Vec2f before = place(i + count - 1), here = place(i), after = place(i + 1);
        const float before_length = RR_vec2Distance(before, here), after_length = RR_vec2Distance(here, after);
        const Vec2f in = direction(before, here), out = direction(here, after);
        // The nearer neighbour counts more.
        ways[i] = {in.x * after_length + out.x * before_length, in.y * after_length + out.y * before_length};
        if (RR_vec2Normalize(ways[i]) < 0.001f) {
            ways[i] = {-in.y, in.x};  // right back
        }
    }
    if (!is_loop) {
        // As a part of a circle: the ends lean as far to the other side of the straight line.
        const auto mirrored = [](const Vec2f& straight, const Vec2f& way) {
            const float part = 2 * RR_vec2Dot(straight, way);
            return Vec2f{straight.x * part - way.x, straight.y * part - way.y};
        };
        const Vec2f first = direction(place(0), place(1)), last = direction(place(count - 2), place(count - 1));
        ways[0] = count > 2 ? mirrored(first, ways[1]) : first;
        ways[count - 1] = count > 2 ? mirrored(last, ways[count - 2]) : last;
    }
    std::vector<Bezier2> curves;
    for (std::size_t i = 0; i + (is_loop ? 0 : 1) < count; i++) {
        const Vec2f from = place(i), to = place(i + 1);
        const float reach = RR_vec2Distance(from, to) * REACH;
        const Vec2f first = along(from, ways[i], reach), second = along(to, ways[(i + 1) % count], -reach);
        const Vec2f halfway = {(first.x + second.x) / 2, (first.y + second.y) / 2};
        curves.push_back({from, halfway, first});
        curves.push_back({halfway, to, second});
    }
    return curves;
}

// Along the road, a little finer than its sections.
struct Station {
    Vec2f middle, to_left;
    float dist = 0;
    float lift = 0;
    float ground = 0;  // in its middle
};

std::vector<Station> stationsAlong(const WorldMap& map, const std::vector<RoadPoint>& points, const std::vector<Bezier2>& curves) {
    std::vector<Station> stations;
    float dist = 0;
    float ground = points.front().position.z;
    for (std::size_t i = 0; i < curves.size(); i++) {
        const RoadPoint& from = points[i / 2];
        const RoadPoint& to = points[(i / 2 + 1) % points.size()];
        const int steps = 2 * std::max(1, static_cast<int>(std::ceil(RR_bezier2LengthRough(curves[i]) / SECTION_LENGTH)));
        const bool is_last = i + 1 == curves.size();
        for (int step = 0; step < steps + (is_last ? 1 : 0); step++) {
            const float t = static_cast<float>(step) / static_cast<float>(steps);
            Station station;
            station.middle = RR_bezier2Point(curves[i], t);
            station.to_left = RR_bezier2Normal(curves[i], t);
            dist += stations.empty() ? 0 : RR_vec2Distance(stations.back().middle, station.middle);
            station.dist = dist;
            const float part = (static_cast<float>(i % 2) + t) / 2;
            station.lift = from.lift + (to.lift - from.lift) * part * part * (3 - 2 * part);
            if (step == 0 && i % 2 == 0) {
                ground = from.position.z;  // on this one of several floors
            }
            const std::optional<GroundSample> found = groundNear(map, station.middle.x, station.middle.y, ground);
            ground = found ? found->height : ground;
            station.ground = ground;
            stations.push_back(station);
        }
    }
    return stations;
}

// The lowest straight line across the road that is above all ground there.
struct Across {
    float left = 0, right = 0;
};
Across acrossGround(const WorldMap& map, const Station& station, float half_width) {
    constexpr int SAMPLES = 4;  // on each side
    std::array<float, 2 * SAMPLES + 1> heights{};
    const float reach = half_width + MARGIN;
    Across line = {station.ground, station.ground};
    for (int i = -SAMPLES; i <= SAMPLES; i++) {
        const float out = reach * static_cast<float>(i) / SAMPLES;
        const Vec2f place = along(station.middle, station.to_left, out);
        const std::optional<GroundSample> found = groundNear(map, place.x, place.y, station.ground);
        const float height = found ? found->height : station.ground;
        heights[static_cast<std::size_t>(i + SAMPLES)] = height;
        line.left = i >= 0 ? std::max(line.left, height) : line.left;
        line.right = i <= 0 ? std::max(line.right, height) : line.right;
    }
    const float most_apart = MOST_BANK * 2 * half_width;
    line.left = std::max(line.left, line.right - most_apart);
    line.right = std::max(line.right, line.left - most_apart);
    float too_low = 0;
    for (int i = -SAMPLES; i <= SAMPLES; i++) {
        const float part = (static_cast<float>(i) / SAMPLES + 1) / 2;
        too_low = std::max(too_low, heights[static_cast<std::size_t>(i + SAMPLES)] - (line.right + (line.left - line.right) * part));
    }
    return {line.left + too_low + RAISE + station.lift, line.right + too_low + RAISE + station.lift};
}

// Fills up small dips, but never goes below `least`.
void smoothen(std::vector<float>& heights, bool is_loop) {
    constexpr int ROUNDS = 12;
    const std::vector<float> least = heights;
    const std::size_t count = heights.size();
    for (int round = 0; round < ROUNDS; round++) {
        const std::vector<float> before = heights;
        for (std::size_t i = 0; i < count; i++) {
            const bool is_end = i == 0 || i + 1 == count;
            if (is_end && !is_loop) {
                continue;
            }
            // Of a loop the first and the last are the same.
            const float last = before[i == 0 ? count - 2 : i - 1], next = before[i + 1 == count ? 1 : i + 1];
            heights[i] = std::max(least[i], (last + next) / 2);
        }
    }
}

float roundedUp(float height) { return std::ceil(height / HEIGHT_STEP) * HEIGHT_STEP; }

// How the road goes down on one side; `out`: that way, 1 long.
RoadSection::Side sideOf(const WorldMap& map, const Vec2f& edge, const Vec2f& out, float height) {
    constexpr float SHORTEST = 1.5f, LONGEST = 10, SLOPE = 1.6f;
    constexpr float BRIDGE_SIDE = 0.8f;
    constexpr int STEPS = 24;
    const auto groundAt = [&](float distance) {
        const Vec2f place = along(edge, out, distance);
        const std::optional<GroundSample> found = groundNear(map, place.x, place.y, height);
        return found ? std::optional(found->height) : std::nullopt;
    };
    RoadSection::Side side;
    side.height = height;
    const float below = groundAt(SHORTEST).value_or(height - BRIDGE_DROP - 1);
    if (height - below > BRIDGE_DROP) {
        side.run = side.meets = BRIDGE_SIDE;
        side.foot = height - BRIDGE_SIDE;
        side.is_bridge = true;
        return side;
    }
    // The ground may fall away further out.
    side.run = SHORTEST;
    float foot = below;
    for (int round = 0; round < 3; round++) {
        side.run = std::clamp((height - foot + BURIED) * SLOPE, SHORTEST, LONGEST);
        foot = groundAt(side.run).value_or(foot);
    }
    side.foot = std::floor((std::min(foot, height) - BURIED) / HEIGHT_STEP) * HEIGHT_STEP;
    side.meets = side.run;
    for (int step = 0; step < STEPS; step++) {
        const float part = static_cast<float>(step) / STEPS;
        if (sideHeight(side, part) <= groundAt(side.run * part).value_or(side.foot)) {
            side.meets = side.run * part;
            break;
        }
    }
    return side;
}

// Behind the end of a road, where it has gone down into the ground. `meets`: see RoadShape.
RoadSection endOf(const WorldMap& map, const RoadSection& last, const Vec2f& way, float half_width, float& meets) {
    RoadSection end = last;
    const float height = std::max(last.left.height, last.right.height);
    const auto lowestAt = [&](float distance) {
        float lowest = height;
        for (const float across : {-1.0f, 0.0f, 1.0f}) {
            const Vec2f place = along(along(last.middle, way, distance), last.to_left, across * half_width);
            const std::optional<GroundSample> found = groundNear(map, place.x, place.y, height);
            lowest = found ? std::min(lowest, found->height) : lowest;
        }
        return lowest;
    };
    const float drop = std::min(height - lowestAt(2), BRIDGE_DROP) + BURIED;
    const float run = std::max(2.5f, drop * 3);
    const float foot = std::floor((std::max(lowestAt(run), height - BRIDGE_DROP) - BURIED) / HEIGHT_STEP) * HEIGHT_STEP;
    end.middle = along(last.middle, way, run);
    end.left = end.right = {foot, 1, foot - HEIGHT_STEP, 0};
    meets = std::clamp((height - foot - BURIED) / std::max(height - foot, 0.01f), 0.0f, 1.0f);
    return end;
}

constexpr float TILE_LENGTH = 8;  // metres of road that one picture shows

// Old asphalt with its lines, as coarse as the original's pictures.
Texture roadPicture(const WorldRoad& road) {
    constexpr int WIDTH = 64, HEIGHT = 32;
    Texture picture;
    picture.width = WIDTH;
    picture.height = HEIGHT;
    picture.pixels.reserve(static_cast<std::size_t>(WIDTH) * HEIGHT * 4);
    const float metres = road.width / WIDTH;  // of a pixel
    const float line = std::max(0.16f, metres * 0.6f);  // half a line's width
    std::uint32_t noise = 77;
    for (int y = 0; y < HEIGHT; y++) {
        for (int x = 0; x < WIDTH; x++) {
            noise = noise * 1664525u + 1013904223u;
            const float from_middle = (static_cast<float>(x) + 0.5f) * metres - road.width / 2;
            const float off = std::fabs(from_middle);
            const bool is_edge = road.has_edge_lines && std::fabs(off - (road.width / 2 - 0.5f)) < line;
            const bool is_middle = road.middle == MiddleLine::DOUBLE ? off > line && off < 3 * line
                                                                     : road.middle != MiddleLine::NONE && off < line && (road.middle == MiddleLine::SOLID || y < HEIGHT / 2);
            const LightColor& color = is_edge ? LightColor{225, 225, 220} : is_middle ? road.line_color : road.color;
            const int grain = static_cast<int>(noise >> 28) - 8;
            for (const std::uint8_t part : {color.red, color.green, color.blue}) {
                picture.pixels.push_back(static_cast<std::uint8_t>(std::clamp(part + grain, 0, 255)));
            }
            picture.pixels.push_back(255);
        }
    }
    return picture;
}

}  // namespace

float sideHeight(const RoadSection::Side& side, float part) {
    for (std::size_t i = 1; i < SIDE_CORNERS.size(); i++) {
        const SideCorner &before = SIDE_CORNERS[i - 1], &after = SIDE_CORNERS[i];
        if (part <= after.out) {
            const float down = before.down + (after.down - before.down) * (part - before.out) / (after.out - before.out);
            return side.height - (side.height - side.foot) * down;
        }
    }
    return side.foot;
}

std::vector<Bezier2> roadCurves(const WorldRoad& road) {
    const std::vector<RoadPoint> points = usefulPoints(road);
    return curvesThrough(points, isLoop(road, points.size()));
}

RoadShape shapeRoad(const WorldMap& map, const WorldRoad& road) {
    RoadShape shape;
    shape.half_width = road.width / 2;
    const std::vector<RoadPoint> points = usefulPoints(road);
    shape.is_loop = isLoop(road, points.size());
    shape.curves = curvesThrough(points, shape.is_loop);
    if (shape.curves.empty()) {
        return shape;
    }
    const std::vector<Station> stations = stationsAlong(map, points, shape.curves);
    // Every second one is a section. Those between are only there so that no ground is missed.
    std::vector<float> lefts, rights;
    for (std::size_t i = 0; i < stations.size(); i += 2) {
        Across line = acrossGround(map, stations[i], shape.half_width);
        for (const std::size_t near : {i - 1, i + 1}) {
            if (near < stations.size()) {
                const Across other = acrossGround(map, stations[near], shape.half_width);
                line = {std::max(line.left, other.left), std::max(line.right, other.right)};
            }
        }
        lefts.push_back(line.left);
        rights.push_back(line.right);
    }
    if (shape.is_loop) {
        lefts.front() = lefts.back() = std::max(lefts.front(), lefts.back());
        rights.front() = rights.back() = std::max(rights.front(), rights.back());
    }
    smoothen(lefts, shape.is_loop);
    smoothen(rights, shape.is_loop);
    for (std::size_t i = 0; i < lefts.size(); i++) {
        const Station& station = stations[i * 2];
        RoadSection section;
        section.middle = station.middle;
        section.to_left = station.to_left;
        section.dist = station.dist;
        const Vec2f to_right = {-station.to_left.x, -station.to_left.y};
        section.left = sideOf(map, along(station.middle, station.to_left, shape.half_width), station.to_left, roundedUp(lefts[i]));
        section.right = sideOf(map, along(station.middle, to_right, shape.half_width), to_right, roundedUp(rights[i]));
        shape.sections.push_back(section);
    }
    shape.length = stations.back().dist;
    if (shape.is_loop) {
        shape.sections.back() = shape.sections.front();
        shape.sections.back().dist = shape.length;
    } else {
        const Vec2f back = RR_bezier2Tangent(shape.curves.front(), 0), ahead = RR_bezier2Tangent(shape.curves.back(), 1);
        RoadSection first = endOf(map, shape.sections.front(), {-back.x, -back.y}, shape.half_width, shape.start_meets);
        RoadSection last = endOf(map, shape.sections.back(), ahead, shape.half_width, shape.end_meets);
        first.dist = -RR_vec2Distance(first.middle, shape.sections.front().middle);
        last.dist = shape.length + RR_vec2Distance(last.middle, shape.sections.back().middle);
        shape.sections.insert(shape.sections.begin(), first);
        shape.sections.push_back(last);
    }
    return shape;
}

RoadMesh meshOfRoad(const WorldMap& map, const WorldRoad& road, const RoadShape& shape) {
    RoadMesh mesh;
    if (shape.sections.size() < 2) {
        return mesh;
    }
    mesh.picture = roadPicture(road);
    const RoadSection& start = shape.sections.front();
    mesh.origin = {start.middle.x, start.middle.y, start.left.height};
    const auto add = [&](const Vec2f& place, float height, float u, float v, const std::array<std::uint8_t, 3>& color) {
        mesh.vertices.push_back({RR_vec3Sub({place.x, place.y, height}, mesh.origin), {0, 0, 0}, u, v});
        mesh.colors.insert(mesh.colors.end(), {color[0], color[1], color[2], 255});
        return static_cast<std::uint32_t>(mesh.vertices.size() - 1);
    };
    // The picture of most of the ground beside the road is the one for its sides.
    std::map<TextId, std::pair<int, float>> pictures;
    struct Look {
        std::array<std::uint8_t, 3> road, left, right;
    };
    std::vector<Look> looks;
    for (const RoadSection& section : shape.sections) {
        Look look;
        const auto beside = [&](float out, float height) {
            const Vec2f place = along(section.middle, section.to_left, out);
            const std::optional<WorldHit> ground = standsOn(map, place.x, place.y, height);
            if (ground && !ground->part->texture.empty() && ground->part->surface != Surface::ROAD && ground->part->surface != Surface::BUILDING) {
                auto& [count, tile] = pictures[ground->part->texture];
                tile = count++ == 0 ? ground->tile : tile;
            }
            return ground ? ground->color : std::array<std::uint8_t, 3>{200, 200, 200};
        };
        look.left = beside(shape.half_width + section.left.run, section.left.height);
        look.right = beside(-shape.half_width - section.right.run, section.right.height);
        const std::array<std::uint8_t, 3> middle = beside(0, std::max(section.left.height, section.right.height));
        const auto gray = static_cast<std::uint8_t>(std::max((middle[0] + middle[1] + middle[2]) / 3, 150));
        look.road = {gray, gray, gray};
        looks.push_back(look);
    }
    const auto most = std::ranges::max_element(pictures, {}, [](const auto& entry) { return entry.second.first; });
    float tile = 8;
    if (most != pictures.end()) {
        mesh.side_picture = most->first;
        tile = most->second.second;
    }

    const auto addStrip = [&](std::uint32_t a, std::uint32_t b, std::uint32_t c, std::uint32_t d) { mesh.indices.insert(mesh.indices.end(), {a, b, c, a, c, d}); };
    std::uint32_t right = 0, left = 0;
    for (std::size_t i = 0; i < shape.sections.size(); i++) {
        const RoadSection& section = shape.sections[i];
        const float v = -section.dist / TILE_LENGTH;
        const std::uint32_t new_right = add(along(section.middle, section.to_left, -shape.half_width), section.right.height, 1, v, looks[i].road);
        const std::uint32_t new_left = add(along(section.middle, section.to_left, shape.half_width), section.left.height, 0, v, looks[i].road);
        if (i > 0) {
            addStrip(right, new_right, new_left, left);
        }
        right = new_right;
        left = new_left;
    }
    mesh.road_indices = static_cast<std::uint32_t>(mesh.indices.size());
    for (const bool is_left : {true, false}) {
        std::array<std::uint32_t, SIDE_CORNERS.size()> before{};
        for (std::size_t i = 0; i < shape.sections.size(); i++) {
            const RoadSection& section = shape.sections[i];
            const RoadSection::Side& side = is_left ? section.left : section.right;
            const float way = is_left ? 1.0f : -1.0f;
            std::array<std::uint32_t, SIDE_CORNERS.size()> corners{};
            for (std::size_t corner = 0; corner < corners.size(); corner++) {
                const Vec2f place = along(section.middle, section.to_left, way * (shape.half_width + side.run * SIDE_CORNERS[corner].out));
                corners[corner] = add(place, sideHeight(side, SIDE_CORNERS[corner].out), place.x / tile, -place.y / tile, is_left ? looks[i].left : looks[i].right);
            }
            for (std::size_t corner = 0; i > 0 && corner + 1 < corners.size(); corner++) {
                if (is_left) {
                    addStrip(before[corner], corners[corner], corners[corner + 1], before[corner + 1]);
                } else {
                    addStrip(before[corner + 1], corners[corner + 1], corners[corner], before[corner]);
                }
            }
            before = corners;
        }
    }
    for (std::size_t i = 0; i + 2 < mesh.indices.size(); i += 3) {
        Vertex* const corners[] = {&mesh.vertices[mesh.indices[i]], &mesh.vertices[mesh.indices[i + 1]], &mesh.vertices[mesh.indices[i + 2]]};
        const Vec3f normal = RR_vec3Cross(RR_vec3Sub(corners[1]->position, corners[0]->position), RR_vec3Sub(corners[2]->position, corners[0]->position));
        for (Vertex* const corner : corners) {
            corner->normal = RR_vec3Add(corner->normal, normal);
        }
    }
    for (Vertex& vertex : mesh.vertices) {
        RR_vec3Normalize(vertex.normal);
    }
    return mesh;
}

// --- The race over it ---

std::optional<Track> trackOf(const WorldRoad& road, const RoadShape& shape) {
    constexpr float NODE_WIDTH = 0.15f;  // see roadWidth()
    constexpr float WITH_TWO_LANES = 16;
    constexpr std::uint8_t TWO_LANES = 1 | 1 << 3;  // on each side
    constexpr std::uint8_t SHOULDER = 5 | 1 << 5;
    constexpr float BEFORE_START = 60, BEHIND_FINISH = 60;
    if (shape.curves.empty() || shape.length < SHORTEST_RACE) {
        return std::nullopt;
    }
    auto roads = std::make_shared<RoadNetwork>();
    RoadNode node;
    node.left_width = node.right_width = static_cast<std::uint8_t>(std::min(road.width / 2 / NODE_WIDTH, 255.0f));
    node.left_shoulder = node.right_shoulder = SHOULDER;
    node.lanes = road.width >= WITH_TWO_LANES ? TWO_LANES : 0;
    const auto add = [&](RoadNodeType type, const Vec2f& place) {
        node.type = type;
        node.x = place.x;
        node.y = place.y;
        roads->nodes.push_back(node);
    };
    add(RoadNodeType::JUNCTION, shape.curves.front().a);
    for (std::size_t i = 0; i < shape.curves.size(); i++) {
        add(i == 0 ? RoadNodeType::ROAD_START : RoadNodeType::POINT, shape.curves[i].a);
        add(RoadNodeType::CONTROL_POINT, shape.curves[i].c);
    }
    Vec2f end = shape.curves.back().b;
    if (!shape.is_loop) {
        // The riders look for their way behind the finish too, so for them it goes straight on.
        constexpr float FURTHER = 50;
        const Vec2f ahead = RR_bezier2Tangent(shape.curves.back(), 1);
        add(RoadNodeType::POINT, end);
        add(RoadNodeType::CONTROL_POINT, along(end, ahead, FURTHER));
        end = along(end, ahead, 2 * FURTHER);
    }
    add(RoadNodeType::ROAD_END, end);
    add(RoadNodeType::JUNCTION, end);
    roads->ends = {1, static_cast<int>(roads->nodes.size()) - 2};
    if (shape.is_loop) {
        roads->nodes.front().next_roads = {1};
        roads->nodes.back().next_roads = {0};
    }

    const auto placeAt = [&](float dist) {
        const auto next = std::ranges::lower_bound(shape.sections, dist, {}, &RoadSection::dist);
        const RoadSection& section = next != shape.sections.end() ? *next : shape.sections.back();
        // A quarter turn to the right of its left.
        return TrackPlace{section.middle.x, section.middle.y, RR_angleWrap(RR_atan2Fast(-section.to_left.x, section.to_left.y))};
    };
    Track track;
    track.title = road.name;
    track.own_roads = roads;
    track.start = placeAt(shape.is_loop ? RR_bezier2LengthRough(shape.curves.front()) / 2 : BEFORE_START);
    track.finish = shape.is_loop ? track.start : placeAt(shape.length - BEHIND_FINISH);
    return track;
}
