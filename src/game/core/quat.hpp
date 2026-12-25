// Rotations. From the decomp's src/core/quat.c. Keep the order of the calculations, see vec.hpp.
#pragma once

#include "vec.hpp"

// A turn: the axis times the sine of half the angle, then the cosine of half the angle.
struct Quat {
    float x = 0, y = 0, z = 0, w = 1;
};

// The directions of a thing's own x, y and z axes in the world.
struct Axes {
    Vec3f x = {1, 0, 0};
    Vec3f y = {0, 1, 0};
    Vec3f z = {0, 0, 1};
};

inline Quat RR_quatAdd(const Quat& a, const Quat& b) { return {a.x + b.x, a.y + b.y, a.z + b.z, a.w + b.w}; }
// The rotation b followed by a.
Quat RR_quatMul(const Quat& a, const Quat& b);
// The same rotation, 1 long. q must not be all 0.
Quat RR_quatNormalize(const Quat& q);
// v turned by q, which has to be 1 long.
Vec3f RR_quatRotate(const Quat& q, const Vec3f& v);
// From a (t = 0) to b (t = 1) at an even speed, the short way round.
Quat RR_quatSlerp(float t, const Quat& a, const Quat& b);

// The axis has to be 1 long.
Quat RR_quatFromAxisAngle(const Vec3f& axis, float angle);
// Turns +x towards (x, y); nothing for (0, 0).
Quat RR_quatFromDir2(float x, float y);
// Euler angles: x is the roll, y the pitch (up is negative), z the heading; turned in this order.
Quat RR_eulerToQuat(const Vec3f& euler);
Axes RR_quatToAxes(const Quat& q);
Vec3f RR_axesToEuler(const Axes& axes);
