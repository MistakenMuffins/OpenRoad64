#include "road_maker.hpp"

#include <algorithm>
#include <cmath>

#include "game/core/angles.hpp"
#include "road_ground.hpp"
#include "road_mouth.hpp"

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

// `way`: the road has to go that way there, 1 long.
struct LinePoint {
    RoadPoint point;
    std::optional<Vec2f> way = std::nullopt;
};
std::vector<LinePoint> lineOf(const std::vector<RoadPoint>& points) {
    std::vector<LinePoint> line;
    for (const RoadPoint& point : points) {
        line.push_back({point});
    }
    return line;
}

bool isLoop(const WorldRoad& road, std::size_t points) { return road.is_loop && points >= 3; }

// Two between each point and the next. They meet halfway, where both go the same way.
std::vector<Bezier2> curvesThrough(const std::vector<LinePoint>& points, bool is_loop) {
    constexpr float REACH = 0.27f;  // of the way to the next point: with it a ring of points becomes nearly a circle
    const std::size_t count = points.size();
    if (count < 2) {
        return {};
    }
    const auto place = [&](std::size_t i) { return RR_vec3ToVec2(points[i % count].point.position); };
    std::vector<Vec2f> ways(count);
    for (std::size_t i = 0; i < count; i++) {
        if (!is_loop && (i == 0 || i == count - 1)) {
            continue;
        }
        if (points[i].way) {
            ways[i] = *points[i].way;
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
        for (const std::size_t end : {std::size_t(0), count - 1}) {
            ways[end] = points[end].way.value_or(ways[end]);
        }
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

std::vector<Station> stationsAlong(const WorldMap& map, const std::vector<LinePoint>& points, const std::vector<Bezier2>& curves) {
    std::vector<Station> stations;
    float dist = 0;
    float ground = points.front().point.position.z;
    for (std::size_t i = 0; i < curves.size(); i++) {
        const RoadPoint& from = points[i / 2].point;
        const RoadPoint& to = points[(i / 2 + 1) % points.size()].point;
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

struct Across {
    float left = 0, right = 0;
};
Across sumOf(const Across& a, const Across& b) { return {a.left + b.left, a.right + b.right}; }
Across higherOf(const Across& a, const Across& b) { return {std::max(a.left, b.left), std::max(a.right, b.right)}; }

// The lowest straight line that is nowhere below these heights, which go from the right end to the left one. It leans at most
// by `most_apart`.
Across lineOver(std::span<const float> heights, float most_apart) {
    const std::size_t middle = heights.size() / 2;
    Across line = {heights[middle], heights[middle]};
    for (std::size_t i = 0; i < heights.size(); i++) {
        line.left = i >= middle ? std::max(line.left, heights[i]) : line.left;
        line.right = i <= middle ? std::max(line.right, heights[i]) : line.right;
    }
    line.left = std::max(line.left, line.right - most_apart);
    line.right = std::max(line.right, line.left - most_apart);
    float too_low = 0;
    for (std::size_t i = 0; i < heights.size(); i++) {
        const float part = static_cast<float>(i) / static_cast<float>(heights.size() - 1);
        too_low = std::max(too_low, heights[i] - (line.right + (line.left - line.right) * part));
    }
    return {line.left + too_low, line.right + too_low};
}

// Above all ground across the road. `tilt`: how the road lies here anyway; the result is from that.
Across acrossGround(const WorldMap& map, const Station& station, float half_width, const Across& tilt) {
    constexpr int SAMPLES = 6;  // on each side
    std::array<float, 2 * SAMPLES + 1> heights{};
    for (int i = -SAMPLES; i <= SAMPLES; i++) {
        const float part = static_cast<float>(i) / SAMPLES;
        const Vec2f place = along(station.middle, station.to_left, (half_width + MARGIN) * part);
        const std::optional<GroundSample> found = groundNear(map, place.x, place.y, station.ground);
        heights[static_cast<std::size_t>(i + SAMPLES)] = (found ? found->height : station.ground) - tilt.left * part;
    }
    const Across line = lineOver(heights, MOST_BANK * 2 * half_width);
    return {line.left + RAISE + station.lift, line.right + RAISE + station.lift};
}

// Fills up small dips, but never goes below `least`. `dists`: where along the road they are.
void smoothen(std::vector<float>& heights, const std::vector<float>& dists, bool is_loop) {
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
            const std::size_t last = i == 0 ? count - 2 : i - 1, next = i + 1 == count ? 1 : i + 1;
            const float to_last = i == 0 ? dists[count - 1] - dists[last] : dists[i] - dists[last];
            const float to_next = i + 1 == count ? dists[next] - dists[0] : dists[next] - dists[i];
            heights[i] = std::max(least[i], before[last] + (before[next] - before[last]) * to_last / std::max(to_last + to_next, 0.01f));
        }
    }
}

// How the road goes down on one side; `out`: that way, 1 long.
RoadSection::Side sideOf(const WorldMap& map, const Vec2f& edge, const Vec2f& out, float height, float longest = 10) {
    constexpr float SHORTEST = 1.5f, SLOPE = 1.6f;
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
        side.run = std::clamp((height - foot + BURIED) * SLOPE, SHORTEST, std::max(longest, SHORTEST));
        foot = groundAt(side.run).value_or(foot);
    }
    side.foot = std::min(foot, height) - BURIED;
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
    const float foot = std::max(lowestAt(run), height - BRIDGE_DROP) - BURIED;
    end.middle = along(last.middle, way, run);
    end.left = end.right = {foot, 1, foot - HEIGHT_STEP, 0};
    meets = std::clamp((height - foot - BURIED) / std::max(height - foot, 0.01f), 0.0f, 1.0f);
    return end;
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

std::optional<RoadEdge> edgeOfHook(const WorldMap& map, const RoadHook& hook, const Vec3f& place, std::span<const LaidRoad> laid) {
    if (hook.road.empty()) {
        constexpr float REACH = 10;
        return edgeOfGame(map, place, REACH);
    }
    constexpr float REACH = 100;  // the other road may have been moved
    const auto onto = std::ranges::find(laid, hook.road, &LaidRoad::name);
    return onto != laid.end() ? edgeOfRoad(*onto, place, REACH) : std::nullopt;
}

namespace {

// The heights of a mouth's rows and of the sections near it, as seen by somebody who leaves the old road. At first the new
// road is tilted as the old one goes up or down there; all heights are from that tilt.
class MouthHeights {
public:
    MouthHeights(const WorldMap& map, const MouthPlan& plan) : m_map(map), m_plan(plan) {
        constexpr float INSIDE = 2;  // metres
        const Vec3f left = plan.onEdge(0), right = plan.onEdge(1), middle = plan.onEdge(0.5f);
        const Vec2f inside = along(RR_vec3ToVec2(middle), plan.out(), -INSIDE);
        const std::optional<GroundSample> old_road = groundNear(map, inside.x, inside.y, middle.z);
        m_slope = old_road ? std::clamp((middle.z - old_road->height) / INSIDE, -STEEPEST, STEEPEST) : 0;
        m_level = (left.z + right.z) / 2;
        m_tilt = (left.z - right.z) / std::max(RR_vec2Distance(RR_vec3ToVec2(left), RR_vec3ToVec2(right)), 1.0f);
    }

    float level() const { return m_level; }

    Across tilt(float out, float half_width) const {
        constexpr float EVEN_AFTER = 40;
        const float left = m_tilt * std::clamp(1 - out / EVEN_AFTER, 0.0f, 1.0f) * half_width;
        return {left, -left};
    }

    Across tiltInRow(int row) const {
        const float part = static_cast<float>(row) / MouthPlan::ROWS;
        return tilt(part * m_plan.depth(), widthOf(part) / 2);
    }

    // Not lower than this: where the ground falls away, it goes over from the old road's slope to that in a wide curve.
    float crest(float out) const {
        constexpr float RADIUS = 80, STEEPEST_WAY = 0.5f;
        return out > (STEEPEST_WAY + m_slope) * RADIUS ? LOWEST : m_level + m_slope * out - out * out / (2 * RADIUS);
    }

    // Above the ground in this row and halfway to those beside it.
    Across needed(int row) const {
        const float size = 1.0f / MouthPlan::ROWS, part = static_cast<float>(row) * size;
        const float least = crest(part * m_plan.depth());
        const Across line = higherOf({least, least}, higherOf(over(part, false), over(part - size / 2, row == 1)));
        return higherOf(line, over(part + size / 2, false));
    }

private:
    static constexpr float STEEPEST = 0.12f, LOWEST = -100000;

    float widthOf(float part) const { return RR_vec2Distance(m_plan.corner(part, true), m_plan.corner(part, false)); }

    // `from_edge`: it is halfway from the edge, whose heights are fixed, so the next row has to be higher by twice as much.
    Across over(float part, bool from_edge) const {
        constexpr int SAMPLES = 24;
        constexpr float FULL_RAISE = 4;  // metres from the edge
        const float width = widthOf(part);
        std::array<float, SAMPLES + 1> heights{};
        for (int i = 0; i <= SAMPLES; i++) {
            const float across = 1 - static_cast<float>(i) / SAMPLES;
            const Vec3f place = m_plan.pointIn(part, across);
            const float out = std::max(RR_vec2Dot(RR_vec2Sub({place.x, place.y}, m_plan.place()), m_plan.out()), 0.0f);
            const float tilted = tilt(out, width / 2).left * (1 - 2 * across);
            const std::optional<GroundSample> ground = groundNear(m_map, place.x, place.y, m_level + tilted);
            const float wanted = (ground ? ground->height - tilted : m_level) + RAISE * std::min(out / FULL_RAISE, 1.0f) - place.z;
            heights[static_cast<std::size_t>(i)] = from_edge ? m_level + (wanted - m_level) * 2 : wanted;
        }
        return lineOver(heights, MOST_BANK * width);
    }

    const WorldMap& m_map;
    const MouthPlan& m_plan;
    float m_level = 0;             // of the edge
    float m_slope = 0, m_tilt = 0;  // of the old road: towards its edge, and up to the left
};

// The road begins behind the mouth, and goes straight on for a while.
void leaveStraight(std::vector<LinePoint>& line, const MouthPlan& plan, float straight, bool is_start) {
    constexpr float LEAST = 3, MOST_OF_WAY = 0.45f;  // metres; of the way to the next point
    const auto numberOf = [&](std::size_t from_end) { return is_start ? from_end : line.size() - 1 - from_end; };
    const Vec2f way = is_start ? plan.out() : Vec2f{-plan.out().x, -plan.out().y};
    const float height = plan.edge().pointAt(plan.edge().at).z;
    const Vec2f next = RR_vec3ToVec2(line[numberOf(1)].point.position);
    const Vec2f begin = plan.end();
    line[numberOf(0)] = {{{begin.x, begin.y, height}, 0}, way};
    const float length = std::min(straight, std::max(RR_vec2Distance(plan.place(), next) * MOST_OF_WAY, plan.depth() + LEAST));
    Vec2f last = begin;
    if (length >= plan.depth() + LEAST) {
        last = along(plan.place(), plan.out(), length);
        line.insert(line.begin() + static_cast<std::ptrdiff_t>(is_start ? 1 : line.size() - 1), {{{last.x, last.y, height}, 0}, way});
        if (line.size() > 3 && RR_vec2Distance(last, next) < LEAST) {
            line.erase(line.begin() + static_cast<std::ptrdiff_t>(numberOf(2)));
        }
    }
}

// One side of one row. `longest`: so far out it may go.
struct Foot {
    RoadSection::Side* side;
    Vec3f edge;
    Vec2f out;
    float longest;
};

// Next to a short side a long one would stand out like a step.
void evenOut(const WorldMap& map, std::vector<Foot>& feet) {
    constexpr float WIDER = 0.6f;  // for each metre along the road
    const auto limit = [&](std::size_t from, std::size_t to) {
        if (!feet[from].side->is_bridge) {
            const float apart = RR_vec2Distance(RR_vec3ToVec2(feet[from].edge), RR_vec3ToVec2(feet[to].edge));
            feet[to].longest = std::min(feet[to].longest, std::min(feet[from].side->run, feet[from].longest) + apart * WIDER);
        }
    };
    for (std::size_t i = 1; i < feet.size(); i++) {
        limit(i - 1, i);
    }
    for (std::size_t i = feet.size(); i-- > 1;) {
        limit(i, i - 1);
    }
    for (Foot& foot : feet) {
        if (!foot.side->is_bridge && foot.side->run > foot.longest) {
            *foot.side = sideOf(map, RR_vec3ToVec2(foot.edge), foot.out, foot.side->height, foot.longest);
        }
    }
}

void evenOutSides(const WorldMap& map, RoadShape& shape) {
    constexpr float LONGEST = 1000;
    for (const bool is_left : {true, false}) {
        std::vector<Foot> feet;
        const auto addMouth = [&](std::optional<RoadMouth>& mouth, bool is_its_left) {
            for (std::size_t i = 0; mouth && i < mouth->rows.size(); i++) {
                RoadRow& row = mouth->rows[i];
                feet.push_back(is_its_left ? Foot{&row.left, row.across.front(), row.left_out, LONGEST} : Foot{&row.right, row.across.back(), row.right_out, LONGEST});
            }
        };
        addMouth(shape.start_mouth, is_left);
        const std::size_t first = shape.is_loop || shape.start_mouth ? 0 : 1, behind = shape.sections.size() - (shape.is_loop || shape.end_mouth ? 0 : 1);  // free ends have no sides
        for (std::size_t i = first; i < behind; i++) {
            RoadSection& section = shape.sections[i];
            const RoadRow row = rowOf(section, shape.half_width);
            feet.push_back(is_left ? Foot{&section.left, row.across.front(), row.left_out, LONGEST} : Foot{&section.right, row.across.back(), row.right_out, LONGEST});
        }
        const std::size_t before_end = feet.size();
        addMouth(shape.end_mouth, !is_left);
        std::reverse(feet.begin() + static_cast<std::ptrdiff_t>(before_end), feet.end());
        evenOut(map, feet);
    }
}

}  // namespace

RoadShape shapeRoad(const WorldMap& map, const WorldRoad& road, std::span<const LaidRoad> laid) {
    RoadShape shape;
    shape.half_width = road.width / 2;
    shape.surface = lookOf(road) == RoadLook::DIRT ? Surface::DIRT_ROAD : Surface::ROAD;
    const std::vector<RoadPoint> points = usefulPoints(road);
    shape.is_loop = isLoop(road, points.size());
    std::vector<LinePoint> line = lineOf(points);
    const auto planOf = [&](const std::optional<RoadHook>& hook, const std::vector<RoadPoint>& all, bool is_start) {
        const std::optional<RoadEdge> edge = hook && !road.is_loop && all.size() > 1 ? edgeOfHook(map, *hook, (is_start ? all.front() : all.back()).position, laid) : std::nullopt;
        return edge ? possibleMouth(map, *edge, shape.half_width) : std::nullopt;
    };
    const std::optional<MouthPlan> start = planOf(road.start_hook, points, true), end = planOf(road.end_hook, points, false);
    if (start) {
        leaveStraight(line, *start, road.start_hook->straight, true);
    }
    if (end) {
        leaveStraight(line, *end, road.end_hook->straight, false);
    }
    shape.curves = curvesThrough(line, shape.is_loop);
    if (shape.curves.empty()) {
        return shape;
    }
    const std::vector<Station> stations = stationsAlong(map, line, shape.curves);
    shape.length = stations.back().dist;
    const std::optional<MouthHeights> start_heights = start ? std::optional<MouthHeights>(std::in_place, map, *start) : std::nullopt;
    const std::optional<MouthHeights> end_heights = end ? std::optional<MouthHeights>(std::in_place, map, *end) : std::nullopt;
    // Every second one is a section. Those between are only there so that no ground is missed.
    std::vector<float> lefts, rights, dists;
    std::vector<Across> tilts;
    const auto add = [&](const Across& across, const Across& tilt, float dist) {
        lefts.push_back(across.left);
        rights.push_back(across.right);
        tilts.push_back(tilt);
        dists.push_back(dist);
    };
    const auto turned = [](const Across& across) { return Across{across.right, across.left}; };  // seen from the other side
    if (start) {
        for (int row = 0; row < MouthPlan::ROWS; row++) {
            const float level = start_heights->level(), dist = static_cast<float>(row) / MouthPlan::ROWS * start->depth() - start->depth();
            add(row == 0 ? Across{level, level} : start_heights->needed(row), start_heights->tiltInRow(row), dist);
        }
    }
    const std::size_t first_section = lefts.size();
    for (std::size_t i = 0; i < stations.size(); i += 2) {
        const float from_start = start ? start->depth() + stations[i].dist : 0, from_end = end ? end->depth() + shape.length - stations[i].dist : 0;
        const Across tilt = sumOf(start ? start_heights->tilt(from_start, shape.half_width) : Across(), end ? turned(end_heights->tilt(from_end, shape.half_width)) : Across());
        Across across = acrossGround(map, stations[i], shape.half_width, tilt);
        for (const std::size_t near : {i - 1, i + 1}) {
            if (near < stations.size()) {
                across = higherOf(across, acrossGround(map, stations[near], shape.half_width, tilt));
            }
        }
        for (const auto& [heights, from] : {std::pair(&start_heights, from_start), std::pair(&end_heights, from_end)}) {
            if (*heights) {
                const float least = (*heights)->crest(from);
                across = higherOf(across, {least, least});
            }
        }
        add(across, tilt, stations[i].dist);
    }
    const std::size_t behind_sections = lefts.size();
    if (end) {
        for (int row = MouthPlan::ROWS; row-- > 0;) {
            const float level = end_heights->level(), out = static_cast<float>(row) / MouthPlan::ROWS * end->depth();
            add(row == 0 ? Across{level, level} : turned(end_heights->needed(row)), turned(end_heights->tiltInRow(row)), shape.length + end->depth() - out);
        }
    }
    if (shape.is_loop) {
        lefts.front() = lefts.back() = std::max(lefts.front(), lefts.back());
        rights.front() = rights.back() = std::max(rights.front(), rights.back());
    }
    smoothen(lefts, dists, shape.is_loop);
    smoothen(rights, dists, shape.is_loop);
    for (std::size_t i = 0; i < tilts.size(); i++) {
        lefts[i] += tilts[i].left;
        rights[i] += tilts[i].right;
    }
    for (std::size_t i = first_section; i < behind_sections; i++) {
        const Station& station = stations[(i - first_section) * 2];
        RoadSection section;
        section.middle = station.middle;
        section.to_left = station.to_left;
        section.dist = station.dist;
        const Vec2f to_right = {-station.to_left.x, -station.to_left.y};
        section.left = sideOf(map, along(station.middle, station.to_left, shape.half_width), station.to_left, lefts[i]);
        section.right = sideOf(map, along(station.middle, to_right, shape.half_width), to_right, rights[i]);
        shape.sections.push_back(section);
    }
    if (shape.is_loop) {
        shape.sections.back() = shape.sections.front();
        shape.sections.back().dist = shape.length;
        evenOutSides(map, shape);
        shape.sections.back() = shape.sections.front();
        shape.sections.back().dist = shape.length;
        return shape;
    }
    const HeightAt ground = [&map](const Vec2f& place, float near) {
        const std::optional<GroundSample> found = groundNear(map, place.x, place.y, near);
        return found ? std::optional(found->height) : std::nullopt;
    };
    const auto makeMouth = [&](const MouthPlan& plan, const std::vector<std::array<float, 2>>& heights) {
        RoadMouth mouth = mouthOf(plan, heights, ground, infoOf(lookOf(road)).edge_line > 0);
        for (RoadRow& row : mouth.rows) {
            const float longest = std::max(plan.depth() * 0.8f, 3.0f);  // in the round corner there isn't more room
            row.left = sideOf(map, RR_vec3ToVec2(row.across.front()), row.left_out, row.across.front().z, longest);
            row.right = sideOf(map, RR_vec3ToVec2(row.across.back()), row.right_out, row.across.back().z, longest);
        }
        return mouth;
    };
    std::vector<std::array<float, 2>> heights;
    if (start) {
        for (std::size_t i = 0; i < first_section; i++) {
            heights.push_back({lefts[i], rights[i]});
        }
        shape.start_mouth = makeMouth(*start, heights);
    } else {
        const Vec2f back = RR_bezier2Tangent(shape.curves.front(), 0);
        RoadSection first = endOf(map, shape.sections.front(), {-back.x, -back.y}, shape.half_width, shape.start_meets);
        first.dist = -RR_vec2Distance(first.middle, shape.sections.front().middle);
        shape.sections.insert(shape.sections.begin(), first);
    }
    if (end) {
        heights.clear();
        for (std::size_t i = lefts.size(); i > behind_sections; i--) {
            heights.push_back({rights[i - 1], lefts[i - 1]});
        }
        shape.end_mouth = makeMouth(*end, heights);
    } else {
        RoadSection last = endOf(map, shape.sections.back(), RR_bezier2Tangent(shape.curves.back(), 1), shape.half_width, shape.end_meets);
        last.dist = shape.length + RR_vec2Distance(last.middle, shape.sections.back().middle);
        shape.sections.push_back(last);
    }
    evenOutSides(map, shape);
    return shape;
}

RoadRow rowOf(const RoadSection& section, float half_width) {
    const Vec2f to_right = {-section.to_left.x, -section.to_left.y};
    const Vec2f left = along(section.middle, section.to_left, half_width), right = along(section.middle, to_right, half_width);
    return {{{left.x, left.y, section.left.height}, {right.x, right.y, section.right.height}}, section.left, section.right, section.to_left, to_right, section.dist};
}

std::vector<RoadRow> rowsOf(const RoadShape& shape) {
    std::vector<RoadRow> rows;
    if (shape.start_mouth) {
        rows = shape.start_mouth->rows;
    }
    for (const RoadSection& section : shape.sections) {
        rows.push_back(rowOf(section, shape.half_width));
    }
    if (shape.end_mouth) {
        for (auto row = shape.end_mouth->rows.rbegin(); row != shape.end_mouth->rows.rend(); ++row) {
            RoadRow& turned = rows.emplace_back(*row);
            std::ranges::reverse(turned.across);
            std::swap(turned.left, turned.right);
            std::swap(turned.left_out, turned.right_out);
            turned.dist = shape.length - row->dist;
        }
    }
    return rows;
}

std::vector<std::array<RowCorner, 3>> trianglesBetween(std::size_t first, std::size_t second) {
    std::vector<std::array<RowCorner, 3>> triangles;
    std::uint32_t a = 0, b = 0;
    while (a + 1 < first || b + 1 < second) {
        // Twice the middle of the next piece of each row, as a part of the whole row.
        const float next_a = a + 1 < first ? static_cast<float>(2 * a + 1) / static_cast<float>(first - 1) : 3;
        const float next_b = b + 1 < second ? static_cast<float>(2 * b + 1) / static_cast<float>(second - 1) : 3;
        if (next_a <= next_b) {
            triangles.push_back({{{a, false}, {b, true}, {a + 1, false}}});
            a++;
        } else {
            triangles.push_back({{{b, true}, {b + 1, true}, {a, false}}});
            b++;
        }
    }
    return triangles;
}

// --- The race over it ---

RoadNode nodeOfWidth(float width) {
    constexpr float NODE_WIDTH = 0.15f;  // see roadWidth()
    constexpr float WITH_TWO_LANES = 16;
    constexpr std::uint8_t TWO_LANES = 1 | 1 << 3;  // on each side
    constexpr std::uint8_t SHOULDER = 5 | 1 << 5;
    RoadNode node;
    node.left_width = node.right_width = static_cast<std::uint8_t>(std::min(width / 2 / NODE_WIDTH, 255.0f));
    node.left_shoulder = node.right_shoulder = SHOULDER;
    node.lanes = width >= WITH_TWO_LANES ? TWO_LANES : 0;
    return node;
}

std::optional<Track> trackOf(const WorldRoad& road, const RoadShape& shape) {
    constexpr float BEFORE_START = 60, BEHIND_FINISH = 60;
    if (shape.curves.empty() || shape.length < SHORTEST_RACE) {
        return std::nullopt;
    }
    auto roads = std::make_shared<RoadNetwork>();
    RoadNode node = nodeOfWidth(road.width);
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
