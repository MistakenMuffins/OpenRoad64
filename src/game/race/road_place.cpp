#include "game/race/road_place.hpp"

#include <algorithm>
#include <cmath>

namespace {

// From 0 to 1: the place on the curve that is nearest to `pos`.
float nearestT(const Bezier2& curve, const Vec2f& pos) {
    constexpr int PIECES = 8;
    float best_t = 0;
    float best_sq = std::numeric_limits<float>::max();
    Vec2f from = curve.a;
    for (int i = 0; i < PIECES; i++) {
        const Vec2f to = RR_bezier2Point(curve, static_cast<float>(i + 1) / PIECES);
        const Vec2f way = RR_vec2Sub(to, from);
        const float length_sq = RR_vec2Dot(way, way);
        const float part = length_sq > 0 ? std::clamp(RR_vec2Dot(RR_vec2Sub(pos, from), way) / length_sq, 0.0f, 1.0f) : 0.0f;
        const Vec2f there = {from.x + way.x * part, from.y + way.y * part};
        const float dist_sq = RR_vec2DistanceSq(pos, there);
        if (dist_sq < best_sq) {
            best_sq = dist_sq;
            best_t = (static_cast<float>(i) + part) / PIECES;
        }
        from = to;
    }
    return best_t;
}

}  // namespace

std::optional<RoadPlace> findRoadPlace(const TrackPath& path, const Vec2f& pos, int from, float farthest) {
    if (from < 0 || from > path.lastCurve()) {
        return std::nullopt;
    }
    RoadPlace best;
    float best_dist = std::numeric_limits<float>::max();
    float passed = 0;
    int node = from;
    // Each curve once: a circuit goes round, and other paths stay at their last curve.
    for (int i = 0; i < path.nodeCount() / 2; i++) {
        const Bezier2 curve = path.nodeCurve(node);
        const float length = RR_bezier2LengthRough(curve);
        if (RR_vec2Distance(pos, curve.a) - length < best_dist) {
            const float t = nearestT(curve, pos);
            const Vec2f there = RR_bezier2Point(curve, t);
            if (const float dist = RR_vec2Distance(pos, there); dist < best_dist) {
                best_dist = dist;
                best = {node, t, passed + t * length, -RR_vec2Dot(RR_vec2Sub(pos, there), RR_bezier2Normal(curve, t))};
            }
        }
        passed += length;
        const int next = RR_pathNodeNext(path, node);
        if (next == node || next == from || !(passed < farthest)) {
            break;
        }
        node = next;
    }
    return best;
}

std::optional<float> offsetFromLine(const TrackPath& path, const RoadPlace& place, float offset) {
    const Bezier2 curve = path.nodeCurve(place.node);
    Vec2f dir = RR_bezier2Normal(curve, place.t);
    const Vec2f middle = RR_bezier2Point(curve, place.t);
    const Vec2f pos = {middle.x - dir.x * offset, middle.y - dir.y * offset};
    int seg = place.node;
    if (static_cast<std::size_t>(seg) >= path.segs.size()) {
        return std::nullopt;
    }
    if (place.t < path.segs[static_cast<std::size_t>(seg)].t_min && seg > 0) {
        seg--;  // the join before it
    }
    float dist = 0;
    float t = 0;
    Vec2f out;
    return RR_pathCross(path, pos, seg, dist, t, out, dir) ? std::optional(dist) : std::nullopt;
}
