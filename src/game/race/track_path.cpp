#include "track_path.hpp"

#include <algorithm>
#include <cmath>

#include "game/core/angles.hpp"
#include "game/core/numbers.hpp"
#include "game/race/racer_info.hpp"
#include "game/race/roads.hpp"

namespace {

constexpr float JOIN_T = 0.24f;            // how much of a curve a join takes at most
constexpr float STRAIGHT_RADIUS = 500;     // a wider bend counts as straight
constexpr float NUDGE_MAX = 4.5f;          // how far the corners are cut
constexpr float SEARCH_FROM = -1000;       // ground units; from below everything

// --- The nodes (RR_pathNodesBuild) ---

// Swaps the left and the right half of what is packed.
std::uint8_t swapLanes(std::uint8_t lanes) {
    constexpr int ONE_SIDE = 7;
    constexpr int LEFT_SHIFT = 3;
    return static_cast<std::uint8_t>((lanes & RoadNode::EXTRA_LANE) | (lanes & ONE_SIDE) << LEFT_SHIFT | (lanes >> LEFT_SHIFT & ONE_SIDE));
}

std::uint16_t swapFlags(std::uint16_t flags) {
    constexpr int UNKNOWN_RIGHT = 0x20;  // nothing reads these two
    constexpr int UNKNOWN_LEFT = 0x40;
    constexpr int BOTH_SIDES = RoadNode::BLOCKED_LEFT | RoadNode::BLOCKED_RIGHT | UNKNOWN_LEFT | UNKNOWN_RIGHT;
    int swapped = flags & ~BOTH_SIDES;
    swapped |= (flags & RoadNode::BLOCKED_LEFT) != 0 ? RoadNode::BLOCKED_RIGHT : 0;
    swapped |= (flags & RoadNode::BLOCKED_RIGHT) != 0 ? RoadNode::BLOCKED_LEFT : 0;
    swapped |= (flags & UNKNOWN_RIGHT) != 0 ? UNKNOWN_LEFT : 0;
    swapped |= (flags & UNKNOWN_LEFT) != 0 ? UNKNOWN_RIGHT : 0;
    return static_cast<std::uint16_t>(swapped);
}

PathNode copyNode(const RoadNode& from, int dir, RoadNodeType type) {
    PathNode node = {type, from.lanes, from.flags, from.left_width, from.right_width, from.left_shoulder, from.right_shoulder, {from.x, from.y}};
    if (dir < 0) {
        node.lanes = swapLanes(from.lanes);
        node.flags = swapFlags(from.flags);
        node.left_width = from.right_width;
        node.right_width = from.left_width;
        node.left_shoulder = from.right_shoulder;
        node.right_shoulder = from.left_shoulder;
    }
    return node;
}

float RR_pathDistance(const TrackPath& path, int node, float t) {
    RacerInfo info;
    RR_racerInfoReset(path, info);
    return RR_racerInfoMove(path, info, node, t);
}

bool RR_pathNodesBuild(TrackPath& path, const RoadWalk& walk) {
    NetworkPlace first;
    first.node = RR_roadNodeNearest(walk.roads, walk.track.start, first.dir);
    first.road = RR_roadOfNode(walk.roads, first.node);
    int last_dir = 1;
    const int last = RR_roadNodeNearest(walk.roads, walk.track.finish, last_dir);

    // How many curves. Coming by the first node again: a circuit.
    int curve_count = 0;
    NetworkPlace place = first;
    for (;; curve_count++) {
        if (curve_count > static_cast<int>(walk.roads.nodes.size())) {
            return false;
        }
        place = RR_roadNodeNext(walk, place);
        if (curve_count > 0 && (place.node == first.node || place.node == last)) {
            curve_count++;
            path.end = curve_count * 2;
            path.start = place.node == first.node ? path.end : 0;
            break;
        }
    }
    curve_count++;  // and the one with the finish

    place = first;
    for (int i = 0; i < curve_count; i++) {
        const RoadNode& point = walk.node(place.node);
        path.nodes.push_back(copyNode(point, place.dir, point.type));
        path.nodes.push_back(copyNode(walk.node(place.node + place.dir), place.dir, RoadNodeType::CONTROL_POINT));
        place = RR_roadNodeNext(walk, place);
    }
    // The last point, and one more curve straight on.
    // ORIGINAL BUG, kept without a switch: here the shoulders are stored as the widths, and these nodes' own
    // shoulders are never set (ours are 0). It is behind the finish, where nobody rides far.
    const PathNode before = path.nodes.back();
    PathNode node = before;
    node.left_width = before.left_shoulder;
    node.right_width = before.right_shoulder;
    node.left_shoulder = 0;
    node.right_shoulder = 0;
    node.type = RoadNodeType::POINT;
    node.pos = walk.pos(place.node);
    const Vec2f straight = RR_vec2Sub(node.pos, before.pos);
    path.nodes.push_back(node);
    node.type = RoadNodeType::CONTROL_POINT;
    node.pos = RR_vec2Add(node.pos, straight);
    path.nodes.push_back(node);
    node.type = RoadNodeType::ROAD_END;
    node.pos = RR_vec2Add(node.pos, straight);
    path.nodes.push_back(node);

    path.finish_t = RR_pathNodeT(path, walk.track.finish, path.end);
    if (path.start != 0) {
        // ORIGINAL BUG (likely), kept without a switch: a whole number, so this is 0 unless it is exactly 1. The
        // laps are as long as they should be all the same.
        const auto start_t = static_cast<float>(wholePart(RR_pathNodeT(path, walk.track.start, path.start)));
        if (last != first.node) {
            path.finish_t = start_t;
        }
        path.lap_length = RR_pathDistance(path, path.start, start_t);
        path.lap_length -= start_t * RR_bezier2LengthRough(path.nodeCurve(0));
    }
    path.path_length = RR_pathDistance(path, path.end, path.finish_t);
    return true;
}

// --- The segments (RR_pathBuild) ---

// How far `pos` is from the straight line from a to b; `side` is 1 if it is to the right of the way from a to b.
float RR_vec2SegmentNearest(const Vec2f& a, const Vec2f& b, const Vec2f& pos, float& side) {
    const float dot = (a.y - pos.y) * (a.y - b.y) - (a.x - pos.x) * (b.x - a.x);
    // ORIGINAL BUG, kept without a switch: before a and behind b `side` stays as it was. Then a segment can be
    // moved to the wrong side; only computer riders follow that line.
    if (dot < 0) {
        return RR_approxHypot(a.x - pos.x, a.y - pos.y);
    }
    const float length = RR_approxHypot(a.x - b.x, a.y - b.y);
    if (length == 0) {
        return RR_approxHypot(b.x - pos.x, b.y - pos.y);
    }
    const float t = dot / (length * length);
    if (t > 1) {
        return RR_approxHypot(b.x - pos.x, b.y - pos.y);
    }
    const float dist = ((a.y - pos.y) * (b.x - a.x) - (a.x - pos.x) * (b.y - a.y)) / length;
    side = dist > 0 ? 1.0f : -1.0f;
    return dist > 0 ? dist : -dist;
}

class SegmentBuilder {
public:
    SegmentBuilder(TrackPath& path, const Ground& ground) : m_path(path), m_ground(ground) {}

