#include "game/riders/way.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

#include "game/race/racer_info.hpp"
#include "game/race/rules.hpp"

namespace {

constexpr int NO_NODE = -1;

float lengthOf(const TrackPath& path, int node) { return RR_maxF(RR_bezier2LengthRough(path.nodeCurve(node)), 0.01f); }

// The next curve that way, or NO_NODE at an end of the path. On a circuit number 0 and `start` are the same.
int nextNode(const TrackPath& path, int node, bool is_backward) {
    if (is_backward) {
        const int before = node == 0 ? path.start - 2 : node - 2;
        return before >= 0 ? before : NO_NODE;
    }
    const int after = RR_pathNodeNext(path, node);
    return after != node ? after : NO_NODE;
}

struct Nearest {
    WayPlace place;
    float dist_sq = std::numeric_limits<float>::max();
};

// The place on one curve that is nearest to pos.
Nearest nearestOnCurve(const TrackPath& path, int node, const Vec2f& pos) {
    constexpr int PARTS = 4;
    constexpr int REFINED = 3;
    const Bezier2 curve = path.nodeCurve(node);
    const float length = lengthOf(path, node);
    Nearest nearest;
    for (int i = 0; i <= PARTS; i++) {
        const float t = static_cast<float>(i) / PARTS;
        const float dist_sq = RR_vec2DistanceSq(RR_bezier2Point(curve, t), pos);
        if (dist_sq < nearest.dist_sq) {
            nearest = {{node, t}, dist_sq};
        }
    }
    for (int i = 0; i < REFINED; i++) {
        const float t = nearest.place.t;
        const Vec2f way = RR_vec2Sub(pos, RR_bezier2Point(curve, t));
        const float better = RR_clampF(t + RR_vec2Dot(way, RR_bezier2Tangent(curve, t)) / length, 0, 1);
        const float dist_sq = RR_vec2DistanceSq(RR_bezier2Point(curve, better), pos);
        if (!(dist_sq < nearest.dist_sq)) {
            break;
        }
        nearest = {{node, better}, dist_sq};
    }
    return nearest;
}

void takeNearer(Nearest& best, const Nearest& other) {
    if (other.dist_sq < best.dist_sq) {
        best = other;
    }
}

// On a circuit number 0 and `start` are the same curve, and the way round only ever comes to one of the two.
bool isSameCurve(const TrackPath& path, int a, int b) {
    const auto first = [&](int node) { return node == path.start ? 0 : node; };
    return first(a) == first(b);
}

// How many curves on it is from one node to another, below 0: back. Whichever is less.
int curvesBetween(const TrackPath& path, int from, int to) {
    int ahead = from;
    int behind = from;
    for (int i = 0; i <= path.nodeCount(); i++) {
        if (isSameCurve(path, ahead, to)) {
            return i;
        }
        if (isSameCurve(path, behind, to)) {
            return -i;
        }
        ahead = ahead != NO_NODE ? nextNode(path, ahead, false) : NO_NODE;
        behind = behind != NO_NODE ? nextNode(path, behind, true) : NO_NODE;
        if (ahead == NO_NODE && behind == NO_NODE) {
            break;
        }
    }
    return 0;
}

// Moves his place in the race there, and gives the way between.
float moveTo(const TrackPath& path, RacerInfo& info, const WayPlace& place) {
    const float before = info.node_dist + info.t * info.node_length;
    const int curves = curvesBetween(path, info.node, place.node);
    for (int i = 0; i < std::abs(curves); i++) {
        if (curves > 0) {
            info.node_dist += lengthOf(path, info.node);
        }
        info.node = nextNode(path, info.node, curves < 0);
        if (curves < 0) {
            info.node_dist -= lengthOf(path, info.node);
        }
    }
    info.node_length = RR_bezier2LengthRough(path.nodeCurve(info.node));
    info.t = place.t;
    return info.node_dist + info.t * info.node_length - before;
}

// How far `pos` is to the right of the road's middle there, as the race goes.
float offsetAt(const TrackPath& path, const WayPlace& place, const Vec2f& pos) {
    return -RR_vec2Dot(RR_vec2Sub(pos, middleAt(path, place)), RR_bezier2Normal(path.nodeCurve(place.node), place.t));
}

// Where he is beside the riders' line, which RR_pathCross only looks for ahead: so from a piece further back.
void findSegment(const TrackPath& path, PathPos& pos, const Vec2f& place, const Vec2f& to_left) {
    const int last = std::max(path.segCount() - 1, 0);
    const int beside = pos.node == path.start ? 0 : std::min(RR_pathSegOfNode(pos.node), last);
    int seg = std::max(beside - 1, 0);
    float offset = 0;
    float t = 0;
    Vec2f normal = to_left;
    Vec2f out;
    if (RR_pathCross(path, place, seg, offset, t, out, normal)) {
        pos.seg = seg;
        pos.offset = offset;
        pos.t = t;
        pos.normal = normal;
    } else {
        pos.seg = beside;
        pos.offset = pos.road_offset;
        pos.t = 0;
        pos.normal = to_left;
    }
    pos.normal_ahead = pos.normal;
}

}  // namespace

