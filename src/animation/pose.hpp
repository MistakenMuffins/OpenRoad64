// Poses models with animations. From the decomp's src/gfx/anim.c, bit for bit the same.
//
//     std::array<BonePose, RIDER_BONE_COUNT> bones;
//     RR_animPose(animations[ANIM_RIDER_SPORT_LEAN], 0.5f, bones);         // half way through it
//     RR_animPoseBlend(animations[ANIM_RIDER_SPORT_SLOW], 1, 0.3f, bones);  // and a little of another one
//     instance.first_pose = addPoses(scene, model, bones);
//
// `place` is the place in the animation: 0 at its start, 1 at its end. Below 0 it counts the same but
// the pose is mirrored, left and right swapped: from -0.0 to -1. Beyond 1 it stays at the end.
//
// The bones are those after the model's first one, which is the whole model. Their positions are in
// centimetres here, as in the original, and become metres in addPoses().
#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <unordered_map>

#include "assets/animation.hpp"
#include "assets/asset_names.hpp"
#include "assets/joints.hpp"
#include "assets/model_places.hpp"
#include "core/text_id.hpp"
#include "game/gestures.hpp"
#include "game/physics/tuning.hpp"
#include "render/scene.hpp"

enum class AnimEnd { STAYS, STARTS_AGAIN };

// Bones that the animation doesn't have keep their pose. For pedestrians the original has another
// function, RR_animPoseScaled, only because their far model has another scale; here all are in metres.
void RR_animPose(const Animation& animation, float place, std::span<BonePose> bones, AnimEnd end = AnimEnd::STAYS);

// Moves the pose towards the animation: with weight 0 it stays, with 1 it is the animation's.
void RR_animPoseBlend(const Animation& animation, float place, float weight, std::span<BonePose> bones);

// A mod's animation over what they do anyway, with a soft beginning and end. `time`: since it began, however often it has repeated.
void addGesture(const Animation& gesture, float time, GestureEnd end, std::span<BonePose> bones);

// Adds the animation to the pose.
void RR_animPoseAdd(const Animation& animation, float place, std::span<BonePose> bones);

// For what a rider holds. Mirrored, its bones don't change places as those of riders do.
void RR_weaponAnimPose(const Animation& animation, float place, std::span<BonePose> bones);

// One that a mod has added, by FigureKind.
using GestureAnimations = std::array<Animation, FIGURE_KIND_COUNT>;

// The original's animations by number, without searching for each.
class AnimationSet {
public:
    // Keeps pointers into the list, which has to stay as it is.
    explicit AnimationSet(const ContentList<Animation>& animations, std::span<const GestureAnimations> gestures = {});

    // An empty one if it isn't there; posing with that changes nothing.
    const Animation& operator[](AnimNumber number) const;
    // By their numbers in Content::gestures.
    const Animation& gesture(int number, FigureKind figure) const;

private:
    std::unordered_map<int, const Animation*> m_animations;
    std::span<const GestureAnimations> m_gestures;
};

// Puts the bones into the scene for all levels of detail of the model. Returns Instance::first_pose.
// Bones the model has beyond these stay at rest.
std::uint32_t addPoses(Scene& scene, const Model& model, std::span<const BonePose> bones);

// Where a place of a model is in the world, and which way it is turned. `poses`: the bones of `level`, the model's best one,
// as addPoses() has put them into the scene; none: at rest.
struct PlaceNow {
    Vec3d position;
    Quat rotation;
};
PlaceNow placeNow(const ModelPlace& place, const DetailLevel& level, std::span<const BonePose> poses, const Instance& instance);