    void RR_pathBuild() {
        int curve_count = 0;
        for (int node = 0; node != m_path.end; node = RR_pathNodeNext(m_path, node)) {
            curve_count++;
        }
        curve_count += 2;
        m_count = curve_count * 2;
        m_path.segs.assign(static_cast<std::size_t>(m_count), {});
        int node = 0;
        for (int i = 0; i < curve_count; i++) {
            seg(i * 2).curve = m_path.nodeCurve(node);
            if (m_path.start != 0 && node == m_path.start) {
                m_path.start_seg = i * 2;
            }
            node = RR_pathNodeNext(m_path, node);
        }
        RR_pathSmoothJoins(false);
        RR_pathCutCorners();
        RR_pathSmoothJoins(true);
    }

private:
    PathSeg& seg(int number) { return m_path.segs[static_cast<std::size_t>(number)]; }

    static void findBend(PathSeg& seg) {
        seg.bend_t = RR_bezier2ExtremeT(seg.curve);
        seg.bend_t = RR_clampF(seg.bend_t, seg.t_min, seg.t_max);
        seg.radius = RR_bezier2Radius(seg.curve, seg.bend_t);
        seg.mid = RR_bezier2Point(seg.curve, seg.bend_t);
    }

    static void setLevel(PathSeg& seg) {
        seg.normal = {0, 0, 1};
        seg.slope_cos = 1;
        seg.bank_sin = 0;
    }