WayPlace placeFrom(const TrackPath& path, WayPlace from, float dist) {
    float length = lengthOf(path, from.node);
    float at = from.t * length + dist;
    for (int i = 0; i <= path.nodeCount() && (at < 0 || at > length); i++) {
        const bool is_backward = at < 0;
        const int next = nextNode(path, from.node, is_backward);
        if (next == NO_NODE) {
            break;
        }
        at -= is_backward ? 0 : length;
        from.node = next;
        length = lengthOf(path, next);
        at += is_backward ? length : 0;
    }
    from.t = RR_clampF(at / length, 0, 1);
    return from;
}

float wayBetween(const TrackPath& path, const WayPlace& a, const WayPlace& b) {
    RacerInfo info;
    info.node = a.node;
    info.t = a.t;
    info.node_length = RR_bezier2LengthRough(path.nodeCurve(a.node));
    return moveTo(path, info, b);
}

WayPlace nearestPlace(const TrackPath& path, const Vec2f& pos) {
    Nearest best;
    // On a circuit all after `start` comes again from node 2 on.
    const int last = path.start != 0 ? path.start - 2 : path.lastCurve();
    for (int node = 0; node <= last; node += 2) {
        takeNearer(best, nearestOnCurve(path, node, pos));
    }
    return best.place;
}

WayPlace followPlace(const TrackPath& path, const WayPlace& last, const Vec2f& pos) {
    constexpr int MOST_CURVES = 3;  // each way
    Nearest best = nearestOnCurve(path, last.node, pos);
    for (const bool is_backward : {false, true}) {
        int node = last.node;
        for (int i = 0; i < MOST_CURVES; i++) {
            node = nextNode(path, node, is_backward);
            if (node == NO_NODE) {
                break;
            }
            takeNearer(best, nearestOnCurve(path, node, pos));
        }
    }
    return best.place;
}

Vec2f middleAt(const TrackPath& path, const WayPlace& place) { return RR_bezier2Point(path.nodeCurve(place.node), place.t); }

void updatePlace(Ride& ride, Rider& rider) {
    constexpr float FAR_FROM_ROAD = 60;  // there another part of the way may have come nearer
    const TrackPath& path = ride.path;
    RacerInfo& info = rider.info;
    PathPos& pos = rider.path;
    const Vec2f place = RR_vec3ToVec2(rider.body.body.pos);
    const bool was_off_path = pos.off_since >= 0;
    WayPlace there = followPlace(path, placeOf(rider), place);
    if ((was_off_path || RR_vec2Distance(middleAt(path, there), place) > FAR_FROM_ROAD) && searchesNow(ride.world, rider.machine.racer)) {
        there = nearestPlace(path, place);
    }
    pos.node = there.node;
    pos.road_offset = offsetAt(path, there, place);
    pos.at_end = false;
    findSegment(path, pos, place, RR_bezier2Normal(path.nodeCurve(there.node), there.t));
    if (info.racing || info.is_cop || rider.is_beside_race) {
        const float moved = moveTo(path, info, there);
        pos.node = info.node;  // the same curve, but the original's code wants the same number too
        info.has_reached_path = true;
        noteSkipped(ride, rider, moved, was_off_path);
        if (!hasFinish(ride.world.rules.mode) && info.node_dist + info.t * info.node_length < 0) {
            // Without a finish everybody's place is somewhere on the one round.
            info.node_dist += path.lap_length;
            rider.orders.task_state.rounds_back++;
        }
        trackPosOf(ride.world, rider).dist = RR_racerInfoDist(ride, rider);
    }
    pos.off_since = -1;
}

