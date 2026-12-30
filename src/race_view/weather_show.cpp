#include "weather_show.hpp"

#include <algorithm>
#include <cmath>

#include "game/core/angles.hpp"
#include "mixing.hpp"

namespace {

constexpr float CHANGE_SECONDS = 6;  // from none to all of something
constexpr float RAIN_FALLS = 13, SNOW_FALLS = 1.8f, STRONGEST_WIND = 11;  // metres a second
constexpr float SNOW_WIND = 0.7f;    // of the wind; flakes are blown about, but look better if they still fall
constexpr float REPEATS = 3200;      // metres: then it begins again, as large numbers are less exact. A multiple of SceneWeather's 32
constexpr Vec2f WIND_TO = {0.8f, 0.6f};
constexpr float CLOUD_SPEED = 0.01f, CLOUD_WIND = 0.06f;

// One chance for a lightning in each of these times.
constexpr double STRIKE_SECONDS = 3.5;
constexpr double LATEST_BEGIN = 0.8;  // of that time: it is over before the next one can come
constexpr float MOST_CHANCE = 0.8f;
constexpr float NEAREST_STRIKE = 250, FARTHEST_STRIKE = 2600;
constexpr float FLASH_SECONDS = 0.6f;

constexpr Rgba GREY_FOG = {0.60f, 0.64f, 0.70f, 1};
constexpr Rgba FOG_CLOUD = {0.77f, 0.79f, 0.81f, 1};  // whiter than the fog, or they wouldn't be seen in it
constexpr Rgba CLOUD = {0.60f, 0.62f, 0.67f, 1};
constexpr float WHITE_FULL = 1.2f;  // snow falls: so much of it lies

Rgba times(const Rgba& color, float part) { return {color.red * part, color.green * part, color.blue * part, color.alpha}; }

Rgba plus(const Rgba& a, const Rgba& b, float part) {
    return {a.red + b.red * part, a.green + b.green * part, a.blue + b.blue * part, a.alpha};
}

// What is left to chance in each lightning.
enum Chance : std::uint32_t { IS_THERE, BEGIN, DISTANCE, HEADING };

// From 0 to 1, the same on every PC.
float chanceOf(std::uint32_t number, Chance kind) {
    std::uint32_t mixed = number * 1597334677u ^ (kind + 1) * 3812015801u;
    mixed = (mixed ^ mixed >> 15) * 2246822519u;
    mixed = (mixed ^ mixed >> 13) * 3266489917u;
    return static_cast<float>((mixed ^ mixed >> 16) & 0xFFFFF) / static_cast<float>(0x100000);
}

// How bright it is after so many seconds. It flickers twice and goes in steps.
float flashAt(float age) {
    const float flash = age < 0.07f ? 1 : age < 0.13f ? 0.25f : age < 0.24f ? 0.8f : std::ceil((1 - age / FLASH_SECONDS) * 4) / 5;
    return std::max(flash, 0.0f);
}

void moveOn(Vec3f& moved, const Vec3f& speed, float seconds) {
    moved = {std::fmod(moved.x + speed.x * seconds, REPEATS), std::fmod(moved.y + speed.y * seconds, REPEATS), std::fmod(moved.z + speed.z * seconds, REPEATS)};
}

}  // namespace

std::optional<Strike> strikeAt(double race_seconds, float often) {
    if (!(often > 0) || !(race_seconds >= 0)) {
        return std::nullopt;
    }
    const auto number = static_cast<std::uint32_t>(race_seconds / STRIKE_SECONDS);
    const double begins = (number + static_cast<double>(chanceOf(number, BEGIN)) * LATEST_BEGIN) * STRIKE_SECONDS;
    const auto age = static_cast<float>(race_seconds - begins);
    if (chanceOf(number, IS_THERE) >= often * MOST_CHANCE || age < 0 || age >= FLASH_SECONDS) {
        return std::nullopt;
    }
    return Strike{number, age, between(NEAREST_STRIKE, FARTHEST_STRIKE, chanceOf(number, DISTANCE)), chanceOf(number, HEADING) * 2 * PI};
}

void WeatherShow::begin(const Sky& sky) {
    m_shown = sky.weather;
    m_strike.reset();
}