    void findSlope(PathSeg& seg) {
        // The original has only a few cells of the world in memory here and may have to load others and look again,
        // from height 0. That finds the same ground on all of its tracks.
        GroundPoint point;
        point.x = seg.mid.x * GROUND_UNITS_PER_METRE;
        point.y = seg.mid.y * GROUND_UNITS_PER_METRE;
        point.z = SEARCH_FROM;
        RR_objUpdateGround(m_ground, point);
        seg.normal = point.now.normal;
        const Vec2f tangent = RR_bezier2Tangent(seg.curve, seg.bend_t);
        const Vec3f along = {tangent.x, tangent.y, 0};
        const Vec3f across = {-tangent.y, tangent.x, 0};
        const float slope_sin = RR_vec3Dot(along, seg.normal);
        seg.slope_cos = RR_sqrtfSafe(1.0f - slope_sin * slope_sin);
        seg.bank_sin = -RR_vec3Dot(across, seg.normal);
    }

    // Makes each odd segment start and end on its neighbours, with the corner between them as control point, and
    // finds where each segment bends most. The slopes only at the end, when the corners are cut.
    void RR_pathSmoothJoins(bool with_slopes) {
        seg(0).t_min = 0;
        for (int i = 2; i < m_count; i += 2) {
            PathSeg& before = seg(i - 2);
            PathSeg& join = seg(i - 1);
            PathSeg& after = seg(i);
            float before_t = 1.0f - JOIN_T;
            float after_t = JOIN_T;
            join.curve.a = RR_bezier2Point(before.curve, before_t);
            join.curve.b = RR_bezier2Point(after.curve, after_t);
            join.curve.c = before.curve.b;
            // As far from the corner on both sides.
            const float before_length = RR_vec2Distance(join.curve.a, join.curve.c);
            const float after_length = RR_vec2Distance(join.curve.b, join.curve.c);
            if (after_length < before_length) {
                before_t = 1.0f - JOIN_T * after_length / before_length;
                join.curve.a = RR_bezier2Point(before.curve, before_t);
            } else {
                after_t = JOIN_T * before_length / after_length;
                join.curve.b = RR_bezier2Point(after.curve, after_t);
            }
            before.t_max = before_t;
            after.t_min = after_t;
            join.t_min = 0;
            join.t_max = 1;
            for (PathSeg* const done : {&before, &join}) {
                findBend(*done);
                if (with_slopes) {
                    findSlope(*done);
                }
            }
        }
        PathSeg& last = seg(m_count - 2);
        last.t_max = 0.99f;
        findBend(last);
        setLevel(last);
        // One more, straight on from the end.
        constexpr float OVERLAP = 10;
        constexpr float HALF_LENGTH = 200;
        PathSeg& extra = seg(m_count - 1);
        Vec2f way = RR_vec2Sub(last.curve.b, last.curve.c);
        RR_vec2Normalize(way);
        const Vec2f half = {way.x * HALF_LENGTH, way.y * HALF_LENGTH};
        extra.curve.a = RR_vec2Sub(last.curve.b, {way.x * OVERLAP, way.y * OVERLAP});
        extra.curve.c = RR_vec2Add(extra.curve.a, half);
        extra.curve.b = RR_vec2Add(extra.curve.c, half);
        extra.t_min = 0;
        extra.t_max = 1;
        extra.bend_t = 0.5f;
        extra.mid = RR_bezier2Point(extra.curve, extra.bend_t);
        extra.radius = 20000;
        setLevel(extra);
    }

