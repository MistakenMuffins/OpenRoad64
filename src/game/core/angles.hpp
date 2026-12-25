// Angles, in radians. Every function here gives the same bits on every PC, and the same as the
// original: players online would drift apart otherwise. So the race never calls std::sin and the
// like, whose results differ from one PC to the next.
#pragma once

constexpr float PI = 3.14159265f;

// --- What the console's system library and the original's compiler brought along ---

float consoleSin(float angle);  // __sinf
float consoleCos(float angle);  // __cosf
float consoleTan(float angle);  // tanf
// The original calls these where they are needed most exactly; else RR_atan2Fast. -PI to PI.
float consoleAtan2(float y, float x);
float consoleAtan(float slope);
float consoleAsin(float sine);    // 0 for what can't be a sine
float consoleAcos(float cosine);  // the same

// --- The decomp's src/core/atan.c, and the angles of vec.c ---

// The angle of the direction (x, y), 0 to 2 PI from +x towards +y; 0 for (0, 0). From a table, so up
// to 1/1000 wrong. That is part of how the original rides.
float RR_atan2Fast(float y, float x);
// The square root, but 0 for what is below 0.
float RR_sqrtfSafe(float x);
// The same angle within -PI to PI.
float RR_angleWrap(float angle);
// How far to turn from b to a, the short way round.
float RR_angleDiff(float a, float b);