void WeatherShow::update(const Sky& sky, double race_seconds, float seconds) {
    for (const auto& [name, part] : WEATHER_PARTS) {
        const float most = seconds / CHANGE_SECONDS;
        m_shown.*part += std::clamp(sky.weather.*part - m_shown.*part, -most, most);
    }
    m_strike = strikeAt(race_seconds, m_shown.lightning);
    const float wind = m_shown.wind * STRONGEST_WIND;
    m_rain_speed = {WIND_TO.x * wind, WIND_TO.y * wind, -RAIN_FALLS};
    m_snow_speed = {WIND_TO.x * wind * SNOW_WIND, WIND_TO.y * wind * SNOW_WIND, -SNOW_FALLS};
    moveOn(m_rain_moved, m_rain_speed, seconds);
    moveOn(m_snow_moved, m_snow_speed, seconds);
    // Against the wind: what moves is where in the clouds one looks.
    const float clouds = (CLOUD_SPEED + CLOUD_WIND * m_shown.wind) * seconds;
    m_clouds_moved = {m_clouds_moved.x - WIND_TO.x * clouds, m_clouds_moved.y - WIND_TO.y * clouds};
}

FogCloudLook WeatherShow::fogClouds(const Scene& scene) const {
    // Between the sky's light and the ground's: at night the sky alone would leave nothing of them to be seen.
    const Rgba light = between(scene.sunlight.sky, plus(scene.sunlight.around, scene.sunlight.direct, 1), 0.5f);
    const auto lit = [](float color, float by) { return std::min(color * by, 1.0f); };
    return {m_shown.fog_clouds, {lit(FOG_CLOUD.red, light.red), lit(FOG_CLOUD.green, light.green), lit(FOG_CLOUD.blue, light.blue), 1}};
}

void WeatherShow::addTo(Scene& scene) const {
    scene.weather = {};
    scene.fog = {};
    scene.background.horizon = scene.background.above = Background{}.horizon;
    if (m_shown == Weather{}) {
        return;
    }
    SceneWeather& weather = scene.weather;
    weather.is_on = true;
    weather.rain = m_shown.rain;
    weather.snow = m_shown.snow;
    weather.rain_speed = m_rain_speed;
    weather.snow_speed = m_snow_speed;
    weather.rain_moved = m_rain_moved;
    weather.snow_moved = m_snow_moved;
    weather.clouds = m_shown.clouds;
    weather.cloud_color = CLOUD;
    weather.clouds_moved = m_clouds_moved;
    weather.wet = m_shown.wet_road;
    weather.heat = m_shown.heat;
    weather.white = std::min(m_shown.snow * WHITE_FULL, 1.0f);

    // Clouds take the sun, and give a little of it back from everywhere. So shadows fade.
    Sunlight& light = scene.sunlight;
    const float clouds = m_shown.clouds;
    light.around = plus(light.around, light.direct, clouds * 0.6f);
    light.direct = times(light.direct, 1 - clouds * 0.9f);
    light.disc.alpha *= 1 - clouds;
    light.stars *= 1 - clouds;
    const float left = 1 - m_shown.darkness * 0.6f;
    light.around = times(light.around, left);
    light.direct = times(light.direct, left);
    light.sky = times(light.sky, left);

    const float fog = m_shown.fog;
    scene.fog.thickness = fog;
    light.disc.alpha *= 1 - fog;
    light.stars *= 1 - fog;
    scene.fog.color = between(scene.fog.color, GREY_FOG, std::clamp(std::max(fog * 2, clouds), 0.0f, 1.0f));
    scene.background.horizon = scene.background.above = scene.fog.color;

    if (m_strike) {
        constexpr Rgba FLASH = {0.85f, 0.9f, 1, 1};
        const float flash = flashAt(m_strike->age);
        const float nearness = 1 - 0.5f * (m_strike->metres - NEAREST_STRIKE) / (FARTHEST_STRIKE - NEAREST_STRIKE);
        light.flash = times(FLASH, flash * nearness * 0.7f);
        light.around = plus(light.around, light.flash, 1);
        light.sky = plus(light.sky, FLASH, flash * nearness * 0.6f);
        weather.bolt = flash;
        weather.bolt_heading = m_strike->heading;
        weather.bolt_shape = m_strike->number;
    }
}