    // Moves a segment sideways, above 0 to the left: a curve by its control point, a join by the ends that it
    // shares with its neighbours.
    void RR_pathNudge(int number, float amount) {
        Vec2f way = RR_bezier2Normal(seg(number).curve, 0.5f);
        way.x *= amount;
        way.y *= amount;
        if ((number & 1) == 0) {
            seg(number).curve.c = RR_vec2Add(seg(number).curve.c, way);
            return;
        }
        seg(number - 1).curve.b = RR_vec2Add(seg(number - 1).curve.b, way);
        if (number + 1 < m_count) {
            seg(number + 1).curve.a = RR_vec2Add(seg(number + 1).curve.a, way);
        }
    }

    // Moves the line as a rider would cut the corners, one run of segments after the other.
    // ORIGINAL BUG, kept without a switch: the radius of a really straight segment is 0, so it counts as the
    // sharpest of a left bend. Few are that straight, and only computer riders follow the line.
    void RR_pathCutCorners() {
        float side = 0;
        int last = 0;
        for (int first = 0; first < m_count; first = last + 1) {
            last = std::fabs(seg(first).radius) <= STRAIGHT_RADIUS ? cutBend(first, side) : cutStraight(first, side);
        }
    }

    static bool bendsLeft(const PathSeg& seg) { return seg.radius >= 0; }

    // A run that bends the same way moves towards its chord: not at all at its ends, most at its sharpest
    // segment. Returns the last of the run.
    int cutBend(int first, float& side) {
        const bool is_left = bendsLeft(seg(first));
        side = is_left ? 1.0f : -1.0f;
        int sharpest = first;
        float min_radius = std::fabs(seg(first).radius);
        int last = first + 1;
        while (last < m_count && bendsLeft(seg(last)) == is_left && (std::fabs(seg(last).radius) < STRAIGHT_RADIUS || (last & 1) != 0)) {
            if (std::fabs(seg(last).radius) < min_radius) {
                sharpest = last;
                min_radius = std::fabs(seg(last).radius);
            }
            last++;
        }
        last--;
        const Vec2f chord_start = seg(first).curve.a;
        const Vec2f chord_end = seg(last).curve.b;
        float max_dist = 0;
        for (int i = first; i <= last; i++) {
            const float dist = RR_vec2SegmentNearest(chord_start, chord_end, RR_bezier2Point(seg(i).curve, 0.5f), side);
            if (max_dist < dist) {
                max_dist = dist;
            }
        }
        if (!(max_dist > 2.0f * NUDGE_MAX)) {
            return last;
        }
        if (sharpest > first) {
            float amount = 0;
            const float step = NUDGE_MAX / static_cast<float>(sharpest - first);
            for (int i = first; i <= sharpest; i++) {
                RR_pathNudge(i, amount * side);
                amount += step;
            }
        } else {
            RR_pathNudge(first, NUDGE_MAX * side);
        }
        if (last > sharpest) {
            const float step = NUDGE_MAX / static_cast<float>(last - sharpest);
            float amount = NUDGE_MAX;
            for (int i = sharpest + 1; i <= last; i++) {
                amount -= step;
                RR_pathNudge(i, amount * side);
            }
        }
        return last;
    }

    // A nearly straight run becomes straighter.
    int cutStraight(int first, float& side) {
        int last = first;
        while (last < m_count && std::fabs(seg(last).radius) > STRAIGHT_RADIUS) {
            last++;
        }
        last--;
        const Vec2f chord_start = seg(first).curve.a;
        const Vec2f chord_end = seg(last).curve.b;
        for (int i = first + 1; i <= last - 1; i++) {
            const float dist = RR_vec2SegmentNearest(chord_start, chord_end, RR_bezier2Point(seg(i).curve, 0.5f), side);
            RR_pathNudge(i, (dist > NUDGE_MAX ? NUDGE_MAX : dist) * side);
        }
        return last;
    }

