#include "road_mouth.hpp"

#include <algorithm>
#include <cmath>

#include "road_ground.hpp"
#include "world_rays.hpp"

namespace {

Vec2f along(const Vec2f& from, const Vec2f& way, float length) { return {from.x + way.x * length, from.y + way.y * length}; }
Vec2f leftOf(const Vec2f& way) { return {-way.y, way.x}; }

// The hillside is too steep there to leave the old road, or it is in a tunnel.
bool isBeforeWall(const WorldMap& map, const MouthPlan& plan) {
    const float height = plan.edge().pointAt(plan.edge().at).z;
    constexpr float STEEPEST = 0.75f, LEAST = 2;  // metres above the old road
    const float highest = height + LEAST + STEEPEST * plan.depth();
    const auto isHigh = [&](const Vec2f& place) {
        const std::optional<WorldHit> ground = standsOn(map, place.x, place.y, height);  // without other drawn roads
        return !ground || ground->position.z > highest;
    };
    return isHigh(plan.end()) || isHigh(plan.corner(1, true)) || isHigh(plan.corner(1, false));
}

}  // namespace

std::optional<MouthPlan> possibleMouth(const WorldMap& map, const RoadEdge& edge, float half_width) {
    const std::optional<MouthPlan> plan = MouthPlan::make(edge, half_width);
    return plan && !isBeforeWall(map, *plan) ? plan : std::nullopt;
}

std::optional<MouthPlan> MouthPlan::make(RoadEdge edge, float half_width) {
    constexpr float LEAST_ROUNDING = 1.5f, EVERY = 2;  // metres
    MouthPlan plan;
    const float length = edge.length();
    float rounding = 0;
    if (edge.is_end) {
        plan.m_reach = length / 2;
    } else {
        rounding = std::min(std::clamp(half_width, 4.0f, 9.0f), length / 2 - half_width);
        if (rounding < LEAST_ROUNDING) {
            return std::nullopt;
        }
        plan.m_reach = half_width + rounding;
        edge.at = std::clamp(edge.at, plan.m_reach, length - plan.m_reach);
    }
    plan.m_half_width = half_width;
    plan.m_from = edge.at - plan.m_reach;
    plan.m_edge = std::move(edge);
    const Vec3f left = plan.m_edge.pointAt(plan.m_from), right = plan.m_edge.pointAt(plan.m_from + 2 * plan.m_reach), middle = plan.m_edge.pointAt(plan.m_edge.at);
    Vec2f across = {left.x - right.x, left.y - right.y};
    if (RR_vec2Normalize(across) < 1) {
        return std::nullopt;
    }
    plan.m_place = {middle.x, middle.y};
    plan.m_out = {across.y, -across.x};

    // In a bend some of the old edge may be farther out than its middle.
    float farthest = 0, before = 0;
    std::vector<float> columns = {0, 1};
    for (int i = 1; i < static_cast<int>(plan.m_reach * 2 / EVERY); i++) {
        columns.push_back(static_cast<float>(i) * EVERY / (plan.m_reach * 2));
    }
    for (std::size_t i = 0; i < plan.m_edge.line.size(); i++) {
        const Vec3f& corner = plan.m_edge.line[i];
        before += i > 0 ? RR_vec2Distance(RR_vec3ToVec2(plan.m_edge.line[i - 1]), RR_vec3ToVec2(corner)) : 0;
        const float part = (before - plan.m_from) / (plan.m_reach * 2);
        if (part > 0 && part < 1) {
            columns.push_back(part);
            farthest = std::max(farthest, RR_vec2Dot(RR_vec2Sub(RR_vec3ToVec2(corner), plan.m_place), plan.m_out));
        }
    }
    for (const Vec3f& corner : {left, right}) {
        farthest = std::max(farthest, RR_vec2Dot(RR_vec2Sub(RR_vec3ToVec2(corner), plan.m_place), plan.m_out));
    }
    std::ranges::sort(columns);
    // A corner of the edge and one of ours at nearly the same place: the edge's own isn't lost, as it is no farther off.
    for (const float column : columns) {
        constexpr float APART = 0.05f;  // metres
        if (plan.m_columns.empty() || (column - plan.m_columns.back()) * plan.m_reach * 2 > APART) {
            plan.m_columns.push_back(column);
        }
    }
    plan.m_columns.back() = 1;
    plan.m_depth = farthest + (plan.m_edge.is_end ? std::clamp(std::fabs(half_width - plan.m_reach) * 4, 3.0f, 25.0f) : rounding);
    return plan;
}

Vec2f MouthPlan::edgeOutward(float across) const {
    constexpr float BESIDE = 0.5f;  // metres
    const float at = m_from + across * 2 * m_reach;
    const Vec3f left = m_edge.pointAt(at - BESIDE), right = m_edge.pointAt(at + BESIDE);
    Vec2f way = {left.x - right.x, left.y - right.y};
    RR_vec2Normalize(way);
    return {way.y, -way.x};
}

