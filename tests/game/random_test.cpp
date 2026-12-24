// Compares game/core/random.hpp with the original C.

#include "game/core/random.hpp"

#include <bit>

#include "../check_test.hpp"

namespace original {
extern "C" void RR_randSeed(unsigned seed);
extern "C" unsigned RR_randNext(void);
extern "C" float RR_randF(float max);
extern "C" float RR_rand01(void);
extern "C" int RR_randI(int n);
}

int main() {
    bool same = true;
    Random random;
    for (unsigned seed : {0u, 1u, 64u, 0xFFFFFFFFu}) {
        random.seed = seed;
        original::RR_randSeed(seed);
        for (int i = 1; i <= 500'000; i++) {
            const float max = static_cast<float>(i) * 0.37f;
            same = same && RR_randNext(random) == original::RR_randNext();
            same = same && std::bit_cast<unsigned>(RR_randF(random, max)) == std::bit_cast<unsigned>(original::RR_randF(max));
            same = same && std::bit_cast<unsigned>(RR_rand01(random)) == std::bit_cast<unsigned>(original::RR_rand01());
            const int wanted = original::RR_randI(i);
            const int number = RR_randI(random, i);
            same = same && (number == wanted || (wanted == i && number == i - 1));  // the one fixed bug
        }
    }
    expect(same, "8 million numbers the same as the original's");

    // The seed before the one that gives 0xFFFFFFFF: found by running the sum backwards.
    unsigned inverse = 1;
    for (int i = 0; i < 5; i++) {
        inverse *= 2 - 1664525u * inverse;
    }
    const unsigned rare_seed = (0xFFFFFFFFu - 1013904223u) * inverse;
    original::RR_randSeed(rare_seed);
    random.seed = rare_seed;
    expect(original::RR_randI(10) == 10, "the original can pick entry 10 of a list of 10");
    expect(RR_randI(random, 10) == 9, "ours picks the last one instead");
    return finishTest("random_test");
}
