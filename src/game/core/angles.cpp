#include "angles.hpp"

#include <array>
#include <cmath>
#include <limits>

#include "numbers.hpp"

namespace {

// The sine from -PI / 2 to PI / 2: x - x^3 / 6 + ... with four numbers that fit it best. Worked out
// in 64 bits and rounded once at the end.
constexpr double SINE_3 = -0.166666595504277565;
constexpr double SINE_5 = 0.00833306624608215474;
constexpr double SINE_7 = -0.000198096029019379492;
constexpr double SINE_9 = 2.60578063796803717e-06;

constexpr double HALF_TURNS_PER_RADIAN = 0.318309886183790691;
// PI in two parts. A whole number times the first one is exact, so that little gets lost.
constexpr double PI_HIGH = 3.14159262180328369;
constexpr double PI_LOW = 3.17865095470563921e-08;

constexpr float SMALLEST_ANGLE = 0x1p-12f;  // the sine of less is the angle itself
constexpr float LARGEST_ANGLE = 0x1p28f;    // for more the answer is 0

float sineOfRemainder(double x, bool is_negated) {
    const double xx = x * x;
    const double polynomial = ((SINE_9 * xx + SINE_7) * xx + SINE_5) * xx + SINE_3;
    const auto sine = static_cast<float>(x + (x * xx) * polynomial);
    return is_negated ? -sine : sine;
}

int nearestWhole(double number) {
    return static_cast<int>(number >= 0 ? number + 0.5 : number - 0.5);
}

float answerForHugeAngle(float angle) {
    return std::isnan(angle) ? std::numeric_limits<float>::quiet_NaN() : 0;
}

// For a slope from -1 to 1, by a continued fraction with 14 steps.
constexpr float atanOfFlatSlope(float slope) {
    float rest = 0;
    for (float step = 14; step >= 1; step--) {
        rest = step * step * slope * slope / (rest + 1 + (step + step));
    }
    return slope / (rest + 1);
}

constexpr int TABLE_STEPS = 1024;

// atan(i / 1024).
constexpr std::array<float, TABLE_STEPS + 1> ATAN_TABLE = [] {
    std::array<float, TABLE_STEPS + 1> table{};
    for (int i = 0; i < TABLE_STEPS; i++) {
        table[i] = atanOfFlatSlope(static_cast<float>(i) * (1.0f / TABLE_STEPS));
    }
    table[TABLE_STEPS] = PI / 4;
    return table;
}();

// The entry just below the slope, without anything in between.
float RR_atanTableLookup(float slope) {
    return ATAN_TABLE[RR_clampI(wholePart(slope * TABLE_STEPS), 0, TABLE_STEPS)];
}

}  // namespace

float consoleSin(float angle) {
    const float size = std::abs(angle);
    if (size < SMALLEST_ANGLE) {
        return angle;
    }
    if (!(size < LARGEST_ANGLE)) {
        return answerForHugeAngle(angle);
    }
    double x = angle;
    int half_turns = 0;
    if (size >= 1) {
        half_turns = nearestWhole(x * HALF_TURNS_PER_RADIAN);
        x -= half_turns * PI_HIGH;
        x -= half_turns * PI_LOW;
    }
    return sineOfRemainder(x, half_turns % 2 != 0);
}

// The sine, a quarter turn further.
float consoleCos(float angle) {
    const float size = std::abs(angle);
    if (!(size < LARGEST_ANGLE)) {
        return answerForHugeAngle(angle);
    }
    double x = size;
    const int half_turns = nearestWhole(x * HALF_TURNS_PER_RADIAN + 0.5);
    const double turned = half_turns - 0.5;
    x -= turned * PI_HIGH;
    x -= turned * PI_LOW;
    return sineOfRemainder(x, half_turns % 2 != 0);
}

float consoleTan(float angle) {
    constexpr float HALF_TURNS = 0.31830987f;
    angle -= static_cast<float>(wholePart(angle * HALF_TURNS)) * PI;
    if (angle == 0) {
        return 0;
    }
    const float cosine = consoleCos(angle);
    return cosine == 0 ? std::numeric_limits<float>::max() : consoleSin(angle) / cosine;
}

float consoleAtan2(float y, float x) {
    if (x == 0) {
        return y > 0 ? PI / 2 : y < 0 ? -(PI / 2) : 0;
    }
    const float slope = y / x;
    float angle;
    if (std::abs(slope) <= 1) {
        angle = atanOfFlatSlope(slope);
    } else {
        const float rest = atanOfFlatSlope(1 / slope);
        angle = slope > 0 ? PI / 2 - rest : -(PI / 2) - rest;
    }
    if (x > 0) {
        return angle;
    }
    return y > 0 ? angle + PI : angle - PI;
}

float consoleAtan(float slope) {
    return consoleAtan2(slope, 1);
}

float consoleAsin(float sine) {
    if (std::abs(sine) > 1) {
        return 0;
    }
    const float cosine = std::sqrt(1 - sine * sine);
    if (cosine == 0) {
        return sine > 0 ? PI / 2 : -(PI / 2);
    }
    return consoleAtan2(sine, cosine);
}

float consoleAcos(float cosine) {
    if (std::abs(cosine) > 1) {
        return 0;
    }
    const float sine = std::sqrt(1 - cosine * cosine);
    if (sine == 0) {
        return cosine > 0 ? 0 : PI;
    }
    return PI / 2 - consoleAtan2(cosine, sine);
}

float RR_atan2Fast(float y, float x) {
    const bool is_right = x >= 0;  // which quarter it is in; then the table does for the first one
    const bool is_up = y >= 0;
    x = is_right ? x : -x;
    y = is_up ? y : -y;
    if (y == 0 && x == 0) {
        return 0;
    }
    if (x == y) {
        const int quarter = is_right ? (is_up ? 0 : 3) : (is_up ? 1 : 2);
        return static_cast<float>(quarter) * (PI / 2) + PI / 4;
    }
    if (y < x) {
        const float angle = RR_atanTableLookup(y / x);
        if (is_right) {
            return is_up ? angle : 2 * PI - angle;
        }
        return is_up ? PI - angle : angle + PI;
    }
    const float angle = RR_atanTableLookup(x / y);
    if (is_right) {
        return is_up ? PI / 2 - angle : angle + 3 * PI / 2;
    }
    return is_up ? angle + PI / 2 : 3 * PI / 2 - angle;
}

float RR_sqrtfSafe(float x) {
    return x < 0 ? 0 : std::sqrt(x);
}

float RR_angleWrap(float angle) {
    if (angle > PI) {
        const int half_turns = wholePart(angle * (1 / PI));
        angle -= static_cast<float>(half_turns) * PI;
        if (half_turns % 2 != 0) {
            angle -= PI;
        }
    } else if (angle <= -PI) {
        const int half_turns = wholePart(-angle * (1 / PI));
        angle += static_cast<float>(half_turns) * PI;
        if (half_turns % 2 != 0) {
            angle += PI;
        }
    }
    return angle;
}

float RR_angleDiff(float a, float b) {
    return RR_angleWrap(a - b);
}
