#include "pose.hpp"

#include <algorithm>
#include <cmath>

#include "assets/joints.hpp"
#include "game/core/quat.hpp"
#include "game/core/vec.hpp"

namespace {

enum class Body { RIDER, WEAPON };

struct Place {
    float part;
    bool is_mirrored;
};

Place placeIn(float place, AnimEnd end) {
    const bool is_mirrored = place < 0;
    float part = is_mirrored ? -place : place;
    if (part > 1) {
        part = end == AnimEnd::STARTS_AGAIN ? part - std::trunc(part) : 1;
    }
    return {part, is_mirrored};
}

// The key before `time`, which is never the last one. The original's blending functions start to look
// where the last call for anyone's bone ended. That makes no difference but one: exactly at a key's
// time they may take the key as the end of one step or as the start of the next, which is the same
// place but for rounding.
template <typename Key>
std::size_t keyBefore(const std::vector<Key>& keys, float time) {
    if (keys.size() < 3) {
        return 0;
    }
    const auto after = std::ranges::lower_bound(keys.begin() + 1, keys.end() - 1, time, {}, &Key::time);  // a mod's animation may have thousands
    return static_cast<std::size_t>(after - keys.begin()) - 1;
}

Quat rotationAt(const std::vector<RotationKey>& keys, float part) {
    if (keys.empty()) {
        return {};
    }
    const float time = keys.back().time * part;
    const std::size_t before = keyBefore(keys, time);
    const RotationKey& a = keys[before];
    const RotationKey& b = keys[before + 1];
    return RR_quatSlerp((time - a.time) / (b.time - a.time), a.rotation, b.rotation);
}

// In centimetres.
Vec3f positionAt(const std::vector<PositionKey>& keys, float part) {
    if (keys.empty()) {
        return {};
    }
    const float time = keys.back().time * part;
    const std::size_t before = keyBefore(keys, time);
    const PositionKey& a = keys[before];
    const PositionKey& b = keys[before + 1];
    if (a.original_span == 0) {
        return {a.position.x * KEY_UNIT, a.position.y * KEY_UNIT, a.position.z * KEY_UNIT};
    }
    // ORIGINAL BUG: not the time between a and b. Among the animations in use only a pedestrian who
    // stands is moved by it, by 3 mm, so nobody can see it.
    const float t = (time - a.time) / a.original_span;
    const float a_weight = (1 - t) * KEY_UNIT;
    const float b_weight = t * KEY_UNIT;
    return {a_weight * a.position.x + b_weight * b.position.x, a_weight * a.position.y + b_weight * b.position.y,
            a_weight * a.position.z + b_weight * b.position.z};
}

// Calls use(bone, pose) for each bone with its pose in the animation.
template <typename Use>
void poseBones(const Animation& animation, float place, AnimEnd end, Body body, std::span<BonePose> bones, Use use) {
    const auto [part, is_mirrored] = placeIn(place, end);
    for (std::size_t i = 0; i < bones.size(); i++) {
        const bool changes_side = is_mirrored && body == Body::RIDER && i < OTHER_SIDE.size();
        const std::size_t number = changes_side ? static_cast<std::size_t>(OTHER_SIDE[i]) : i;
        if (number >= animation.tracks.size()) {
            continue;
        }
        const BoneTrack& track = animation.tracks[number];
        BonePose pose = {positionAt(track.positions, part), rotationAt(track.rotations, part)};
        if (is_mirrored) {
            pose.rotation.x = -pose.rotation.x;
            pose.rotation.z = -pose.rotation.z;
            pose.position.y = -pose.position.y;
        }
        use(bones[i], pose);
    }
}

void setPose(BonePose& bone, const BonePose& pose) { bone = pose; }

}  // namespace

void RR_animPose(const Animation& animation, float place, std::span<BonePose> bones, AnimEnd end) {
    poseBones(animation, place, end, Body::RIDER, bones, setPose);
}

void RR_animPoseBlend(const Animation& animation, float place, float weight, std::span<BonePose> bones) {
    weight = weight < 0 ? 0 : weight > 1 ? 1 : weight;
    poseBones(animation, place, AnimEnd::STAYS, Body::RIDER, bones, [weight](BonePose& bone, const BonePose& pose) {
        bone.rotation = RR_quatSlerp(weight, bone.rotation, pose.rotation);
        bone.position = RR_vec3Lerp(bone.position, pose.position, weight);
    });
}

