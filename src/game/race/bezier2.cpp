#include "bezier2.hpp"

#include <cmath>

#include "game/core/numbers.hpp"
#include "game/core/quadratic.hpp"

namespace {

// The three lines a - middle of ac - middle of cb - b run close around the curve.
struct RoughLines {
    Vec2f mid1;
    Vec2f mid2;
};

RoughLines roughLines(const Bezier2& curve) {
    return {{(curve.a.x + curve.c.x) * 0.5f, (curve.a.y + curve.c.y) * 0.5f}, {(curve.b.x + curve.c.x) * 0.5f, (curve.b.y + curve.c.y) * 0.5f}};
}

struct Crossings {
    int count = 0;
    float t[2] = {};
    float s[2] = {};
};

// `along` is the axis that the line mostly runs along, `across` the other one.
Crossings crossingsAlong(const Bezier2& curve, const Vec2f& p0, float d_across, float inv_along, float Vec2f::*along, float Vec2f::*across) {
    const auto& [a, b, c] = curve;
    const float minus_slope = -d_across * inv_along;
    Crossings found;
    // The curve put into the line's equation.
    found.count = RR_solveQuadratic(a.*across + b.*across - (c.*across + c.*across) + minus_slope * (a.*along + b.*along - (c.*along + c.*along)),
                                    2.0f * (c.*across - a.*across + minus_slope * (c.*along - a.*along)),
                                    a.*across - p0.*across + minus_slope * (a.*along - p0.*along), found.t[0], found.t[1]);
    for (int i = 0; i < found.count; i++) {
        const float t = found.t[i];
        const float u = 1.0f - t;
        found.s[i] = u * u * a.*along + t * t * b.*along + (t + t) * u * c.*along - p0.*along;
        found.s[i] *= inv_along;
    }
    return found;
}

Crossings crossings(const Bezier2& curve, const Vec2f& p0, const Vec2f& p1) {
    const float dx = p1.x - p0.x;
    const float dy = p1.y - p0.y;
    if (std::fabs(dx) > std::fabs(dy)) {
        return crossingsAlong(curve, p0, dy, 1.0f / dx, &Vec2f::x, &Vec2f::y);
    }
    if (std::fabs(dy) > 0.001f) {
        return crossingsAlong(curve, p0, dx, 1.0f / dy, &Vec2f::y, &Vec2f::x);
    }
    return {};
}

bool takeCrossing(const Bezier2& curve, const Crossings& found, int which, float& t, Vec2f& out, float& s) {
    s = found.s[which];
    t = found.t[which];
    out = RR_bezier2Point(curve, t);
    return true;
}

}  // namespace

Vec2f RR_bezier2Point(const Bezier2& curve, float t) {
    const auto& [a, b, c] = curve;
    const float tt = t * t;
    const float u = 1.0f - t;
    return {tt * b.x + u * u * a.x + (t + t) * u * c.x, tt * b.y + u * u * a.y + (t + t) * u * c.y};
}

Vec2f RR_bezier2Tangent(const Bezier2& curve, float t) {
    const auto& [a, b, c] = curve;
    const float u = 1.0f - t;
    const float c_weight = 1.0f - (t + t);
    Vec2f tangent = {2.0f * (t * b.x - u * a.x + c_weight * c.x), 2.0f * (t * b.y - u * a.y + c_weight * c.y)};
    RR_vec2Normalize(tangent);
    return tangent;
}

Vec2f RR_bezier2Normal(const Bezier2& curve, float t) {
    const Vec2f tangent = RR_bezier2Tangent(curve, t);
    return {-tangent.y, tangent.x};
}

float RR_bezier2ExtremeT(const Bezier2& curve) {
    const auto& [a, b, c] = curve;
    const float dx = c.x - a.x;
    const float curve_x = (b.x - a.x) - (dx + dx);
    const float dy = c.y - a.y;
    const float curve_y = (b.y - a.y) - (dy + dy);
    const float curve_sq = curve_x * curve_x + curve_y * curve_y;
    if (curve_sq == 0) {
        return 0.5f;  // a straight line with c in the middle
    }
    return -(dy * curve_y + dx * curve_x) / curve_sq;
}

float RR_bezier2Radius(const Bezier2& curve, float t) {
    const auto& [a, b, c] = curve;
    const float ex = b.x - a.x;
    const float dx = c.x - a.x;
    const float c_weight = 1.0f - (t + t);
    const float ey = b.y - a.y;
    const float dy = c.y - a.y;
    const Vec2f velocity = {2.0f * (t * ex + c_weight * dx), 2.0f * (t * ey + c_weight * dy)};
    float speed = RR_vec2Length(velocity);
    speed = speed * speed * speed;
    const float cross = 2.0f * velocity.x * (ey - 2.0f * dy) - 2.0f * velocity.y * (ex - 2.0f * dx);
    return std::fabs(cross) > 0.001f ? speed / cross : 0.0f;
}

float RR_bezier2LengthRough(const Bezier2& curve) {
    const auto [mid1, mid2] = roughLines(curve);
    float length = 0;
    length += RR_vec2Distance(curve.a, mid1);
    length += RR_vec2Distance(mid1, mid2);
    return length + RR_vec2Distance(mid2, curve.b);
}

float RR_bezier2DistanceRough(const Bezier2& curve, const Vec2f& p) {
    const auto [mid1, mid2] = roughLines(curve);
    float best = RR_vec2SegmentDistance(curve.a, mid1, p);
    float distance = RR_vec2SegmentDistance(mid1, mid2, p);
    if (distance < best) {
        best = distance;
    }
    distance = RR_vec2SegmentDistance(mid2, curve.b, p);
    if (distance < best) {
        best = distance;
    }
    return best;
}

bool RR_bezier2CrossLine(const Bezier2& curve, float& t, const Vec2f& p0, const Vec2f& p1, Vec2f& out, float& s) {
    const Crossings found = crossings(curve, p0, p1);
    if (found.count == 0) {
        return false;
    }
    int which = 0;
    if (found.count == 2) {
        const float s1 = found.s[0];
        const float s2 = found.s[1];
        if (std::fabs(s1) > std::fabs(s2)) {
            which = 1;
        } else if (std::fabs(s2) > std::fabs(s1)) {
            which = 0;
        } else {
            which = s1 > s2 ? 0 : 1;  // the one on p1's side
        }
    }
    return takeCrossing(curve, found, which, t, out, s);
}

bool RR_bezier2CrossLineOnCurve(const Bezier2& curve, float& t, const Vec2f& p0, const Vec2f& p1, Vec2f& out, float& s) {
    const Crossings found = crossings(curve, p0, p1);
    if (found.count == 0) {
        return false;
    }
    int which = 0;
    if (found.count == 2) {
        const float outside1 = RR_outsideRange(found.t[0], 0, 1);
        const float outside2 = RR_outsideRange(found.t[1], 0, 1);
        if (outside1 == 0 && outside1 == outside2) {
            which = std::fabs(found.s[0]) < std::fabs(found.s[1]) ? 0 : 1;
        } else {
            which = outside1 <= outside2 ? 0 : 1;
        }
    }
    return takeCrossing(curve, found, which, t, out, s);
}
