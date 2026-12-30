// Where the lights of bikes, vehicles, street lamps and other things are. They are only looks. The lamps
// shine by themselves when it is dark. Mods can switch them off, with World::road_lights and a LightRules for each single thing, and
// so can the players for their own bikes with RideButton::LIGHTS. Signals are off unless a mod wants them, see World::signals. In the Object Editor of the main menu one puts them on a thing; its file in
// objects has them then.
#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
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
    BLINKER,  // as on the police: a glow that blinks by itself, day and night. No signal: it is on until a mod switches it off
    SPOT,     // shines the way that ObjectLight::way says
};
constexpr int LIGHT_KIND_COUNT = 14;
constexpr bool isSignal(LightKind kind) { return kind >= LightKind::RED && kind <= LightKind::ARROW; }

struct LightColor {
    std::uint8_t red = 0, green = 0, blue = 0;

    bool isUsual() const { return red == 0 && green == 0 && blue == 0; }  // that of the light's kind
    bool operator==(const LightColor&) const = default;
};

constexpr float MOST_SPOT_REACH = 100, MOST_SPOT_ANGLE = 80;  // metres, degrees
constexpr float LEAST_BLINK = 0.1f, MOST_BLINK = 60;           // seconds

struct ObjectLight {
    LightKind kind = LightKind::HEAD;
    Vec3f position;  // in metres from where the model has its middle: x ahead, y to the left, z up
    float glow = 1;  // how large its glow is: 1 is usual for its kind, 0 none
    float turn = 0;  // degrees to the left: a head lamp then shines that way instead of ahead
    LightColor color = {};  // instead of that of its kind
    float halo = 1;  // how large its halo is, which is seen from far away: 1 is usual, 0 none
    // Only those of mods have more than that. 0: as usual.
    Vec3f way = {0, 0, -1};  // of a SPOT, in the model; length 1
    float reach = 0;         // of a SPOT, in metres
    float angle = 0;         // of a SPOT, from the middle to its edge, in degrees
    float blink_seconds = 1; // of a BLINKER: once on and off
    float intensity = 1;     // how bright its light is, and its beam: 1 is usual for its kind, 0 none
    std::int32_t bone = 0;   // of the model: the light moves with it
};
// Its own colour, or else that of its kind.
LightColor colorOf(const ObjectLight& light);
// The way that it shines, in the model; length 1. That of a GLOW and of a BLINKER is down, but they shine to all sides.
Vec3f directionOf(const ObjectLight& light);
Vec3f turnLeft(const Vec3f& vector, float degrees);
constexpr float USUAL_SPOT_REACH = 25, USUAL_SPOT_ANGLE = 25;
constexpr float LARGEST_HALO = 6;  // times the usual one
// For files and scripts that don't say it: what shall not glow has no halo either, and on bikes only what flashes or signals has one.
constexpr float usualHalo(LightKind kind, float glow, bool is_on_bike) { return glow > 0 && !(is_on_bike && (kind == LightKind::HEAD || kind == LightKind::TAIL)) ? 1.0f : 0.0f; }
constexpr float LARGEST_GLOW = 20;  // times the usual one
constexpr float MOST_INTENSITY = 20;  // the same
constexpr std::size_t MOST_OBJECT_LIGHTS = 32;  // on one thing: the ambulance has 16 by itself

// By the bike's kind, "base:bike_dumoto_500", or for everything else by its model, "base:model_car_taxi". A thing that isn't in
// here has its usual lights, one with an empty list has none.
using ObjectLights = std::map<TextId, std::vector<ObjectLight>>;

// Several kinds at once, a bit for each.
using LightKinds = std::uint16_t;
constexpr LightKinds lightBit(LightKind kind) { return static_cast<LightKinds>(1u << static_cast<unsigned>(kind)); }
constexpr LightKinds ALL_LAMPS = (lightBit(LightKind::RED) - 1) | lightBit(LightKind::SPOT);  // but for signals and blinkers
constexpr LightKinds ALL_SIGNALS = (lightBit(LightKind::ARROW) << 1) - lightBit(LightKind::RED);
constexpr LightKinds ALL_LIGHTS = (1u << LIGHT_KIND_COUNT) - 1;

// What a single bike, vehicle or other thing has been told for itself. It counts before the switches for all, which decide about all
// other kinds of its lights.
struct LightRules {
    LightKinds has_rule = 0;
    LightKinds on = 0;  // of those

    void set(LightKinds kinds, std::optional<bool> is_on);  // nothing: as the switches for all again
    constexpr LightKinds lit(LightKinds by_switches) const { return static_cast<LightKinds>((by_switches & ~has_rule) | on); }
    bool operator==(const LightRules&) const = default;
};

// Which signals are on. The game has no clock for them: a mod switches each of them on and off.
struct Signals {
    struct OfThing {
        std::uint32_t thing = 0;
        LightRules rules;
        bool operator==(const OfThing&) const = default;
    };
    LightKinds on = 0;
    // What stands beside the roads and has rules of its own, for its other lamps too. By the numbers in RoadThings.
    std::vector<OfThing> of_things;

    LightRules rulesOf(std::uint32_t thing) const;
    void setAll(LightKind kind, bool is_on);  // those that were switched by themselves too
    void setAt(std::uint32_t thing, LightKinds kinds, std::optional<bool> is_on);
    void setRules(std::uint32_t thing, const LightRules& rules);
    bool operator==(const Signals&) const = default;
};
// What the switches for all say: `has_lamps` is that for the lamps of such things. Blinkers have none: they are on.
constexpr LightKinds switchedOn(bool has_lamps, LightKinds signals) { return static_cast<LightKinds>((has_lamps ? ALL_LAMPS : 0) | signals | lightBit(LightKind::BLINKER)); }