    TrackPath& m_path;
    const Ground& m_ground;
    int m_count = 0;
};

bool hasAllRoads(const Track& track, const RoadNetwork& roads) {
    for (const int end : track.road_ends) {
        if (end < 0 || end >= static_cast<int>(roads.ends.size())) {
            return false;
        }
    }
    return roads.nodes.size() > 2 && !roads.ends.empty();
}

// --- Finding a place on the nodes ---

struct NodeSearch {
    float lowest_t;
    int most_curves;
    int repeats;
};

// Goes on from curve to curve while the line crosses the road behind the end of one. Repeated, the line stands
// square to the road in the end.
bool crossNodes(const TrackPath& path, const NodeSearch& search, const Vec2f& pos, int& node, float& dist, float& t, Vec2f& out, Vec2f& dir) {
    constexpr int MOST_UNCROSSED = 2;
    Vec2f line_end = RR_vec2Add(pos, dir);
    for (int i = 0; i < search.repeats; i++) {
        for (int tries = 0;;) {
            const bool is_crossed = RR_bezier2CrossLineOnCurve(path.nodeCurve(node), t, pos, line_end, out, dist);
            if (is_crossed && t < search.lowest_t) {
                return false;
            }
            if (is_crossed && !(t > 1)) {
                break;
            }
            tries++;
            node = RR_pathNodeNext(path, node);
            if (tries >= (is_crossed ? search.most_curves : MOST_UNCROSSED)) {
                return false;
            }
        }
        dir = RR_bezier2Normal(path.nodeCurve(node), RR_clampF(t, 0, 1));
        if (i > 0) {
            line_end = RR_vec2Add(pos, dir);
        }
    }
    return true;
}

// --- What stands in the way ---

// Sorted in, unless it is there already.
void RR_obstacleAdd(std::vector<Obstacle>& obstacles, const Obstacle& added) {
    const auto is_same = [&](const Obstacle& other) { return other.pos.x == added.pos.x && other.pos.y == added.pos.y; };
    if (obstacles.empty() || added.dist < obstacles.front().dist) {
        obstacles.insert(obstacles.begin(), added);
        return;
    }
    // Never before the first one, even if both are at the same distance.
    const auto next = std::ranges::lower_bound(obstacles.begin() + 1, obstacles.end(), added.dist, {}, &Obstacle::dist);
    if (next != obstacles.end() && (is_same(*(next - 1)) || (next->dist == added.dist && is_same(*next)))) {
        return;
    }
    obstacles.insert(next, added);
}

// The one after a random one, so never the first. After the last there is none: then nothing is taken out.
void RR_obstacleRemoveRandom(std::vector<Obstacle>& obstacles, Random& random) {
    const auto next = static_cast<std::size_t>(RR_randI(random, static_cast<int>(obstacles.size()))) + 1;
    if (next < obstacles.size()) {
        obstacles.erase(obstacles.begin() + static_cast<std::ptrdiff_t>(next));
    }
}

// Everything in the cells along the path that reaches onto the road or the inner band of its shoulders.
void RR_obstaclesBuild(TrackPath& path, const WorldMap& map) {
    constexpr int FIRST_TRUCK = 255;  // the kinds that stand for trucks
    constexpr int LAST_TRUCK = 257;
    constexpr float LONG_PATH = 10000;  // on longer ones less of the shoulders counts
    const float shoulder_scale = path.path_length > LONG_PATH ? LONG_PATH / path.path_length * 0.5f : 1.0f;
    const auto half = static_cast<float>(map.width * map.cell_size >> 1);
    const auto column = [&](float place) { return wholePart((place * GROUND_UNITS_PER_METRE + half) / static_cast<float>(map.cell_size)); };
    int last_cell = -1;
    for (int i = 0; i < path.nodeCount() - 2; i += 2) {
        const Vec2f& pos = path.nodes[static_cast<std::size_t>(i)].pos;
        const int number = column(pos.x) * map.width + column(pos.y);
        if (number == last_cell || number < 0 || number >= static_cast<int>(map.cells.size())) {
            continue;
        }
        last_cell = number;
        const WorldCell& cell = map.cells[static_cast<std::size_t>(number)];
        for (const CellSquare& square : cell.squares) {
            for (std::uint32_t j = 0; j < square.scenery.count; j++) {
                const SceneryItem& item = cell.scenery[cell.scenery_numbers[square.scenery.first + j]];
                if (item.kind >= FIRST_TRUCK && item.kind <= LAST_TRUCK) {
                    continue;
                }
                Vec2f dir = RR_bezier2Normal(path.nodeCurve(i), 0);
                int node = i > 0 ? i - 2 : 0;
                float dist = 0;
                float t = 0;
                Vec2f out;
                if (!RR_pathNodesCrossFar(path, RR_vec3ToVec2(item.position), node, dist, t, out, dir)) {
                    continue;
                }
                const PathNode& at = path.nodes[static_cast<std::size_t>(node)];
                const float left = roadWidth(at.left_width) + shoulder_scale * innerShoulder(at.left_shoulder);
                const float right = roadWidth(at.right_width) + shoulder_scale * innerShoulder(at.right_shoulder);
                if (dist + item.radius > -left && dist - item.radius < right && t > 0 && t < 1) {
                    path.found_obstacles.push_back({RR_vec3ToVec2(item.position), item.radius, RR_pathDistance(path, node, t)});
                }
            }
        }
    }
}

// --- How high the road is ---

// How high the highest ground below `from_height` is; if there is none, the lowest. All in metres.
std::optional<float> groundHeight(const Ground& ground, const Vec2f& place, float from_height) {
    GroundPoint point;
    point.x = place.x * GROUND_UNITS_PER_METRE;
    point.y = place.y * GROUND_UNITS_PER_METRE;
    point.z = from_height * GROUND_UNITS_PER_METRE;
    if (!RR_objUpdateGround(ground, point)) {
        return std::nullopt;
    }
    return point.z / GROUND_UNITS_PER_METRE;
}

// Follows the road from the curve's beginning, where it is at `level`, to `t_end`. Calls `at_step` with each place on the
// way and the road's level there.
template <typename AtStep>
RoadLevel followRoad(const Ground& ground, const Bezier2& curve, RoadLevel level, float t_end, AtStep at_step) {
    constexpr float STEP = 2;          // metres
    constexpr float MOST_CHANGE = 3;   // up or down in one step; more is another ground, above or below the road
    constexpr float LONGEST_GAP = 50;  // without the road's own ground; then the road goes on where there is some
    const int steps = std::max(1, static_cast<int>(std::ceil(RR_bezier2LengthRough(curve) * t_end / STEP)));
    for (int i = 1; i <= steps; i++) {
        const Vec2f place = RR_bezier2Point(curve, t_end * static_cast<float>(i) / static_cast<float>(steps));
        const std::optional<float> found = groundHeight(ground, place, level.height + MOST_CHANGE);
        level.gap += STEP;
        if (found && (std::fabs(*found - level.height) <= MOST_CHANGE || level.gap > LONGEST_GAP)) {
            level = {.height = *found, .gap = 0};
        }
        at_step(place, level);
    }
    return level;
}

void findRoadLevels(TrackPath& path, const Ground& ground) {
    constexpr float FAR_BELOW = 5;  // metres; a road can lie a little above the ground it is built on
    // The riders start on the lowest ground too.
    RoadLevel level = {.height = groundHeight(ground, path.nodes[0].pos, LOWEST_GROUND).value_or(0), .gap = 0};
    for (int node = 0; node <= path.lastCurve(); node += 2) {
        path.road_levels.push_back(level);
        bool is_bridge = false;
        level = followRoad(ground, path.nodeCurve(node), level, 1, [&](const Vec2f& place, const RoadLevel& road) {
            is_bridge = is_bridge || (road.gap == 0 && groundHeight(ground, place, LOWEST_GROUND).value_or(road.height) < road.height - FAR_BELOW);
        });
        path.is_bridge.push_back(is_bridge ? 1 : 0);
    }
}

}  // namespace

