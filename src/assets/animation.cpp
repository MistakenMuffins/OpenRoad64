#include "animation.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <optional>

namespace {

// See AnimObj in the decomp's bundle.c and AnimCursor in anim.h.
enum ThingType : std::uint32_t {
    THING_BONE = 0x19,
    THING_ANIMATION = 0x1A,
};
constexpr std::int64_t ANIMATION_BONES = 0x10;
constexpr std::int64_t BONE_KEYS = 0x20;
constexpr std::int64_t KEY_SIZE = 8;

// A bone's keys as they are stored: first the rotations, then the positions, all of the same size.
struct StoredBone {
    int rotation_count = 0;
    int position_count = 0;
    std::vector<float> times;  // as the original reads them where it takes all keys for rotations

    float span(std::size_t key) const { return times[key + 1] - times[key]; }
};

template <typename Key>
void checkTimes(const std::vector<Key>& keys) {
    if (keys.empty()) {
        return;
    }
    const auto is_wrong = [](const Key& a, const Key& b) { return a.time >= b.time; };
    if (keys.size() == 1 || keys.front().time != 0 || std::ranges::adjacent_find(keys, is_wrong) != keys.end()) {
        throw DamagedData("the times of an animation's keys are out of order");
    }
}

RotationKey readRotationKey(RomReader& reader) {
    RotationKey key;
    key.rotation.x = static_cast<float>(reader.s8()) * KEY_UNIT;
    key.rotation.y = static_cast<float>(reader.s8()) * KEY_UNIT;
    key.rotation.z = static_cast<float>(reader.s8()) * KEY_UNIT;
    key.rotation.w = static_cast<float>(reader.s8()) * KEY_UNIT;
    key.time = reader.s16();
    reader.skip(2);
    const Quat& q = key.rotation;
    if (std::abs(std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w) - 1) > 0.05f) {
        throw DamagedData("an animation turns a bone by what is no rotation");
    }
    return key;
}

PositionKey readPositionKey(RomReader& reader) {
    PositionKey key;
    key.position.x = reader.s16();
    key.position.y = reader.s16();
    key.position.z = reader.s16();
    key.time = reader.s16();
    return key;
}

}  // namespace

Animation convertAnimation(RomBytes file, int max_bones) {
    if (RomReader(file).u32() != THING_ANIMATION) {
        throw DamagedData("an animation doesn't start as one");
    }
    Animation animation;
    std::optional<StoredBone> with_rotations;  // the last bone that has any
    std::int64_t offset = ANIMATION_BONES;
    // Their number isn't stored: something else than a bone ends them.
    while (static_cast<int>(animation.tracks.size()) < max_bones && romPart(file, offset).size() >= 4 && RomReader(file, offset).u32() == THING_BONE) {
        StoredBone bone;
        RomReader counts(file, offset + 0xE);
        bone.rotation_count = counts.s8();
        bone.position_count = counts.s8();
        if (bone.rotation_count < 0 || bone.position_count < 0) {
            throw DamagedData("a bone with fewer than no keys");
        }
        BoneTrack track;
        RomReader keys(file, offset + BONE_KEYS);
        for (int i = 0; i < bone.rotation_count; i++) {
            track.rotations.push_back(readRotationKey(keys));
            bone.times.push_back(track.rotations.back().time);
            animation.length = std::max(animation.length, bone.times.back());
        }
        for (int i = 0; i < bone.position_count; i++) {
            track.positions.push_back(readPositionKey(keys));
            bone.times.push_back(track.positions.back().position.z);  // that is where a rotation has its time
            animation.length = std::max(animation.length, track.positions.back().time);
        }
        checkTimes(track.rotations);
        checkTimes(track.positions);
        if (bone.rotation_count > 0) {
            with_rotations = bone;
        }
        for (std::size_t i = 0; i + 1 < track.positions.size(); i++) {
            // The original takes the time between the *rotation* keys with these numbers. If there are
            // too few, what is stored behind them counts as more: the position keys.
            const bool has_original = with_rotations && i + 1 < with_rotations->times.size();
            track.positions[i].original_span = has_original ? with_rotations->span(i) : track.positions[i + 1].time - track.positions[i].time;
        }
        animation.tracks.push_back(std::move(track));
        offset += BONE_KEYS + (bone.rotation_count + bone.position_count) * KEY_SIZE;
    }
    if (animation.tracks.empty()) {
        throw DamagedData("an animation without bones");
    }
    return animation;
}
