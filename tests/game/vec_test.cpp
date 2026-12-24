// Compares game/core/vec.hpp with the original C, bit for bit.

#include "game/core/vec.hpp"

#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <random>

namespace original {
extern "C" float RR_vec3Dot(Vec3f* a, Vec3f* b);
}

namespace {

constexpr int RANDOM_COUNT = 1'000'000;
constexpr int MAX_PRINTED = 10;

int s_failures = 0;

bool sameResult(float a, float b) {
    return (std::isnan(a) && std::isnan(b)) || std::bit_cast<uint32_t>(a) == std::bit_cast<uint32_t>(b);
}

void checkDot(Vec3f a, Vec3f b) {
    const float expected = original::RR_vec3Dot(&a, &b);
    const float actual = RR_vec3Dot(a, b);
    if (sameResult(expected, actual)) {
        return;
    }
    s_failures++;
    if (s_failures <= MAX_PRINTED) {
        std::printf("FAIL  RR_vec3Dot (%.9g, %.9g, %.9g) . (%.9g, %.9g, %.9g): original %.9g, ours %.9g\n",
                    a.x, a.y, a.z, b.x, b.y, b.z, expected, actual);
    }
}

void testChosen() {
    constexpr float HUGE_VALUE = std::numeric_limits<float>::max();
    constexpr float TINY_VALUE = std::numeric_limits<float>::denorm_min();
    constexpr float INF = std::numeric_limits<float>::infinity();
    constexpr Vec3f VECTORS[] = {
        {0, 0, 0}, {-0.0f, -0.0f, -0.0f},
        {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {-1, 0, 0}, {0, -1, 0}, {0, 0, -1},
        {1, 2, 3}, {-1, -2, -3}, {3, 0, -1}, {0.1f, 0.2f, 0.3f},
        {1e8f, -1e8f, 1}, {1, 1, 1},  // together: the order of the additions shows
        {HUGE_VALUE, HUGE_VALUE, HUGE_VALUE}, {HUGE_VALUE, -HUGE_VALUE, 1}, {1e19f, 1e19f, -1e19f},
        {TINY_VALUE, TINY_VALUE, TINY_VALUE}, {1e-20f, -1e-20f, 1e-25f},
        {INF, 0, 0}, {-INF, 1, 1}, {INF, INF, INF}, {INF, -INF, 1},
    };
    for (const Vec3f& a : VECTORS) {
        for (const Vec3f& b : VECTORS) {
            checkDot(a, b);
        }
    }
}

void testRandom() {
    std::mt19937 random(64);
    // Sizes a game would use: -32768 to 32768.
    const auto ordinary = [&] { return static_cast<float>(static_cast<int32_t>(random())) / 65536.0f; };
    // Any float at all, infinities and NaNs too.
    const auto any = [&] { return std::bit_cast<float>(static_cast<uint32_t>(random())); };
    for (int i = 0; i < RANDOM_COUNT; i++) {
        checkDot({ordinary(), ordinary(), ordinary()}, {ordinary(), ordinary(), ordinary()});
        checkDot({any(), any(), any()}, {any(), any(), any()});
    }
}

}  // namespace

int main() {
    testChosen();
    testRandom();
    std::printf("vec_test: %d failed\n", s_failures);
    return s_failures == 0 ? 0 : 1;
}
