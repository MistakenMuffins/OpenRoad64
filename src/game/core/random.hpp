// Random numbers. From the decomp's src/core/util.c.
#pragma once

#include <algorithm>
#include <cstdint>

// Where a row of random numbers has got to. The original has one for everything. Here the race has
// its own in the World, and sounds and particles use others: otherwise a graphics setting could
// change who wins, and players online would drift apart.
struct Random {
    std::uint32_t seed = 1;  // the same seed gives the same numbers
};

// The next number, any of the 2^32: the last one times a constant plus another.
inline std::uint32_t RR_randNext(Random& random) {
    random.seed = random.seed * 1664525 + 1013904223;
    return random.seed;
}

// From 0 to max. Can be max itself, once in 33 million: a float can't hold the largest numbers
// exactly, and they are rounded up.
inline float RR_randF(Random& random, float max) {
    constexpr float ONE_OVER_2_32 = 2.3283064e-10f;
    const std::uint32_t number = std::min(RR_randNext(random), 0xFFFFFFFEu);
    return static_cast<float>(number) * ONE_OVER_2_32 * max;
}

// From 0 to 1, with the same rare 1.
inline float RR_rand01(Random& random) {
    constexpr float ONE_OVER_2_32 = 2.3283064e-10f;
    return static_cast<float>(RR_randNext(random)) * ONE_OVER_2_32;
}

// A whole number from 0 to count - 1, for picking from a list. The original's could be count itself
// once in 33 million, and whoever used it then read past the end of the list. That is fixed here.
inline int RR_randI(Random& random, int count) {
    return std::min(static_cast<int>(RR_randF(random, static_cast<float>(count))), count - 1);
}
