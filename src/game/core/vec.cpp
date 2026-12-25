#include "vec.hpp"

#include "angles.hpp"

float RR_vec2Normalize(Vec2f& v) {
    const float length = RR_vec2Length(v);
    if (length != 0) {
        const float inverse = 1 / length;
        v = {v.x * inverse, v.y * inverse};
    }
    return length;
}

Vec2f RR_vec2Rotate(const Vec2f& v, float angle) {
    const float sine = consoleSin(angle);
    const float cosine = consoleCos(angle);
    return {v.x * cosine - v.y * sine, v.y * cosine + v.x * sine};
}

float RR_vec2SegmentDistance(const Vec2f& a, const Vec2f& b, const Vec2f& p) {
    const Vec2f ab = RR_vec2Sub(b, a);
    const Vec2f ap = RR_vec2Sub(p, a);
    float t = RR_vec2Dot(ab, ap);  // how far along the line the nearest point is
    if (t < 0) {
        return RR_vec2Distance(a, p);
    }
    t /= RR_vec2Dot(ab, ab);
    if (t > 1) {
        return RR_vec2Distance(b, p);
    }
    const Vec2f way = {ap.x - t * ab.x, ap.y - t * ab.y};
    return RR_vec2Length(way);
}

bool RR_vec2InTriangleUv(const Vec2f& p, const Vec2f& o, const Vec2f& q, const Vec2f& point) {
    const Vec2f to_p = RR_vec2Sub(p, o);
    const Vec2f to_q = RR_vec2Sub(q, o);
    const Vec2f way = RR_vec2Sub(o, point);
    const float area = to_q.y * to_p.x - to_p.y * to_q.x;
    if (area == 0) {
        return false;
    }
    const float u = (way.y * to_q.x - way.x * to_q.y) / area;
    const float v = (to_p.y * way.x - to_p.x * way.y) / area;
    return u >= 0 && v >= 0 && u + v <= 1;
}

float RR_vec3Normalize(Vec3f& v) {
    const float length = RR_vec3Length(v);
    if (length != 0) {
        const float inverse = 1 / length;
        v = {v.x * inverse, v.y * inverse, v.z * inverse};
    }
    return length;
}

Vec3f RR_vec3Lerp(const Vec3f& a, const Vec3f& b, float t) {
    return {(1 - t) * a.x + t * b.x, (1 - t) * a.y + t * b.y, (1 - t) * a.z + t * b.z};
}

Vec3f RR_vec3Transform(const Vec3f& v, const Vec3f& a, const Vec3f& b, const Vec3f& c) {
    return {v.x * a.x + v.y * b.x + v.z * c.x, v.x * a.y + v.y * b.y + v.z * c.y, v.x * a.z + v.y * b.z + v.z * c.z};
}

Vec3f RR_vec3RotateX(const Vec3f& v, float angle) {
    const float cosine = consoleCos(angle);
    const float sine = consoleSin(angle);
    return {v.x, v.y * cosine - v.z * sine, v.z * cosine + v.y * sine};
}

Vec3f RR_vec3RotateY(const Vec3f& v, float angle) {
    const float cosine = consoleCos(angle);
    const float sine = consoleSin(angle);
    return {v.x * cosine + v.z * sine, v.y, v.z * cosine - v.x * sine};
}

Vec3f RR_vec3RotateZ(const Vec3f& v, float angle) {
    const float cosine = consoleCos(angle);
    const float sine = consoleSin(angle);
    return {v.x * cosine - v.y * sine, v.y * cosine + v.x * sine, v.z};
}

// Turns everything so that the axis lies on z, turns about z, and undoes the first turns.
Vec3f RR_vec3RotateAxis(const Vec3f& v, const Vec3f& axis, float angle) {
    const float yaw = RR_angleWrap(RR_atan2Fast(axis.x, axis.z));
    const float pitch = RR_angleWrap(RR_atan2Fast(axis.y, std::sqrt(axis.x * axis.x + axis.z * axis.z)));
    Vec3f turned = RR_vec3RotateX(RR_vec3RotateY(v, -yaw), pitch);
    turned = RR_vec3RotateZ(turned, angle);
    return RR_vec3RotateY(RR_vec3RotateX(turned, -pitch), yaw);
}

float RR_vec3SegmentDistance(const Vec3f& a, const Vec3f& b, const Vec3f& p) {
    const Vec3f ab = RR_vec3Sub(b, a);
    const Vec3f ap = RR_vec3Sub(p, a);
    float along_sq = RR_vec3Dot(ab, ap);
    if (along_sq < 0) {
        return RR_vec3Distance(a, p);
    }
    along_sq *= along_sq;
    const float length_sq = RR_vec3Dot(ab, ab);
    along_sq /= length_sq;
    if (along_sq > length_sq) {
        return RR_vec3Distance(b, p);
    }
    const float distance_sq = RR_vec3Dot(ap, ap) - along_sq;  // Pythagoras
    return std::sqrt(distance_sq < 0 ? 0 : distance_sq);
}
