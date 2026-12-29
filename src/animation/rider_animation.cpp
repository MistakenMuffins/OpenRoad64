#include "rider_animation.hpp"

#include <algorithm>
#include <cmath>

#include "game/core/quat.hpp"

namespace {

constexpr float SLOW_SPEED = 10;       // below it a foot comes down
constexpr float STOPPED_SPEED = 1.5f;  // and is on the ground

struct RiderAnims {
    AnimNumber lean, slow, brake, wheelie, airborne, pitch;
    AnimNumber slides[2];
    AnimNumber blinded, stunned;
    AnimNumber falls[4];  // by FallPose; AT_REST has the second one
    AnimNumber finishes[6];
    AnimNumber start;
};

constexpr RiderAnims RIDER_ANIMS[] = {
    {ANIM_RIDER_SPORT_LEAN, ANIM_RIDER_SPORT_SLOW, ANIM_RIDER_SPORT_BRAKE, ANIM_RIDER_SPORT_WHEELIE, ANIM_RIDER_SPORT_AIRBORNE,
     ANIM_RIDER_SPORT_PITCH, {ANIM_RIDER_SPORT_SLIDE, ANIM_RIDER_SPORT_SLIDE_2}, ANIM_RIDER_SPORT_BLINDED, ANIM_RIDER_SPORT_STUNNED,
     {ANIM_RIDER_SPORT_FALL, ANIM_RIDER_SPORT_FALL_SLIDE, ANIM_RIDER_SPORT_FALL_SLIDE_2, ANIM_RIDER_SPORT_FALL_SLIDE_3},
     {ANIM_RIDER_SPORT_FINISH_0, ANIM_RIDER_SPORT_FINISH_1, ANIM_RIDER_SPORT_FINISH_2, ANIM_RIDER_SPORT_FINISH_3,
      ANIM_RIDER_SPORT_FINISH_4, ANIM_RIDER_SPORT_FINISH_5},
     ANIM_RIDER_SPORT_SLOW},  // the original has no kick start for them and puts a foot down
    {ANIM_RIDER_CRUISER_LEAN, ANIM_RIDER_CRUISER_SLOW, ANIM_RIDER_CRUISER_BRAKE, ANIM_RIDER_CRUISER_WHEELIE,
     ANIM_RIDER_CRUISER_AIRBORNE, ANIM_RIDER_CRUISER_PITCH, {ANIM_RIDER_CRUISER_SLIDE, ANIM_RIDER_CRUISER_SLIDE_2},
     ANIM_RIDER_CRUISER_BLINDED, ANIM_RIDER_CRUISER_STUNNED,
     {ANIM_RIDER_CRUISER_FALL, ANIM_RIDER_CRUISER_FALL_SLIDE, ANIM_RIDER_CRUISER_FALL_SLIDE_2, ANIM_RIDER_CRUISER_FALL_SLIDE_3},
     {ANIM_RIDER_CRUISER_FINISH_0, ANIM_RIDER_CRUISER_FINISH_1, ANIM_RIDER_CRUISER_FINISH_2, ANIM_RIDER_CRUISER_FINISH_3,
      ANIM_RIDER_CRUISER_FINISH_4, ANIM_RIDER_CRUISER_FINISH_5},
     ANIM_RIDER_CRUISER_START},
};

constexpr auto NO_WEAPON_ANIM = static_cast<AnimNumber>(-1);

struct AttackAnims {
    AnimNumber rider[2];  // by SeatKind
    AnimNumber weapon[2] = {NO_WEAPON_ANIM, NO_WEAPON_ANIM};
};

// By AttackMove.
constexpr AttackAnims ATTACK_ANIMS[ATTACK_MOVE_COUNT] = {
    {{ANIM_RIDER_SPORT_LEAN, ANIM_RIDER_SPORT_LEAN}},
    {{ANIM_RIDER_SPORT_PUNCH_TAP, ANIM_RIDER_CRUISER_PUNCH_TAP}},
    {{ANIM_RIDER_SPORT_BACKHAND_TAP, ANIM_RIDER_CRUISER_BACKHAND_TAP}},
    {{ANIM_RIDER_SPORT_PUNCH, ANIM_RIDER_CRUISER_PUNCH}},
    {{ANIM_RIDER_SPORT_BACKHAND, ANIM_RIDER_CRUISER_BACKHAND}},
    {{ANIM_RIDER_SPORT_KICK_TAP, ANIM_RIDER_CRUISER_KICK_TAP}},
    {{ANIM_RIDER_SPORT_KICK, ANIM_RIDER_CRUISER_KICK}},
    {{ANIM_RIDER_SPORT_WEAPON, ANIM_RIDER_CRUISER_WEAPON}, {ANIM_WEAPON_SPORT_WEAPON, ANIM_WEAPON_CRUISER_WEAPON}},
    {{ANIM_RIDER_SPORT_WEAPON_BACK, ANIM_RIDER_CRUISER_WEAPON_BACK}, {ANIM_WEAPON_SPORT_WEAPON_BACK, ANIM_WEAPON_CRUISER_WEAPON_BACK}},
    {{ANIM_RIDER_SPORT_WHEEL_JAM, ANIM_RIDER_CRUISER_WHEEL_JAM}, {ANIM_WEAPON_SPORT_WHEEL_JAM, ANIM_WEAPON_CRUISER_WHEEL_JAM}},
    {{ANIM_RIDER_SPORT_CHAIN, ANIM_RIDER_CRUISER_CHAIN}, {ANIM_WEAPON_SPORT_CHAIN, ANIM_WEAPON_CRUISER_CHAIN}},
    {{ANIM_RIDER_SPORT_CHAIN, ANIM_RIDER_CRUISER_CHAIN}, {ANIM_WEAPON_SPORT_CHAIN, ANIM_WEAPON_CRUISER_CHAIN}},
    {{ANIM_RIDER_SPORT_CHAIN, ANIM_RIDER_CRUISER_CHAIN}, {ANIM_WEAPON_SPORT_CHAIN, ANIM_WEAPON_CRUISER_CHAIN}},
    {{ANIM_RIDER_SPORT_CHAIN, ANIM_RIDER_CRUISER_CHAIN}, {ANIM_WEAPON_SPORT_CHAIN, ANIM_WEAPON_CRUISER_CHAIN}},
    {{ANIM_RIDER_SPORT_TAUNT, ANIM_RIDER_CRUISER_TAUNT}, {ANIM_WEAPON_SPORT_TAUNT, ANIM_WEAPON_CRUISER_TAUNT}},
    {{ANIM_RIDER_SPORT_TAUNT_2, ANIM_RIDER_CRUISER_TAUNT_2}, {ANIM_WEAPON_SPORT_TAUNT_2, ANIM_WEAPON_CRUISER_TAUNT_2}},
    {{ANIM_RIDER_SPORT_TAUNT_3, ANIM_RIDER_CRUISER_TAUNT_3}, {ANIM_WEAPON_SPORT_TAUNT_3, ANIM_WEAPON_CRUISER_TAUNT_3}},
    {{ANIM_RIDER_SPORT_TAUNT_4, ANIM_RIDER_CRUISER_TAUNT_4}, {ANIM_WEAPON_SPORT_TAUNT_4, ANIM_WEAPON_CRUISER_TAUNT_4}},
    {{ANIM_RIDER_SPORT_PROD, ANIM_RIDER_CRUISER_PROD}, {ANIM_WEAPON_SPORT_PROD, ANIM_WEAPON_CRUISER_PROD}},
    {{ANIM_RIDER_SPORT_PROD_BACK, ANIM_RIDER_CRUISER_PROD_BACK}, {ANIM_WEAPON_SPORT_PROD_BACK, ANIM_WEAPON_CRUISER_PROD_BACK}},
    {{ANIM_RIDER_SPORT_PROD, ANIM_RIDER_CRUISER_PROD}, {ANIM_WEAPON_SPORT_PROD, ANIM_WEAPON_CRUISER_PROD}},
    {{ANIM_RIDER_SPORT_PROD_BACK, ANIM_RIDER_CRUISER_PROD_BACK}, {ANIM_WEAPON_SPORT_PROD_BACK, ANIM_WEAPON_CRUISER_PROD_BACK}},
    {{ANIM_RIDER_SPORT_PROD, ANIM_RIDER_CRUISER_PROD}, {ANIM_WEAPON_SPORT_PROD, ANIM_WEAPON_CRUISER_PROD}},
    {{ANIM_RIDER_SPORT_PROD_BACK, ANIM_RIDER_CRUISER_PROD_BACK}, {ANIM_WEAPON_SPORT_PROD_BACK, ANIM_WEAPON_CRUISER_PROD_BACK}},
};

constexpr int NO_MODEL = -1;

// By Weapon.
constexpr int WEAPON_MODELS[WEAPON_COUNT] = {
    NO_MODEL, NO_MODEL, MODEL_WEAPON_SPIKED_CLUB, MODEL_WEAPON_LEAD_PIPE, MODEL_WEAPON_BASEBALL_BAT, MODEL_WEAPON_BATON,
    MODEL_WEAPON_HAMMER, MODEL_WEAPON_POOL_CUE, MODEL_WEAPON_PIPE_WRENCH, MODEL_WEAPON_BANANA, MODEL_WEAPON_CATTLE_PROD,
    MODEL_WEAPON_TAZER, MODEL_WEAPON_MACE_SPRAY, MODEL_WEAPON_NUNCHAKU, MODEL_WEAPON_CHAIN,
};

// The original moves things by a share of the way in each frame, with mostly 30 frames a second. How
// much of the old value is left after `seconds` of that.
double keptAfter(double kept_in_frame, float seconds) {
    constexpr float ORIGINAL_FRAMES = 30;
    return std::pow(kept_in_frame, seconds * ORIGINAL_FRAMES);
}

// How far he has his foot down, at less than SLOW_SPEED.
struct FootDown {
    float place = 1, weight = 1;
    explicit FootDown(float speed) {
        if (speed > STOPPED_SPEED) {
            place = 1 - speed * 0.1f;
            weight = 1 - speed * 0.05f;
        }
    }
};

void poseTumbling(const AnimationSet& animations, const RiderAnims& anims, const RiderLook& look, float seconds, RiderPose& pose) {
    pose.rest_time += seconds;
    pose.lean = 0;  // for when he is put back on his bike
    switch (look.fall_pose) {
        case FallPose::FLYING: RR_animPose(animations[anims.falls[0]], look.crash_time, pose.bones, AnimEnd::STARTS_AGAIN); break;
        case FallPose::AT_REST: RR_animPose(animations[anims.falls[1]], pose.rest_time * 1.33f, pose.bones); break;
        default:
            RR_animPose(animations[anims.falls[static_cast<int>(look.fall_pose)]], 0, pose.bones);
            pose.rest_time = 0;
    }
}

void poseRiding(const AnimationSet& animations, const RiderAnims& anims, const RiderLook& look, float seconds, const OriginalBugs& bugs,
                RiderPose& pose) {
    const double kept = keptAfter(0.6, seconds);
    pose.lean = pose.lean * static_cast<float>(kept) + look.wanted_lean * static_cast<float>(1 - kept);
    const float lean = -pose.lean * 1.193f;
    RR_animPose(animations[anims.lean], lean, pose.bones);
    RR_animPoseBlend(animations[anims.pitch], look.stick_pitch, (1 - std::abs(lean)) * look.stick_pitch * 0.5f, pose.bones);
    if (look.airborne_time > 0) {
        RR_animPoseBlend(animations[anims.airborne], look.airborne_time * 2, look.airborne_time, pose.bones);
    } else if (look.wheelie_time > 0) {
        // ORIGINAL BUG: takes the time in the air as the weight, which is 0 here, so the pose never shows.
        const float weight = bugs.has(OriginalBug::WHEELIE_POSE_MISSING) ? look.airborne_time : look.wheelie_time;
        RR_animPoseBlend(animations[anims.wheelie], look.wheelie_time * 2, weight, pose.bones);
    } else if (look.speed < SLOW_SPEED) {
        const FootDown foot(look.speed);
        RR_animPoseBlend(animations[anims.slow], foot.place, foot.weight, pose.bones);
    } else if (look.brake_time > 0) {
        RR_animPoseAdd(animations[anims.brake], look.brake_time * 0.5f, pose.bones);
    }
}

void poseAfterFinish(const AnimationSet& animations, const RiderAnims& anims, const RiderLook& look, float seconds, RiderPose& pose) {
    constexpr int SLOWER_POSES = 4;  // the first four
    if (look.finish_pose >= 0 && look.finish_pose < static_cast<int>(std::size(anims.finishes))) {
        const float pace = look.finish_pose < SLOWER_POSES ? 0.75f : 1;
        RR_animPose(animations[anims.finishes[look.finish_pose]], look.finish_time * pace, pose.bones);
    } else if (look.speed < SLOW_SPEED) {
        // He keeps the pose he had, and the foot comes down on top of that.
        const FootDown foot(look.speed);
        const double kept = keptAfter(1.0 - foot.weight, seconds);
        RR_animPoseBlend(animations[anims.slow], foot.place, static_cast<float>(1 - kept), pose.bones);
    }
}

// A mod's animation over what he does anyway, with a soft beginning and end.
void addGesture(const AnimationSet& animations, const RiderLook& look, RiderPose& pose) {
    constexpr float FADE = 0.15f;  // seconds
    const Animation& gesture = animations.gesture(look.gesture, look.seat);
    if (gesture.tracks.empty() || !(gesture.seconds > 0)) {
        return;
    }
    const float left = look.gesture_end != GestureEnd::STOPS ? FADE : gesture.seconds - look.gesture_time;
    const float weight = std::clamp(std::min(look.gesture_time, left) / FADE, 0.0f, 1.0f);
    const float time = look.gesture_end == GestureEnd::REPEATS ? std::fmod(look.gesture_time, gesture.seconds) : look.gesture_time;
    const float place = std::clamp(time / gesture.seconds, 0.0f, 1.0f);
    std::array<BonePose, RIDER_BONE_COUNT> moved = pose.bones;
    RR_animPoseBlend(gesture, place, weight, moved);
    for (std::size_t i = 0; i < moved.size() && i < gesture.moves.size(); i++) {
        if (gesture.moves[i]) {
            // Both: the game's bones all turn around the body's middle, and their positions keep them at their joints.
            pose.bones[i] = moved[i];
        }
    }
}

void poseWithoutGesture(const AnimationSet& animations, const RiderLook& look, float seconds, const OriginalBugs& bugs, RiderPose& pose);

}  // namespace

