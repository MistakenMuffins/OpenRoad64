// Short maths on Vec3f. Only for the renderer's own files.
#pragma once

#include <cmath>

#include "scene.hpp"

inline float dot(const Vec3f& a, const Vec3f& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

inline Vec3f cross(const Vec3f& a, const Vec3f& b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }

inline Vec3f normalized(const Vec3f& v, const Vec3f& otherwise) {
    const float length = std::sqrt(dot(v, v));
    return length > 0 && std::isfinite(length) ? Vec3f{v.x / length, v.y / length, v.z / length} : otherwise;
}
