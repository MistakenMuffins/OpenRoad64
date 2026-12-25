// Quadratic Bezier curves on the map: every piece of road and of a track's path is one. From the decomp's
// src/core/bezier2.c. Keep the order of the calculations, see core/vec.hpp.
#pragma once

#include "game/core/vec.hpp"

// Runs from a to b and is pulled towards c. A place on it is t: 0 at a, 1 at b.
struct Bezier2 {
    Vec2f a;
    Vec2f b;
    Vec2f c;
};

Vec2f RR_bezier2Point(const Bezier2& curve, float t);
// The direction in which it runs there, 1 long.
Vec2f RR_bezier2Tangent(const Bezier2& curve, float t);
// The direction to its left, 1 long.
Vec2f RR_bezier2Normal(const Bezier2& curve, float t);

// Where it bends most; can be outside of 0 to 1.
float RR_bezier2ExtremeT(const Bezier2& curve);
// The radius of its bend there, above 0 to the left; 0 if it is nearly straight.
float RR_bezier2Radius(const Bezier2& curve, float t);

// A little more than its length.
float RR_bezier2LengthRough(const Bezier2& curve);
float RR_bezier2DistanceRough(const Bezier2& curve, const Vec2f& p);

// Where it crosses the line through p0 and p1: the place on the curve (t) and on the line (s: 0 at p0, 1 at
// p1), and the point. Neither has to be within 0 to 1. False if they don't cross; then nothing is changed.
// Of two crossings the first function takes the one nearer to p0, the second one that is on the curve.
bool RR_bezier2CrossLine(const Bezier2& curve, float& t, const Vec2f& p0, const Vec2f& p1, Vec2f& out, float& s);
bool RR_bezier2CrossLineOnCurve(const Bezier2& curve, float& t, const Vec2f& p0, const Vec2f& p1, Vec2f& out, float& s);