void poseRider(const AnimationSet& animations, const RiderLook& look, float seconds, const OriginalBugs& bugs, RiderPose& pose) {
    if (pose.without_gesture) {
        pose.bones = *pose.without_gesture;
        pose.without_gesture.reset();
    }
    poseWithoutGesture(animations, look, seconds, bugs, pose);
    if (look.gesture != RiderLook::NO_GESTURE && !look.is_tumbling) {
        pose.without_gesture = pose.bones;
        addGesture(animations, look, pose);
    }
}

namespace {

void poseWithoutGesture(const AnimationSet& animations, const RiderLook& look, float seconds, const OriginalBugs& bugs, RiderPose& pose) {
    const int build = look.seat == SeatKind::CRUISER ? 1 : 0;
    const RiderAnims& anims = RIDER_ANIMS[build];
    if (look.is_tumbling) {
        poseTumbling(animations, anims, look, seconds, pose);
        return;
    }
    pose.rest_time = 0;
    // The first that fits.
    if (look.blind_time != 0) {
        RR_animPose(animations[anims.blinded], look.dazed_for / look.blind_time, pose.bones);
    } else if (look.stun_time != 0) {
        RR_animPose(animations[anims.stunned], look.dazed_for / look.stun_time, pose.bones);
    } else if (look.is_attacking && !look.gesture_hides_attack) {
        const AnimNumber attack = ATTACK_ANIMS[static_cast<int>(look.attack) % ATTACK_MOVE_COUNT].rider[build];
        RR_animPose(animations[attack], look.attack_side * look.attack_place, pose.bones);
    } else if (look.start_time != 0) {
        RR_animPose(animations[anims.start], look.start_time * 0.5f, pose.bones);
    } else if (look.finish_time != 0) {
        poseAfterFinish(animations, anims, look, seconds, pose);
    } else if (look.slide_time != 0) {
        RR_animPose(animations[anims.slides[look.slide_kind == 1 ? 1 : 0]], look.slide_time * 2, pose.bones);
    } else {
        poseRiding(animations, anims, look, seconds, bugs, pose);
    }
}

}  // namespace