void addGesture(const Animation& gesture, float time, GestureEnd end, std::span<BonePose> bones) {
    constexpr float FADE = 0.15f;  // seconds
    if (gesture.tracks.empty() || !(gesture.seconds > 0)) {
        return;
    }
    const float left = end != GestureEnd::STOPS ? FADE : gesture.seconds - time;
    const float weight = std::clamp(std::min(time, left) / FADE, 0.0f, 1.0f);
    const float now = end == GestureEnd::REPEATS ? std::fmod(time, gesture.seconds) : time;
    const float place = std::clamp(now / gesture.seconds, 0.0f, 1.0f);
    std::vector<BonePose> moved(bones.begin(), bones.end());
    RR_animPoseBlend(gesture, place, weight, moved);
    for (std::size_t i = 0; i < moved.size() && i < gesture.moves.size(); i++) {
        if (gesture.moves[i]) {
            // Both: the game's bones all turn around the body's middle, and their positions keep them at their joints.
            bones[i] = moved[i];
        }
    }
}

void RR_animPoseAdd(const Animation& animation, float place, std::span<BonePose> bones) {
    poseBones(animation, place, AnimEnd::STAYS, Body::RIDER, bones, [](BonePose& bone, const BonePose& pose) {
        bone.rotation = RR_quatMul(bone.rotation, pose.rotation);
        bone.position = RR_vec3Add(bone.position, pose.position);
    });
}

void RR_weaponAnimPose(const Animation& animation, float place, std::span<BonePose> bones) {
    poseBones(animation, place, AnimEnd::STAYS, Body::WEAPON, bones, setPose);
}

AnimationSet::AnimationSet(const ContentList<Animation>& animations, std::span<const GestureAnimations> gestures) : m_gestures(gestures) {
    for (const AssetName& asset : assetNames()) {
        if (asset.kind == AssetKind::ANIM) {
            if (const Animation* const animation = animations.find(baseId(asset.kind, asset.number))) {
                m_animations.emplace(asset.number, animation);
            }
        }
    }
}

namespace {
const Animation NOTHING;
}

const Animation& AnimationSet::gesture(int number, FigureKind figure) const {
    return number >= 0 && static_cast<std::size_t>(number) < m_gestures.size() ? m_gestures[static_cast<std::size_t>(number)][static_cast<std::size_t>(figure)] : NOTHING;
}

const Animation& AnimationSet::operator[](AnimNumber number) const {
    const auto found = m_animations.find(number);
    return found != m_animations.end() ? *found->second : NOTHING;
}

std::uint32_t addPoses(Scene& scene, const Model& model, std::span<const BonePose> bones) {
    constexpr float CENTIMETRES = 100;
    const auto first = static_cast<std::uint32_t>(scene.poses.size());
    for (const DetailLevel& level : model.levels) {
        for (std::size_t i = 0; i < level.bones.size(); i++) {
            if (i == 0 || i > bones.size()) {
                scene.poses.push_back({level.bones[i].position, level.bones[i].rotation});
            } else {
                const Vec3f& position = bones[i - 1].position;
                scene.poses.push_back({{position.x / CENTIMETRES, position.y / CENTIMETRES, position.z / CENTIMETRES}, bones[i - 1].rotation});
            }
        }
    }
    return first;
}

PlaceNow placeNow(const ModelPlace& place, const DetailLevel& level, std::span<const BonePose> poses, const Instance& instance) {
    Vec3f position = place.position;
    Quat rotation = place.rotation;
    for (int i = place.bone; i != Bone::NONE; i = level.bones[static_cast<std::size_t>(i)].parent) {
        const auto number = static_cast<std::size_t>(i);
        const BonePose bone = number < poses.size() ? poses[number] : BonePose{level.bones[number].position, level.bones[number].rotation};
        position = RR_vec3Add(RR_quatRotate(bone.rotation, position), bone.position);
        rotation = RR_quatMul(bone.rotation, rotation);
    }
    position = RR_quatRotate(instance.rotation, {position.x * instance.scale.x, position.y * instance.scale.y, position.z * instance.scale.z});
    return {{instance.position.x + position.x, instance.position.y + position.y, instance.position.z + position.z},
            RR_quatNormalize(RR_quatMul(instance.rotation, rotation))};
}
