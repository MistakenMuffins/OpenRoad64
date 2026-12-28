// Values between two others: with `part` 0 it is `a`, with 1 it is `b`.
#pragma once

#include "render/scene.hpp"

inline float between(float a, float b, float part) { return a + (b - a) * part; }

inline Rgba between(const Rgba& a, const Rgba& b, float part) {
    return {between(a.red, b.red, part), between(a.green, b.green, part), between(a.blue, b.blue, part), between(a.alpha, b.alpha, part)};
}
