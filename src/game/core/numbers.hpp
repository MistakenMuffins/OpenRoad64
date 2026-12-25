// Small helpers for numbers. The RR_ ones are from the decomp's src/core/util.c.
#pragma once

#include <limits>

constexpr float RR_clampF(float x, float low, float high) {
    if (x < low) {
        return low;
    }
    return high < x ? high : x;
}
constexpr int RR_clampI(int x, int low, int high) {
    if (x < low) {
        return low;
    }
    return high < x ? high : x;
}
// With a NaN, both give b.
constexpr float RR_minF(float a, float b) { return a <= b ? a : b; }
constexpr float RR_maxF(float a, float b) { return b <= a ? a : b; }
constexpr int RR_minI(int a, int b) { return a <= b ? a : b; }

// -1 below 0, else 1 (also for 0).
constexpr int RR_signI(float x) { return x < 0 ? -1 : 1; }

// How far x is outside of low to high; 0 inside.
constexpr float RR_outsideRange(float x, float low, float high) {
    if (low <= x) {
        return x <= high ? 0 : x - high;
    }
    return low - x;
}

// Quick length of (a, b): the larger side and 3/8 of the smaller one.
constexpr float RR_approxHypot(float a, float b) {
    a = a < 0 ? -a : a;
    b = b < 0 ? -b : b;
    return b < a ? a + b * 3 * 0.125f : b + a * 3 * 0.125f;
}

// The number without its fraction. A cast does the same, but PCs differ in what it gives for a number
// that is too large, and the console stopped with an error. Here that is the largest int, on every PC.
constexpr int wholePart(float x) {
    return x > -2147483904.0f && x < 2147483648.0f ? static_cast<int>(x) : std::numeric_limits<int>::max();
}
