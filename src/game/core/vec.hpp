// Vector maths. From the decomp's src/core/vec.c. The original writes results through a pointer;
// here they are returned.
// Keep the order of all additions and multiplications: another order rounds differently from the
// original, and then the whole race runs differently.
#pragma once

#include <cmath>  // only for the square root, which is exact on every PC

struct Vec2f {
    float x = 0, y = 0;
};

// A point, a direction or a speed in 3D space.
struct Vec3f {
    float x = 0, y = 0, z = 0;
};

// --- 2D ---

inline Vec2f RR_vec2Add(const Vec2f& a, const Vec2f& b) { return {a.x + b.x, a.y + b.y}; }
inline Vec2f RR_vec2Sub(const Vec2f& a, const Vec2f& b) { return {a.x - b.x, a.y - b.y}; }
inline float RR_vec2Dot(const Vec2f& a, const Vec2f& b) { return a.x * b.x + a.y * b.y; }
inline float RR_vec2Length(const Vec2f& v) { return std::sqrt(v.x * v.x + v.y * v.y); }
inline float RR_vec2DistanceSq(const Vec2f& a, const Vec2f& b) {
    const Vec2f way = RR_vec2Sub(a, b);
    return way.x * way.x + way.y * way.y;
}
inline float RR_vec2Distance(const Vec2f& a, const Vec2f& b) { return std::sqrt(RR_vec2DistanceSq(a, b)); }
inline Vec2f RR_vec3ToVec2(const Vec3f& v) { return {v.x, v.y}; }

// Makes v 1 long, but leaves (0, 0) as it is. Returns the old length.
float RR_vec2Normalize(Vec2f& v);
// v turned by an angle, x towards y.
Vec2f RR_vec2Rotate(const Vec2f& v, float angle);
// From p to the line from a to b, which must not be the same point.
float RR_vec2SegmentDistance(const Vec2f& a, const Vec2f& b, const Vec2f& p);
// Whether the point is inside of the triangle p, o, q, whose corners can go round either way.
bool RR_vec2InTriangleUv(const Vec2f& p, const Vec2f& o, const Vec2f& q, const Vec2f& point);

// --- 3D ---

inline Vec3f RR_vec3Add(const Vec3f& a, const Vec3f& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline Vec3f RR_vec3Sub(const Vec3f& a, const Vec3f& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline Vec3f RR_vec3Negate(const Vec3f& v) { return {-v.x, -v.y, -v.z}; }
inline Vec3f RR_vec3Scale(const Vec3f& v, float s) { return {s * v.x, s * v.y, s * v.z}; }

// The dot product: how far two vectors point the same way. Returns the length of a times the
// length of b times the cosine of the angle between them, so it is positive when they point
// roughly the same way, 0 at a right angle and negative when they point apart. If b has
// length 1, the result is how far a reaches along b.
inline float RR_vec3Dot(const Vec3f& a, const Vec3f& b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

// The vector at right angles to both, as long as the area between them.
inline Vec3f RR_vec3Cross(const Vec3f& a, const Vec3f& b) {
    return {a.y * b.z - b.y * a.z, a.z * b.x - b.z * a.x, a.x * b.y - b.x * a.y};
}

inline float RR_vec3LengthSq(const Vec3f& v) { return v.x * v.x + v.y * v.y + v.z * v.z; }
inline float RR_vec3Length(const Vec3f& v) { return std::sqrt(RR_vec3LengthSq(v)); }
inline float RR_vec3DistanceSq(const Vec3f& a, const Vec3f& b) { return RR_vec3LengthSq(RR_vec3Sub(a, b)); }
inline float RR_vec3Distance(const Vec3f& a, const Vec3f& b) { return std::sqrt(RR_vec3DistanceSq(a, b)); }

// a without its part along b, which has to be 1 long. From the decomp's src/physics/collide.c.
inline Vec3f RR_vec3Reject(const Vec3f& a, const Vec3f& b) { return RR_vec3Sub(a, RR_vec3Scale(b, RR_vec3Dot(a, b))); }

// Makes v 1 long, but leaves (0, 0, 0) as it is. Returns the old length.
float RR_vec3Normalize(Vec3f& v);
// The point between a (t = 0) and b (t = 1).
Vec3f RR_vec3Lerp(const Vec3f& a, const Vec3f& b, float t);
// v.x a + v.y b + v.z c: with an object's axes as a, b and c, v goes from its directions into the world's.
Vec3f RR_vec3Transform(const Vec3f& v, const Vec3f& a, const Vec3f& b, const Vec3f& c);
// v turned by an angle about an axis: X turns y towards z, Y turns z towards x, Z turns x towards y.
Vec3f RR_vec3RotateX(const Vec3f& v, float angle);
Vec3f RR_vec3RotateY(const Vec3f& v, float angle);
Vec3f RR_vec3RotateZ(const Vec3f& v, float angle);
Vec3f RR_vec3RotateAxis(const Vec3f& v, const Vec3f& axis, float angle);
// From p to the line from a to b, which must not be the same point.
float RR_vec3SegmentDistance(const Vec3f& a, const Vec3f& b, const Vec3f& p);

// A value inside a triangle, from those at its corners: u and v say how far the place is from b's
// corner towards a's and towards c's.
inline float RR_barycentric(float a, float b, float c, float u, float v) {
    return b + u * (a - b) + v * (c - b);
}
