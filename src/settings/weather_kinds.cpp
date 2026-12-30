#include "weather_kinds.hpp"

std::span<const WeatherKind> weatherKinds() {
    static constexpr WeatherKind KINDS[] = {
        {"race.weather.clear", {}},
        {"race.weather.cloudy", {.clouds = 0.5f, .wind = 0.25f}},
        {"race.weather.fog", {.fog = 0.75f, .clouds = 0.25f}},
        {"race.weather.fog_clouds", {.fog = 0.25f, .fog_clouds = 1, .clouds = 0.25f}},
        {"race.weather.rain", {.rain = 0.5f, .clouds = 0.75f, .darkness = 0.25f, .wind = 0.25f, .wet_road = 1}},
        {"race.weather.storm", {.rain = 1, .clouds = 1, .darkness = 0.75f, .wind = 0.75f, .lightning = 0.75f, .wet_road = 1}},
        {"race.weather.dry_storm", {.clouds = 1, .darkness = 0.75f, .wind = 0.5f, .lightning = 1}},
        {"race.weather.snow", {.snow = 0.5f, .clouds = 0.5f, .wind = 0.25f}},
        {"race.weather.blizzard", {.snow = 1, .fog = 0.5f, .clouds = 1, .wind = 1}},
    };
    return KINDS;
}

std::span<const DayTime> dayTimes() {
    static constexpr DayTime TIMES[] = {{"race.time.day", 45}, {"race.time.evening", 10}, {"race.time.night", -24}};
    return TIMES;
}
