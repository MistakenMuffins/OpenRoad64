// Where the lights of bikes, vehicles, street lamps and other things are. They are only looks, and the game itself never
// switches them on: that is up to mods, with Rider::has_lights, World::road_lights and World::signals. In the Object Editor
// of the main menu one puts them on a thing; its file in objects has them then.
#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <vector>

#include "core/text_id.hpp"
#include "game/core/vec.hpp"

enum class LightKind : std::uint8_t {
    HEAD,     // shines ahead
    TAIL,     // shines back, brighter while it brakes
    STREET,   // shines down from high up, orange
    LANTERN,  // shines down and around, a warm white
    GLOW,     // only a glow in the air, the same from all sides: it lights nothing
    // Signals. Each kind has a switch of its own, see Signals below.
    RED,  // of traffic lights
    AMBER,
    GREEN,
    CROSSING_LEFT,   // the two red ones of a railroad crossing
    CROSSING_RIGHT,
    WARNING,         // on barricades, amber
    ARROW,           // the arrows on trailers at side roads, amber
    BLINKER,  // as on the police: a glow that blinks by itself, day and night. No signal: nobody has to switch it
};
constexpr int LIGHT_KIND_COUNT = 13;
constexpr bool isSignal(LightKind kind) { return kind >= LightKind::RED && kind <= LightKind::ARROW; }

struct LightColor {
    std::uint8_t red = 0, green = 0, blue = 0;

    bool isUsual() const { return red == 0 && green == 0 && blue == 0; }  // that of the light's kind
    bool operator==(const LightColor&) const = default;
};

struct ObjectLight {
    LightKind kind = LightKind::HEAD;
    Vec3f position;  // in metres from where the model has its middle: x ahead, y to the left, z up
    float glow = 1;  // how large its glow is: 1 is usual for its kind, 0 none
    float turn = 0;  // degrees to the left: a head lamp then shines that way instead of ahead
    LightColor color = {};  // instead of that of its kind
    float halo = 1;  // how large its halo is, which is seen from far away: 1 is usual, 0 none
};
constexpr float LARGEST_HALO = 6;  // times the usual one
// For files and scripts that don't say it: what shall not glow has no halo either, and on bikes only what flashes or signals has one.
constexpr float usualHalo(LightKind kind, float glow, bool is_on_bike) { return glow > 0 && !(is_on_bike && (kind == LightKind::HEAD || kind == LightKind::TAIL)) ? 1.0f : 0.0f; }
constexpr float LARGEST_GLOW = 20;  // times the usual one
constexpr std::size_t MOST_OBJECT_LIGHTS = 32;  // on one thing: the ambulance has 16 by itself

// By the bike's kind, "base:bike_dumoto_500", or for everything else by its model, "base:model_car_taxi". A thing that isn't in
// here has its usual lights, one with an empty list has none.
using ObjectLights = std::map<TextId, std::vector<ObjectLight>>;

// Which signals are on. The game has no clock for them: a mod switches each of them on and off. By the numbers of things in
// RoadThings, and one that isn't in here follows the switches for all.
struct Signals {
    struct OfThing {
        std::uint32_t thing = 0;
        std::uint16_t on = 0;
    };
    std::uint16_t on = 0;  // a bit for each LightKind
    std::vector<OfThing> of_things;  // by their numbers

    std::uint16_t onAt(std::uint32_t thing) const;
    void setAll(LightKind kind, bool is_on);  // those that were switched by themselves too
    void setAt(std::uint32_t thing, LightKind kind, bool is_on);
};
constexpr std::uint16_t signalBit(LightKind kind) { return static_cast<std::uint16_t>(1u << static_cast<unsigned>(kind)); }
