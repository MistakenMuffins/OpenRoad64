// Movements that mods add for riders and people on foot: a raised fist, a look back. They are only seen, and change nothing about
// how somebody rides, fights or walks; still all players see the same ones, so they are part of the World.
//
// Animations can be in groups, of which the game or a mod picks one by chance. In the game's own groups the original's ones are
// members too. As long as no mod has added any, the race asks for no random number more than the original.
#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string_view>
#include <vector>

#include "core/text_id.hpp"
#include "game/core/random.hpp"

constexpr std::string_view RIDER_TAUNTS = "base:rider_taunts";      // instead of one of the four when he shakes his weapon
constexpr std::string_view RIDER_FINISHES = "base:rider_finishes";  // when he has won or is the last one, instead of one of two

// What comes after the last moment of one, unless a script stops it or he has something else to do.
enum class GestureEnd : std::uint8_t {
    STOPS,    // he goes on as usual
    STAYS,    // as he is then
    REPEATS,  // it begins again
};
constexpr int GESTURE_END_COUNT = 3;

struct GestureKind {
    TextId animation;  // "my_mod:anim_fist_pump"
    TextId on_cruiser;  // another one for those bikes. Names nothing: the same
    float seconds = 1;
    GestureEnd end = GestureEnd::STOPS;  // both do the same
};

struct GestureMember {
    TextId gesture;
    float weight = 1;  // how often it comes; each of the original's has 1
    float min_speed = 0, max_speed = 10000;  // metres a second
    bool on_sport = true, on_cruiser = true;  // the bikes that it is for
};

struct Gestures {
    ContentList<GestureKind> kinds;
    std::map<TextId, std::vector<GestureMember>> groups;
};

enum class GestureUse : std::uint8_t {
    PLAIN,
    TAUNT,   // he shakes his weapon meanwhile, which isn't seen
    FINISH,  // he stays as he is at its end
};
constexpr int GESTURE_USE_COUNT = 3;

struct Gesture {
    TextId kind;  // names nothing: he makes none
    std::uint32_t start_step = 0;
    GestureUse use = GestureUse::PLAIN;
};

struct Person;
struct Rider;
struct World;

float gestureSeconds(const World& world, const Gesture& gesture);  // since it began
void startGesture(const World& world, Rider& rider, const TextId& kind, GestureUse use = GestureUse::PLAIN);
void startGesture(const World& world, Person& person, const TextId& kind);
// One of the group that fits how he rides. Nothing if there is none, or if it is the turn of one of the original's, of which
// there are `originals`.
std::optional<TextId> pickGesture(const World& world, const Rider& rider, Random& random, const TextId& group, int originals = 0);
// The same, and he makes it.
bool startFromGroup(const World& world, Rider& rider, Random& random, std::string_view group, int originals, GestureUse use);
// Ends those that are over, and those of whoever has something else to do or has fallen.
void stepGestures(World& world);