std::shared_ptr<const TrackPath> buildTrackPath(const Track& track, const Ground& ground) {
    const RoadWalk walk = {track.own_roads ? *track.own_roads : ground.map.roads, track};
    auto path = std::make_shared<TrackPath>();
    path->start_place = track.start;
    if (!hasAllRoads(track, walk.roads) || !RR_pathNodesBuild(*path, walk)) {
        return nullptr;
    }
    SegmentBuilder(*path, ground).RR_pathBuild();
    if (!RR_routeTurnsBuild(*path, walk, ground)) {
        return nullptr;
    }
    RR_obstaclesBuild(*path, ground.map);
    buildStartRows(*path, walk);
    findRoadLevels(*path, ground);
    return path;
}

std::vector<Obstacle> chooseObstacles(const TrackPath& path, Random random) {
    // The original's room for them in memory. It stays, as it decides how often riders crash on the longest tracks.
    constexpr std::size_t MOST = 192;
    std::vector<Obstacle> obstacles;
    for (const Obstacle& obstacle : path.found_obstacles) {
        if (obstacles.size() >= MOST - 1) {
            RR_obstacleRemoveRandom(obstacles, random);
        }
        if (obstacles.size() == MOST) {
            break;  // nothing was taken out for the second time: they know nothing of the rest of the way
        }
        RR_obstacleAdd(obstacles, obstacle);
    }
    return obstacles;
}

