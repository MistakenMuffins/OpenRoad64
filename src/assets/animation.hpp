// Animations: how the bones of a rider, a pedestrian or a weapon move, as keys at certain times.
// src/animation/pose.hpp works out what is between them.
#pragma once

#include <cstdint>
#include <vector>

#include "model.hpp"
#include "rom_data.hpp"

struct RotationKey {
    Quat rotation;  // its length is only nearly 1
    float time = 0;
};

struct PositionKey {
    // Bone::position in metres is this times KEY_UNIT / 100. It stays as it was stored,
    // because only the original's own order of steps rounds as the original does.
    Vec3f position;
    float time = 0;
    // Up to the next key, as the original has it, which isn't always right. See pose.cpp.
    float original_span = 0;
};
// Of a number in the file: 1/127, but cut off after nine digits, as in the original. For positions it
// is in centimetres.
constexpr float KEY_UNIT = 0.007874015f;

// Each list is empty or has at least two keys. Their times rise and start at 0.
struct BoneTrack {
    std::vector<RotationKey> rotations;  // none: the bone isn't turned
    std::vector<PositionKey> positions;  // none: it is where its parent is
};

struct Animation {
    std::vector<BoneTrack> tracks;  // of a model's second bone, its third and so on; the first is the whole model
    float length = 0;               // the last key's time; 256 are about a second (a guess: 17 between most keys)
    // Only of a mod's: how long it takes, and which bones it moves. Those that keep still in it can go on with what they do.
    float seconds = 0;
    std::vector<bool> moves = {};
};

constexpr int RIDER_BONE_COUNT = 11;  // riders and pedestrians, without the first bone
constexpr int WEAPON_BONE_COUNT = 4;  // at most

// The animation in `file`. Bones after `max_bones` are left out. Throws DamagedData.
Animation convertAnimation(RomBytes file, int max_bones);
