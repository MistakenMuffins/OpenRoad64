// Vector maths. From the decomp's src/core/vec.c.
#pragma once

// A point, a direction or a speed in 3D space.
struct Vec3f {
    float x = 0, y = 0, z = 0;
};

// The dot product: how far two vectors point the same way. Returns the length of a times the
// length of b times the cosine of the angle between them, so it is positive when they point
// roughly the same way, 0 at a right angle and negative when they point apart. If b has
// length 1, the result is how far a reaches along b.
// Keep the order of the additions: another order rounds differently from the original.
inline float RR_vec3Dot(const Vec3f& a, const Vec3f& b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}
