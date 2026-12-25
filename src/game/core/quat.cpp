#include "quat.hpp"

#include "angles.hpp"

namespace {

Quat RR_quatConjugate(const Quat& q) { return {-q.x, -q.y, -q.z, q.w}; }

}  // namespace

Quat RR_quatMul(const Quat& a, const Quat& b) {
    const Vec3f a_vec = {a.x, a.y, a.z};
    const Vec3f b_vec = {b.x, b.y, b.z};
    const Vec3f cross = RR_vec3Cross(a_vec, b_vec);
    return {cross.x + a.w * b.x + b.w * a.x, cross.y + a.w * b.y + b.w * a.y, cross.z + a.w * b.z + b.w * a.z,
            a.w * b.w - RR_vec3Dot(a_vec, b_vec)};
}

Quat RR_quatNormalize(const Quat& q) {
    const float inverse = 1 / std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    return {q.x * inverse, q.y * inverse, q.z * inverse, q.w * inverse};
}

Vec3f RR_quatRotate(const Quat& q, const Vec3f& v) {
    const Quat turned = RR_quatMul(RR_quatMul(q, {v.x, v.y, v.z, 0}), RR_quatConjugate(q));
    return {turned.x, turned.y, turned.z};
}

Quat RR_quatSlerp(float t, const Quat& a, const Quat& b) {
    float cos_angle = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
    float sign = 1;
    if (cos_angle < 0) {
        sign = -1;
        cos_angle = -cos_angle;
    }
    float a_weight;
    float b_weight;
    if (1 - cos_angle < 0.001f) {
        a_weight = 1 - t;
        b_weight = t * sign;
    } else {
        const float angle = consoleAcos(cos_angle);
        const float sin_angle = consoleSin(angle);
        a_weight = consoleSin((1 - t) * angle) / sin_angle;
        b_weight = sign * consoleSin(t * angle) / sin_angle;
    }
    return {b_weight * b.x + a_weight * a.x, b_weight * b.y + a_weight * a.y, b_weight * b.z + a_weight * a.z,
            b_weight * b.w + a_weight * a.w};
}

Quat RR_quatFromAxisAngle(const Vec3f& axis, float angle) {
    const float half_angle = angle * 0.5f;
    const float half_sin = consoleSin(half_angle);
    return {axis.x * half_sin, axis.y * half_sin, axis.z * half_sin, consoleCos(half_angle)};
}

Quat RR_quatFromDir2(float x, float y) {
    const float length = std::sqrt(x * x + y * y);
    if (length == 0) {
        return {};
    }
    // Sine and cosine of the half angle from the cosine of the whole one.
    const float sign = y < 0 ? -1.0f : 1.0f;
    const float half_cos = x * 0.5f / length;
    return {0, 0, sign * RR_sqrtfSafe(0.5f - half_cos), std::sqrt(half_cos + 0.5f)};
}

Quat RR_eulerToQuat(const Vec3f& euler) {
    const float cx = consoleCos(euler.x * 0.5f);
    const float cy = consoleCos(euler.y * 0.5f);
    const float cz = consoleCos(euler.z * 0.5f);
    const float sx = consoleSin(euler.x * 0.5f);
    const float sy = consoleSin(euler.y * 0.5f);
    const float sz = consoleSin(euler.z * 0.5f);
    return RR_quatNormalize({sx * (cy * cz) - cx * (sy * sz), cx * sy * cz + sx * cy * sz, cx * cy * sz - sx * sy * cz,
                             cx * (cy * cz) + sx * (sy * sz)});
}

Axes RR_quatToAxes(const Quat& q) {
    Axes axes;
    axes.x = {1 - 2 * (q.y * q.y + q.z * q.z), 2 * (q.x * q.y + q.w * q.z), 2 * (q.x * q.z - q.w * q.y)};
    RR_vec3Normalize(axes.x);
    axes.y = {2 * (q.y * q.x - q.w * q.z), 1 - 2 * (q.x * q.x + q.z * q.z), 2 * (q.y * q.z + q.w * q.x)};
    RR_vec3Normalize(axes.y);
    axes.z = {2 * (q.z * q.x + q.w * q.y), 2 * (q.z * q.y - q.w * q.x), 1 - 2 * (q.x * q.x + q.y * q.y)};
    RR_vec3Normalize(axes.z);
    return axes;
}

Vec3f RR_axesToEuler(const Axes& axes) {
    const Vec3f& x = axes.x;
    const Vec3f& z = axes.z;
    const float pitch = -consoleAsin(x.z);
    const float cos_pitch = RR_sqrtfSafe(1 - -x.z * -x.z);
    if (cos_pitch != 0) {
        const float roll = consoleAcos(z.z / cos_pitch);
        return {axes.y.z < 0 ? -roll : roll, pitch, RR_angleWrap(RR_atan2Fast(x.y, x.x))};
    }
    // Straight up or down, heading and roll are the same turn; all of it goes into the roll.
    // ORIGINAL BUG, kept: right only for straight down. For straight up the roll is off by half a turn,
    // for one step; it takes exactly 1, which hardly ever happens. Probably meant: atan2(-z.y, -x.z * z.x).
    return {RR_angleWrap(RR_atan2Fast(x.z * z.y, z.x)), pitch, 0};
}
