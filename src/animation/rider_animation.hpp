// Which pose riders, their weapons and the wheels of their bikes have. From the decomp's
// src/race/race_anim.c; the same poses bit for bit when it is called 30 times a second. The original
// smooths some movements by the frame; here they take the same time at any frame rate.
//
//     RiderPose pose;  // one for each rider, kept from frame to frame
//     poseRider(animations, look, seconds, bugs, pose);
//     rider.first_pose = addPoses(scene, rider_model, pose.bones);
//     if (const std::optional<WeaponPose> weapon = poseWeapon(animations, look)) { ... }
//
// `bugs` are the player's own: OriginalBugs of the scope LOOK_ONLY.
// Only for drawing: nothing in here may change a race.
#pragma once

#include <array>
#include <optional>

#include "game/original_bugs.hpp"
#include "pose.hpp"
#include "rider_look.hpp"

struct RiderPose {
    std::array<BonePose, RIDER_BONE_COUNT> bones;
    float lean = 0;       // follows RiderLook::wanted_lean
    float rest_time = 0;  // since he slid the last time, or since the crash
    std::optional<std::array<BonePose, RIDER_BONE_COUNT>> without_gesture = std::nullopt;  // what he does below that of a mod
};

// `seconds`: since the last call for this rider; 0 while the game is paused.
void poseRider(const AnimationSet& animations, const RiderLook& look, float seconds, const OriginalBugs& bugs, RiderPose& pose);

struct WeaponPose {
    ModelNumber model;
    std::array<BonePose, WEAPON_BONE_COUNT> bones;
};

// Nothing if no weapon is to be seen. It is drawn at the rider's own place and rotation.
std::optional<WeaponPose> poseWeapon(const AnimationSet& animations, const RiderLook& look);

// An attack with a weapon: what goes together. Several weapons share the animations; `model` is one.
struct ArmedAttack {
    AnimNumber rider, weapon;
    ModelNumber model;
};
// The one that has this animation, of the rider or of the weapon.
std::optional<ArmedAttack> findArmedAttack(AnimNumber animation);

struct WheelPose {
    float angle = 0;            // in radians
    float forward = 0, up = 0;  // from its place at rest, in metres
};
struct WheelPoses {
    WheelPose rear, front;
};

void turnWheels(const BikeLook& look, float seconds, const OriginalBugs& bugs, WheelPoses& wheels);

// Puts the bike's bones into the scene, as addPoses does. Returns Instance::first_pose.
std::uint32_t addWheelPoses(Scene& scene, const Model& bike, const WheelPoses& wheels, const OriginalBugs& bugs);