// --- The road ahead ---

RoadAhead::RoadAhead(const TrackPath& path, const WayPlace& from, bool is_backward, float metres) {
    const float wanted = metres > 2 * SPACE ? metres / SPACE : 2;
    WayPlace place = from;
    for (m_count = 0; m_count < m_spots.size() && static_cast<float>(m_count) <= wanted; m_count++) {
        if (m_count > 0) {
            const WayPlace next = placeFrom(path, place, is_backward ? -SPACE : SPACE);
            if (next.node == place.node && next.t == place.t) {
                break;
            }
            place = next;
        }
        const auto node_at = [&](int offset) -> const PathNode& { return path.nodes[static_cast<std::size_t>(place.node + offset)]; };
        const PathNode& node = node_at(0);
        RoadSpot& spot = m_spots[m_count];
        spot.dist = static_cast<float>(m_count) * SPACE;
        spot.middle = middleAt(path, place);
        spot.along = RR_bezier2Tangent(path.nodeCurve(place.node), place.t);
        m_widest_gap = m_count > 0 ? RR_maxF(m_widest_gap, RR_vec2Distance(spot.middle, m_spots[m_count - 1].middle)) : 0;
        spot.left = roadWidth(node.left_width);
        spot.right = roadWidth(node.right_width);
        spot.left_side = innerShoulder(node.left_shoulder);
        spot.right_side = innerShoulder(node.right_shoulder);
        spot.is_junction = node.type != RoadNodeType::POINT && node_at(2).type != RoadNodeType::POINT;
        if (is_backward) {
            spot.along = {-spot.along.x, -spot.along.y};
            std::swap(spot.left, spot.right);
            std::swap(spot.left_side, spot.right_side);
        }
    }
}

RoadSpot RoadAhead::spotAt(float dist) const {
    const float number = RR_clampF(dist / SPACE, 0, static_cast<float>(m_count - 1));
    const std::size_t before = number >= 0 ? std::min(static_cast<std::size_t>(number), m_count - 1) : 0;  // not for NaN either
    const std::size_t after = std::min(before + 1, m_count - 1);
    const float part = number - static_cast<float>(before);
    RoadSpot spot = m_spots[part < 0.5f ? before : after];
    const RoadSpot& a = m_spots[before];
    const RoadSpot& b = m_spots[after];
    spot.dist = a.dist + (b.dist - a.dist) * part;
    spot.middle = {a.middle.x + (b.middle.x - a.middle.x) * part, a.middle.y + (b.middle.y - a.middle.y) * part};
    spot.along = {a.along.x + (b.along.x - a.along.x) * part, a.along.y + (b.along.y - a.along.y) * part};
    RR_vec2Normalize(spot.along);
    return spot;
}

const RoadSpot& RoadAhead::nearestTo(const Vec2f& pos) const {
    // So many spots on from one that is far away, none can be nearer than the best one yet.
    const float gap = m_widest_gap * 1.01f + 0.01f;
    std::size_t best = 0;
    float best_dist = RR_vec2Distance(m_spots[0].middle, pos);
    float dist = best_dist;
    for (std::size_t i = 1; i < m_count;) {
        dist = RR_vec2Distance(m_spots[i].middle, pos);
        if (dist < best_dist) {
            best = i;
            best_dist = dist;
        }
        const float skipped = (dist - best_dist) / gap;
        i += skipped > 1 ? static_cast<std::size_t>(RR_minF(skipped, static_cast<float>(m_spots.size()))) : 1;
    }
    return m_spots[best];
}