// A quarter of a round corner; at the end of a road only as wide as is needed to get from one width to the other.
Vec2f MouthPlan::corner(float part, bool is_left) const {
    const Vec2f from = RR_vec3ToVec2(onEdge(is_left ? 0.0f : 1.0f));
    const Vec2f side = is_left ? leftOf(m_out) : leftOf({-m_out.x, -m_out.y});
    const Vec2f to = along(end(), side, m_half_width);
    if (m_edge.is_end) {
        const float smooth = part * part * (3 - 2 * part);
        const float start_out = RR_vec2Dot(RR_vec2Sub(from, m_place), m_out), start_side = RR_vec2Dot(RR_vec2Sub(from, m_place), side);
        return along(along(m_place, m_out, start_out + (m_depth - start_out) * part), side, start_side + (m_half_width - start_side) * smooth);
    }
    const Vec3f foot = m_edge.pointAt(m_edge.at + (is_left ? -m_half_width : m_half_width));
    return RR_bezier2Point({from, to, {foot.x, foot.y}}, part);
}

Vec2f MouthPlan::outward(float part, bool is_left) const {
    constexpr float BESIDE = 0.02f;
    const Vec2f a = corner(std::max(part - BESIDE, 0.0f), is_left), b = corner(std::min(part + BESIDE, 1.0f), is_left);
    Vec2f way = RR_vec2Sub(b, a);
    RR_vec2Normalize(way);
    return is_left ? leftOf(way) : leftOf({-way.x, -way.y});
}

Vec3f MouthPlan::pointIn(float part, float across) const {
    const auto between = [&](const Vec2f& left, const Vec2f& right) { return Vec2f{left.x + (right.x - left.x) * across, left.y + (right.y - left.y) * across}; };
    const Vec3f edge = onEdge(across), left = onEdge(0), right = onEdge(1);
    const Vec2f straight = between(RR_vec3ToVec2(left), RR_vec3ToVec2(right)), here = between(corner(part, true), corner(part, false));
    const float share = (1 - part) * (1 - part);  // of the old edge's bends
    return {here.x + (edge.x - straight.x) * share, here.y + (edge.y - straight.y) * share, (edge.z - (left.z + (right.z - left.z) * across)) * share};
}

RoadMouth mouthOf(const MouthPlan& plan, const std::vector<std::array<float, 2>>& heights, const HeightAt& ground, bool has_edge_lines) {
    constexpr float OVER = 1;        // so far it lies on the old road, over the line along its edge
    constexpr float LINE_STRIP = 1;  // so wide the strip with the new edge line is
    constexpr int LINE_PIECES = 16;
    const RoadEdge& edge = plan.edge();
    RoadMouth mouth;
    mouth.place = plan.place();
    mouth.out = plan.out();
    mouth.depth = plan.depth();
    mouth.is_end = edge.is_end;
    mouth.onto = edge.look;
    mouth.onto_paint = edge.paint;
    mouth.light = edge.light;
    for (int i = 0; i < MouthPlan::ROWS; i++) {
        const float part = static_cast<float>(i) / MouthPlan::ROWS;
        const auto [left, right] = heights[static_cast<std::size_t>(i)];
        RoadRow row;
        for (const float across : plan.columns()) {
            Vec3f place = plan.pointIn(part, across);
            place.z += left + (right - left) * across;
            row.across.push_back(place);
        }
        row.left_out = plan.outward(part, true);
        row.right_out = plan.outward(part, false);
        row.dist = part * plan.depth() - plan.depth();
        mouth.rows.push_back(std::move(row));
    }
    const auto onOldRoad = [&](float across, float in) {
        const Vec3f on_edge = plan.onEdge(across);
        const Vec2f place = along(RR_vec3ToVec2(on_edge), plan.edgeOutward(across), -in);
        return Vec3f{place.x, place.y, ground(place, on_edge.z).value_or(on_edge.z)};
    };
    for (const float in : {ROAD_OVERLAP, OVER / 2, OVER}) {
        std::vector<Vec3f>& over = in == ROAD_OVERLAP ? mouth.rim : mouth.over.emplace_back();
        for (const float across : plan.columns()) {
            over.push_back(onOldRoad(across, in));
        }
    }
    if (edge.is_end || !has_edge_lines || !infoOf(edge.look).has_edge_lines) {
        return mouth;
    }
    for (const bool is_left : {true, false}) {
        for (int i = 0; i <= LINE_PIECES; i++) {
            const float part = static_cast<float>(i) / LINE_PIECES;
            const Vec2f outer = plan.corner(part, is_left), inner = along(outer, plan.outward(part, is_left), -LINE_STRIP);
            (is_left ? mouth.left_line : mouth.right_line).push_back({outer, inner});
        }
    }
    return mouth;
}