// --- Moving along the nodes ---

int RR_pathNodeNext(const TrackPath& path, int node) {
    if (node == path.start) {
        return 2;  // number 0 is at the same place
    }
    return node != path.lastCurve() ? node + 2 : node;
}

int RR_pathNodePrev(const TrackPath& path, int node) {
    return node == 0 ? path.start - 2 : node - 2;
}

int lapAt(const TrackPath& path, float dist) {
    if (path.start == 0 || !(path.lap_length > 0) || !(dist > path.path_length)) {
        return 0;
    }
    return static_cast<int>(std::ceil((dist - path.path_length) / path.lap_length));
}

float distInLap(const TrackPath& path, float dist) { return dist - static_cast<float>(lapAt(path, dist)) * path.lap_length; }

void RR_pathPlaceAt(const TrackPath& path, float dist, int from, int& node, float& t) {
    float length = RR_bezier2LengthRough(path.nodeCurve(from));
    float sum = 0;
    node = from;
    if (dist >= 0) {
        sum += length;
        // On a circuit there is no end, and a number from another PC may be so large that the sum never gets there.
        constexpr int MOST_ROUNDS = 10;
        for (int i = 0; sum < dist && i < MOST_ROUNDS * path.nodeCount(); i++) {
            node = RR_pathNodeNext(path, node);
            length = RR_bezier2LengthRough(path.nodeCurve(node));
            sum += length;
            if (node == path.lastCurve()) {
                break;
            }
        }
        t = 1.0f - (sum - dist) / length;
        return;
    }
    sum = dist;
    // The original goes on into other memory if it begins at the start of a path that isn't a circuit.
    while (sum < 0 && RR_pathNodePrev(path, node) >= 0) {
        node = RR_pathNodePrev(path, node);
        length = RR_bezier2LengthRough(path.nodeCurve(node));
        sum += length;
        if (node == 0) {
            break;
        }
    }
    t = sum / length;
}

float roadHeight(const TrackPath& path, const Ground& ground, int node, float t) {
    const RoadLevel& level = path.road_levels[static_cast<std::size_t>(node / 2)];
    return t > 0 ? followRoad(ground, path.nodeCurve(node), level, RR_minF(t, 1), [](const Vec2f&, const RoadLevel&) {}).height : level.height;
}

float roadSearchHeight(const TrackPath& path, const Ground& ground, int node, float t) {
    constexpr float ABOVE_ROAD = 2;
    return path.is_bridge[static_cast<std::size_t>(node / 2)] != 0 ? roadHeight(path, ground, node, t) + ABOVE_ROAD : LOWEST_GROUND;
}