std::optional<WeaponPose> poseWeapon(const AnimationSet& animations, const RiderLook& look) {
    const int model = WEAPON_MODELS[static_cast<int>(look.weapon) % WEAPON_COUNT];
    const AttackAnims& attack = ATTACK_ANIMS[static_cast<int>(look.attack) % ATTACK_MOVE_COUNT];
    const AnimNumber animation = attack.weapon[look.seat == SeatKind::CRUISER ? 1 : 0];
    if (!look.is_attacking || look.gesture_hides_attack || !look.shows_weapon || model == NO_MODEL || animation == NO_WEAPON_ANIM) {
        return std::nullopt;
    }
    WeaponPose pose = {static_cast<ModelNumber>(model), {}};
    RR_weaponAnimPose(animations[animation], look.attack_side * look.attack_place, pose.bones);
    return pose;
}

std::optional<ArmedAttack> findArmedAttack(AnimNumber animation) {
    for (int move = 0; move < ATTACK_MOVE_COUNT; move++) {
        for (int build = 0; build < 2; build++) {
            const ArmedAttack attack = {ATTACK_ANIMS[move].rider[build], ATTACK_ANIMS[move].weapon[build], MODEL_WEAPON_BASEBALL_BAT};
            if (attack.weapon == NO_WEAPON_ANIM || (attack.rider != animation && attack.weapon != animation)) {
                continue;
            }
            switch (static_cast<AttackMove>(move)) {
                case AttackMove::NUNCHAKU: return ArmedAttack{attack.rider, attack.weapon, MODEL_WEAPON_NUNCHAKU};
                case AttackMove::CATTLE_PROD:
                case AttackMove::CATTLE_PROD_BACK: return ArmedAttack{attack.rider, attack.weapon, MODEL_WEAPON_CATTLE_PROD};
                default: return attack;
            }
        }
    }
    return std::nullopt;
}

