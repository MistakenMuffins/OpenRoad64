// Turns the files of mods into animations of the game's people: those of the Animation Maker (assets/animation_file.hpp), which
// need the joints and sometimes an animation of the ROM, and .glb files.
//
//     const MadeAnimation made(file, assets);
//     bones = made.poseAt(0.5f);
//     const Animation animation = made.bake();   // for RR_animPose()
#pragma once

#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "assets/animation_file.hpp"
#include "assets/assets.hpp"
#include "pose.hpp"

class MadeAnimation {
public:
    // For somebody of this kind, who may be another one than it was made with. `assets` have to stay.
    MadeAnimation(const AnimationFile& file, const Assets& assets, FigureKind figure);
    MadeAnimation(const AnimationFile& file, const Assets& assets) : MadeAnimation(file, assets, file.figure) {}

    // As for RR_animPose(), in centimetres. The keys are passed smoothly: slower towards a turning point, and never beyond it.
    std::array<BonePose, RIDER_BONE_COUNT> poseAt(float seconds) const;
    // What the keys alone say then, in degrees and metres.
    Vec3f turnAt(std::size_t bone, float seconds) const;
    Vec3f moveAt(float seconds) const;
    // Whether it does anything with the bone. The others go on with what he does anyway.
    const std::vector<bool>& moves() const { return m_moves; }

    Animation bake() const;

private:
    using Values = std::array<float, 4>;
    // A curve through the values of one bone's keys.
    struct Curve {
        std::vector<float> times;
        std::vector<Values> values, slopes;
        Values at(float time) const;
    };
    Curve curveOf(std::vector<float> times, std::vector<Values> values) const;
    Quat rotationAt(std::size_t bone, float seconds) const;
    std::array<BonePose, RIDER_BONE_COUNT> originalAt(float seconds) const;

    float m_seconds;
    bool m_repeats;
    bool m_is_mirrored;
    const Animation* m_from = nullptr;
    Joints m_joints, m_joints_of_from{};
    std::array<Curve, RIDER_BONE_COUNT> m_turns;
    Curve m_move;
    std::vector<bool> m_moves;
};

// In degrees around x, y and z, as in the files.
Quat quatOfTurn(const Vec3f& degrees);
Vec3f turnOfQuat(const Quat& rotation);

// The movement in a mod's file, whose ending tells what it is. Nothing if something is wrong; `problem` then says what.
std::optional<Animation> readMovement(std::string_view path, std::string_view contents, const Assets& assets, FigureKind figure, std::string& problem);
