// The usual kinds of weather and times of day that one can choose, for the menus before a race and for the World Editor.
#pragma once

#include <span>

#include "game/world.hpp"

struct WeatherKind {
    const char* name_key;
    Weather weather;
};
std::span<const WeatherKind> weatherKinds();  // the first one is clear

struct DayTime {
    const char* name_key;
    float sun_height;  // degrees
};
std::span<const DayTime> dayTimes();
