// The weather as it is seen, out of World::sky: what falls, the clouds, the lightning, and how much light is left.
//
//     WeatherShow show;
//     show.begin(world.sky);                               // a race
//     show.update(world.sky, race_seconds, seconds);       // for each picture
//     show.addTo(scene);                                   // after the scene has got its time of day
//
// Everybody sees the same lightning at the same time without a word about it over the network: it follows from the race's time.
#pragma once

#include <cstdint>
#include <optional>

#include "fog_clouds.hpp"
#include "game/world.hpp"
#include "render/scene.hpp"

struct Strike {
    std::uint32_t number = 0;  // since the race began, with gaps
    float age = 0;             // seconds
    float metres = 0;          // how far away
    float heading = 0;         // in radians from x to y
};
// The last one, if it still is to be seen. `often`: Weather::lightning.
std::optional<Strike> strikeAt(double race_seconds, float often);

class WeatherShow {
public:
    void begin(const Sky& sky);
    // A change of the weather takes some seconds.
    void update(const Sky& sky, double race_seconds, float seconds);
    void addTo(Scene& scene) const;
    FogCloudLook fogClouds(const Scene& scene) const;  // after addTo()

private:
    Weather m_shown;
    std::optional<Strike> m_strike;
    Vec3f m_rain_speed, m_snow_speed;
    Vec3f m_rain_moved, m_snow_moved;
    Vec2f m_clouds_moved;
};