void turnWheels(const BikeLook& look, float seconds, const OriginalBugs& bugs, WheelPoses& wheels) {
    // ORIGINAL BUG: this was meant for the skid marks only, which are laid in the same function.
    if (bugs.has(OriginalBug::SLOW_WHEELS_STAND_STILL) && (look.speed < SLOW_SPEED || look.is_in_air)) {
        return;
    }
    constexpr float SHOWN = 0.75f / 100;  // of the travel, which is in centimetres below
    constexpr float FORK_SLANT = 0.352941f;
    wheels.rear.angle += look.rear.turn_speed * seconds;
    wheels.rear.up = std::clamp(look.rear.suspension_travel * 100, -5.0f, 8.0f) * SHOWN;
    wheels.front.angle += look.front.turn_speed * seconds;
    wheels.front.up = std::clamp(look.front.suspension_travel * 100 - 2, -10.0f, 4.0f) * SHOWN;
    wheels.front.forward = -wheels.front.up * FORK_SLANT;
}

std::uint32_t addWheelPoses(Scene& scene, const Model& bike, const WheelPoses& wheels, const OriginalBugs& bugs) {
    const auto first = static_cast<std::uint32_t>(scene.poses.size());
    for (const DetailLevel& level : bike.levels) {
        // How far forward the foremost and the rearmost wheel are.
        float front_x = -INFINITY;
        float rear_x = INFINITY;
        for (const Bone& bone : level.bones) {
            if (bone.is_wheel) {
                front_x = std::max(front_x, bone.position.x);
                rear_x = std::min(rear_x, bone.position.x);
            }
        }
        int wheel_count = 0;
        for (const Bone& bone : level.bones) {
            BonePose pose = {bone.position, bone.rotation};
            if (bone.is_wheel) {
                // ORIGINAL BUG: takes the first wheel in the model as the rear one, but in some it is the front one.
                const bool is_front = bugs.has(OriginalBug::WHEELS_SWAPPED) ? wheel_count == 1 : bone.position.x > (front_x + rear_x) / 2;
                if (wheel_count < 2) {
                    const WheelPose& wheel = is_front ? wheels.front : wheels.rear;
                    pose.position.x += wheel.forward;
                    pose.position.z += wheel.up;
                    pose.rotation = RR_eulerToQuat({0, wheel.angle, 0});
                }
                wheel_count++;
            }
            scene.poses.push_back(pose);
        }
    }
    return first;
}