float RR_pathNodeT(const TrackPath& path, const TrackPlace& place, int node) {
    return curveT(path.nodeCurve(node), place);
}

// --- Finding a place ---

// Tries segment after segment while the line crosses the path behind the part of one that counts.
bool RR_pathCross(const TrackPath& path, const Vec2f& pos, int& seg, float& dist, float& t, Vec2f& out, Vec2f& dir) {
    constexpr int MOST_UNCROSSED = 2;
    constexpr int MOST_SEGS = 5;
    constexpr float LOWEST_T = -2;
    constexpr float MOST_DIST = 100;
    const Vec2f line_end = RR_vec2Add(pos, dir);
    int found = seg;
    for (int tries = 0;;) {
        const PathSeg& tried = path.segs[static_cast<std::size_t>(found)];
        const bool is_crossed = RR_bezier2CrossLineOnCurve(tried.curve, t, pos, line_end, out, dist);
        if (is_crossed && t < LOWEST_T) {
            return false;
        }
        if (is_crossed && !(tried.t_max < t)) {
            break;
        }
        found++;
        const bool is_round = found == path.start_seg;
        if (is_round) {
            found = 0;
        }
        if (!is_crossed) {
            tries++;
            // The original looks behind the end of its list here, where it finds nothing either.
            if (tries >= MOST_UNCROSSED || found >= path.segCount()) {
                return false;
            }
        } else if (!is_round) {
            tries++;
            if (tries >= MOST_SEGS || found >= path.segCount()) {
                return false;
            }
        }
    }
    const PathSeg& there = path.segs[static_cast<std::size_t>(found)];
    t = RR_clampF(t, there.t_min, 1);
    dir = RR_bezier2Normal(there.curve, t);
    if (std::fabs(dist) > MOST_DIST) {
        return false;
    }
    seg = found;
    return true;
}

bool RR_pathNodesCross(const TrackPath& path, const Vec2f& pos, int& node, float& dist, float& t, Vec2f& out, Vec2f& dir) {
    return crossNodes(path, {.lowest_t = -2, .most_curves = 5, .repeats = 1}, pos, node, dist, t, out, dir);
}

bool RR_pathNodesCrossAhead(const TrackPath& path, const Vec2f& pos, int& node, float& dist, float& t, Vec2f& out, Vec2f& dir) {
    return crossNodes(path, {.lowest_t = 0, .most_curves = 5, .repeats = 3}, pos, node, dist, t, out, dir);
}

// Goes back too, but no further than the start of the path.
bool RR_pathNodesCrossBothWays(const TrackPath& path, const Vec2f& pos, int& node, float& dist, float& t, Vec2f& out, Vec2f& dir) {
    constexpr int REPEATS = 3;
    constexpr int MOST_FORWARD = 2;  // or not crossed at all
    constexpr int MOST_BACK = 5;
    Vec2f line_end = RR_vec2Add(pos, dir);
    for (int i = 0; i < REPEATS; i++) {
        for (int tries = 0;;) {
            const bool is_crossed = RR_bezier2CrossLineOnCurve(path.nodeCurve(node), t, pos, line_end, out, dist);
            if (is_crossed && t > 2) {
                return false;
            }
            if (is_crossed && !(t > 1) && !(t < 0)) {
                break;
            }
            tries++;
            node = is_crossed && t > 1 ? RR_pathNodeNext(path, node) : RR_pathNodePrev(path, node);
            if (tries >= (is_crossed && t < 0 ? MOST_BACK : MOST_FORWARD) || node <= 0) {
                return false;
            }
        }
        dir = RR_bezier2Normal(path.nodeCurve(node), RR_clampF(t, 0, 1));
        if (i > 0) {
            line_end = RR_vec2Add(pos, dir);
        }
    }
    return true;
}

bool RR_pathNodesCrossFar(const TrackPath& path, const Vec2f& pos, int& node, float& dist, float& t, Vec2f& out, Vec2f& dir) {
    return crossNodes(path, {.lowest_t = -2, .most_curves = 13, .repeats = 3}, pos, node, dist, t, out, dir);
}
