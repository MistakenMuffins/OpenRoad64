// The movements that the Animation Maker writes: anims/anim_fist.json in a mod. A person can read and write them too.
//
//     {
//         "for": "sport",                             who it was made with: "sport", "cruiser" or "foot"
//         "seconds": 1.2,
//         "end": "stops",                             or "stays" or "repeats"
//         "from": "base:anim_rider_sport_taunt",      an animation of the game that it changes; without it he sits still
//         "mirrored": true,                           that one, with left and right swapped
//         "keys": [
//             { "at": 0, "bones": { "head": [0, 0, 0] } },
//             { "at": 0.5, "move": [0, 0, 0.05], "bones": { "head": [0, 10, 30], "torso": [0, 0, 5] } }
//         ]
//     }
//
// A bone turns around its joint, with all that hangs on it, by degrees around the x, y and z of the figure at rest: x is ahead,
// y left and z up. With "from" that comes on top of what the animation does. "move" shifts the whole body, in metres. Bones that
// no key names go on with what he does anyway. Nothing of the game's own data is in it, only the animation's name.
//
// made_animation.hpp makes an Animation of it. Mods can come from strangers, so every number is checked.
#pragma once

#include <array>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "game/gestures.hpp"
#include "joints.hpp"

struct AnimationFile {
    static constexpr float SHORTEST = 0.1f, LONGEST = 60;  // seconds
    static constexpr float FARTHEST = 2;                   // metres
    static constexpr float MOST_DEGREES = 360;
    static constexpr std::size_t MOST_KEYS = 1000, MOST_BYTES = 1024 * 1024;

    struct Key {
        float at = 0;  // seconds
        std::optional<Vec3f> move = std::nullopt;
        std::array<std::optional<Vec3f>, RIDER_BONE_COUNT> turns = {};  // in degrees

        bool isEmpty() const;
    };

    FigureKind figure = FigureKind::SPORT;
    float seconds = 1;
    GestureEnd end = GestureEnd::STOPS;
    TextId from = {};  // names nothing: he sits as he does when he rides straight on
    bool is_mirrored = false;
    std::vector<Key> keys = {};  // each later than the one before
};

// Nothing if something is wrong; `problem` then says what.
std::optional<AnimationFile> readAnimationFile(std::string_view text, std::string& problem);
std::string writeAnimationFile(const AnimationFile& animation);

constexpr std::string_view ANIMATION_FILE_ENDING = ".json";
bool isMovementFile(std::string_view path);  // one of these, or a .glb

// Whether a mod's file, of either kind, is any good, how long its movement takes and what comes then. For that nobody needs the ROM.
struct MovementLength {
    float seconds = 0;
    GestureEnd end = GestureEnd::STOPS;
};
std::optional<MovementLength> checkMovement(std::string_view path, std::string_view contents, std::string& problem);
