// From the decomp's src/core/bezier2.c.
#pragma once

#include <cmath>

// The real solutions of a x^2 + b x + c = 0: how many (0 to 2), and those.
inline int RR_solveQuadratic(float a, float b, float c, float& root1, float& root2) {
    float discriminant = b * b - a * 4 * c;
    if (a == 0) {
        if (b == 0) {
            return 0;
        }
        root1 = -c / b;
        return 1;
    }
    if (discriminant > 0) {
        a = 0.5f / a;
        discriminant = std::sqrt(discriminant);
        root1 = (-b + discriminant) * a;
        root2 = (-b - discriminant) * a;
        return 2;
    }
    if (discriminant < 0) {
        return 0;
    }
    root1 = b * -0.5f / a;
    return 1;
}
