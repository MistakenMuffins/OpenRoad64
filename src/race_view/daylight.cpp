#include "daylight.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>

#include "game/core/angles.hpp"
#include "mixing.hpp"

namespace {

constexpr float TO_RADIANS = PI / 180;
constexpr float NOON_HEADING = 225 * TO_RADIANS;  // from x to y
constexpr float NOON_HEIGHT = 45;  // degrees
constexpr float DUSK_HEIGHT = -2;  // degrees: below it the moon gives the light
constexpr float SHADOW_STEP = 0.5f;  // degrees: shadows move on by these, or their blocks would never stand still
constexpr float LOWEST = 8;  // degrees: shadows get no longer than from here

// What the light is like when the sun stands at that height. Between two of them it is mixed.
struct Moment {
    float sun_height;
    Rgba direct, around, sky, disc;
    float stars;
    float lamps;  // how bright they are at least: they come on before it is dark
};
constexpr Rgba SUN = {1, 1, 0.85f, 1};
constexpr Rgba LOW_SUN = {1, 0.85f, 0.5f, 1};
constexpr Rgba NO_DISC = {1, 0.5f, 0.2f, 0};
constexpr Rgba MOON = {0.85f, 0.9f, 1, 1};
constexpr Rgba NO_MOON = {0.85f, 0.9f, 1, 0};
constexpr Moment MOMENTS[] = {
    {-18, {0.2f, 0.24f, 0.36f, 1}, {0.28f, 0.32f, 0.48f, 1}, {0.16f, 0.18f, 0.36f, 1}, MOON, 1, 0.4f},
    {-9, {0.06f, 0.07f, 0.12f, 1}, {0.36f, 0.37f, 0.52f, 1}, {0.34f, 0.3f, 0.48f, 1}, NO_MOON, 0.4f, 0.75f},
    {DUSK_HEIGHT, {0, 0, 0, 1}, {0.6f, 0.52f, 0.6f, 1}, {0.75f, 0.52f, 0.58f, 1}, NO_DISC, 0, 0.9f},
    {6, {0.42f, 0.26f, 0.12f, 1}, {0.68f, 0.6f, 0.64f, 1}, {1, 0.75f, 0.65f, 1}, LOW_SUN, 0, 1},
    {18, {0.36f, 0.3f, 0.23f, 1}, {0.68f, 0.65f, 0.66f, 1}, {1, 0.94f, 0.88f, 1}, SUN, 0, 0},
    {30, Sunlight{}.direct, Sunlight{}.around, Sunlight{}.sky, SUN, 0, 0},
};

}  // namespace

Sunlight sunlightAt(float sun_height, bool rises) {
    const float height = std::clamp(sun_height, MOMENTS[0].sun_height, std::rbegin(MOMENTS)->sun_height);
    const Moment* const after =
        std::find_if(std::begin(MOMENTS) + 1, std::end(MOMENTS) - 1, [&](const Moment& moment) { return moment.sun_height >= height; });
    const Moment& before = *(after - 1);
    const float part = (height - before.sun_height) / (after->sun_height - before.sun_height);

    Sunlight light;
    light.direct = between(before.direct, after->direct, part);
    light.around = between(before.around, after->around, part);
    light.sky = between(before.sky, after->sky, part);
    light.disc = between(before.disc, after->disc, part);
    light.stars = between(before.stars, after->stars, part);
    light.lamps = between(before.lamps, after->lamps, part);

    // The moon stands opposite the sun. They change places at dusk, when neither of them gives light.
    const bool is_night = sun_height < DUSK_HEIGHT;
    const float stands = std::round(sun_height / SHADOW_STEP) * SHADOW_STEP;
    // Half a turn from noon to midnight.
    const float turned = 2 * std::clamp(NOON_HEIGHT - stands, 0.0f, 2 * NOON_HEIGHT) * TO_RADIANS;
    const float heading = NOON_HEADING + (rises ? -turned : turned) + (is_night ? 180 * TO_RADIANS : 0);
    const float above = std::max(is_night ? -stands : stands, LOWEST) * TO_RADIANS;
    light.to_light = {std::cos(heading) * std::cos(above), std::sin(heading) * std::cos(above), std::sin(above)};
    return light;
}
