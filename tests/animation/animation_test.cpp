// Posing with small animations made up here. original_poses_test compares with the original.
#include <cmath>

#include "../check_test.hpp"
#include "animation/pose.hpp"
#include "animation/rider_animation.hpp"

namespace {

bool isNear(float a, float b, float most = 1e-4f) { return std::abs(a - b) <= most; }

PositionKey positionKey(float x, float y, float time, float span) { return {{x / KEY_UNIT, y / KEY_UNIT, 0}, time, span}; }

// Every bone goes from 0 to `far` centimetres along x and stays 1 cm to the left, its number up.
Animation movingAnimation(float far, std::size_t bone_count = RIDER_BONE_COUNT) {
    Animation animation;
    animation.length = 100;
    for (std::size_t i = 0; i < bone_count; i++) {
        BoneTrack track;
        track.rotations = {{{0, 0, 0, 1}, 0}, {{0, 0, 1, 0}, 100}};  // half a turn about z
        track.positions = {positionKey(0, static_cast<float>(i), 0, 100), positionKey(far, static_cast<float>(i), 100, 100)};
        animation.tracks.push_back(track);
    }
    return animation;
}

ContentList<Animation> allAnimations() {
    ContentList<Animation> list;
    for (const AssetName& asset : assetNames()) {
        if (asset.kind == AssetKind::ANIM) {
            // So that x at the end says which one it was.
            list.add(baseId(asset.kind, asset.number), movingAnimation(static_cast<float>(asset.number + 1)));
        }
    }
    return list;
}

void testPose() {
    const Animation animation = movingAnimation(10);
    std::array<BonePose, RIDER_BONE_COUNT> bones;
    RR_animPose(animation, 0.5f, bones);
    expect(isNear(bones[2].position.x, 5) && isNear(bones[2].position.y, 2), "half way");
    expect(isNear(bones[2].rotation.z, std::sqrt(0.5f)), "a quarter turn half way");
    RR_animPose(animation, 7, bones);
    expect(isNear(bones[0].position.x, 10), "stays at the end");
    RR_animPose(animation, 7.25f, bones, AnimEnd::STARTS_AGAIN);
    expect(isNear(bones[0].position.x, 2.5f), "or starts again");
    RR_animPose(animation, -0.5f, bones);
    expect(isNear(bones[1].position.y, -3) && isNear(bones[3].position.y, -1) && isNear(bones[1].rotation.z, -std::sqrt(0.5f)),
           "mirrored: left and right change places");
    RR_weaponAnimPose(animation, -0.5f, bones);
    expect(isNear(bones[1].position.y, -1), "a mirrored weapon keeps its bones");

    bones.fill({});
    RR_animPoseBlend(animation, 1, 0.25f, bones);
    expect(isNear(bones[0].position.x, 2.5f), "a quarter of the way to the animation");
    RR_animPoseBlend(animation, 1, 7, bones);
    expect(isNear(bones[0].position.x, 10), "never more than all of it");
    RR_animPoseAdd(animation, 0.5f, bones);
    expect(isNear(bones[0].position.x, 15), "added");

    bones.fill({{1, 2, 3}, {}});
    RR_animPose(Animation(), 0.5f, bones);
    expect(bones[4].position.x == 1, "an animation without bones changes nothing");
    Animation still;
    still.tracks.resize(RIDER_BONE_COUNT);
    RR_animPose(still, 0.5f, bones);
    expect(bones[4].position.x == 0 && bones[4].rotation.w == 1, "bones without keys are at rest");
}

RiderPose posed(const AnimationSet& animations, const RiderLook& look, OriginalBugs bugs = {}) {
    RiderPose pose;
    poseRider(animations, look, 1.0f / 30, bugs, pose);
    return pose;
}

void testRider(const AnimationSet& animations) {
    RiderLook look;
    look.speed = 30;
    look.wheelie_time = 0.5f;
    OriginalBugs missing;
    missing.set(OriginalBug::WHEELIE_POSE_MISSING, true);
    expect(posed(animations, look, missing).bones[0].position.x == 0, "no wheelie pose, as in the original");
    // Its 4th animation at its end, half of it.
    expect(isNear(posed(animations, look).bones[0].position.x, 2), "the wheelie pose as it was meant");

    // 60 frames a second or 30 or 144: after a second he leans the same.
    look = {};
    look.speed = 30;
    look.wanted_lean = 0.5f;
    float leans[3];
    int i = 0;
    for (const int rate : {30, 60, 144}) {
        RiderPose pose;
        for (int frame = 0; frame < rate / 6; frame++) {
            poseRider(animations, look, 1.0f / static_cast<float>(rate), {}, pose);
        }
        leans[i++] = pose.lean;
    }
    expect(isNear(leans[0], leans[1]) && isNear(leans[0], leans[2]) && leans[0] < 0.5f, "leans as fast at any frame rate");

    RiderPose pose;
    poseRider(animations, look, 1, {}, pose);
    const float lean = pose.lean;
    look.wanted_lean = -0.5f;
    poseRider(animations, look, 0, {}, pose);
    expect(pose.lean == lean, "paused, he doesn't move");

    look = {};
    look.is_tumbling = true;
    look.fall_pose = FallPose::SLIDING_2;
    poseRider(animations, look, 3, {}, pose);
    look.fall_pose = FallPose::AT_REST;
    poseRider(animations, look, 0.25f, {}, pose);
    expect(isNear(pose.rest_time, 0.25f), "lies down once he has stopped sliding");
}

void testWeapon(const AnimationSet& animations) {
    RiderLook look;
    expect(!poseWeapon(animations, look), "nothing in his hand");
    look.is_attacking = true;
    look.shows_weapon = true;
    look.attack = AttackMove::PUNCH;
    look.weapon = Weapon::HANDS;
    expect(!poseWeapon(animations, look), "a fist needs no model");
    look.attack = AttackMove::CHAIN;
    look.weapon = Weapon::CHAIN;
    const std::optional<WeaponPose> chain = poseWeapon(animations, look);
    expect(chain && chain->model == MODEL_WEAPON_CHAIN, "a chain");
    const std::optional<ArmedAttack> bat = findArmedAttack(ANIM_WEAPON_CRUISER_WEAPON);
    expect(bat && bat->rider == ANIM_RIDER_CRUISER_WEAPON && !findArmedAttack(ANIM_RIDER_SPORT_PUNCH), "which rider goes with a weapon");
    look.attack = static_cast<AttackMove>(200);
    look.weapon = static_cast<Weapon>(200);
    poseWeapon(animations, look);
    posed(animations, look);
    expect(true, "numbers that don't exist do no harm");
}

void testWheels() {
    BikeLook look;
    look.speed = 5;
    look.rear = {10, 0.04f};
    look.front = {20, 0.04f};
    WheelPoses wheels;
    OriginalBugs still;
    still.set(OriginalBug::SLOW_WHEELS_STAND_STILL, true);
    turnWheels(look, 0.1f, still, wheels);
    expect(wheels.rear.angle == 0 && wheels.rear.up == 0, "slow wheels stand still, as in the original");
    turnWheels(look, 0.1f, {}, wheels);
    expect(isNear(wheels.rear.angle, 1) && isNear(wheels.front.angle, 2), "or turn");
    expect(isNear(wheels.rear.up, 0.03f) && isNear(wheels.front.up, 0.015f) && wheels.front.forward < 0, "and spring");

    // A bike whose front wheel comes first.
    Model bike;
    bike.levels.resize(2);
    bike.levels[0].bones.resize(3);
    bike.levels[0].bones[1] = {0, {1.4f, 0, 0}, {}, true};
    bike.levels[0].bones[2] = {0, {0, 0, 0}, {}, true};
    bike.levels[1].bones.resize(1);  // far away it has no wheels
    Scene scene;
    OriginalBugs swapped;
    swapped.set(OriginalBug::WHEELS_SWAPPED, true);
    expect(addWheelPoses(scene, bike, wheels, swapped) == 0 && scene.poses.size() == 4, "the bones of all levels");
    expect(isNear(scene.poses[1].position.z, 0.03f) && isNear(scene.poses[2].position.z, 0.015f), "wheels swapped, as in the original");
    expect(addWheelPoses(scene, bike, wheels, {}) == 4, "the next one after it");
    expect(isNear(scene.poses[5].position.z, 0.015f) && isNear(scene.poses[6].position.z, 0.03f), "or each in its place");
}

void testAddPoses() {
    Model rider;
    rider.levels.resize(1);
    rider.levels[0].bones.resize(4);
    rider.levels[0].bones[3].position = {9, 0, 0};
    const BonePose bones[] = {{{100, 0, 0}, {}}, {{0, 50, 0}, {}}};
    Scene scene;
    addPoses(scene, rider, bones);
    expect(scene.poses.size() == 4 && isNear(scene.poses[1].position.x, 1) && isNear(scene.poses[2].position.y, 0.5f), "in metres");
    expect(scene.poses[3].position.x == 9, "a bone that wasn't posed is at rest");
}

}  // namespace

int main() {
    const ContentList<Animation> list = allAnimations();
    const AnimationSet animations(list);
    expect(isNear(animations[ANIM_RIDER_CRUISER_LEAN].tracks[0].positions[1].position.x, 42 / KEY_UNIT), "found by its number");
    testPose();
    testRider(animations);
    testWeapon(animations);
    testWheels();
    testAddPoses();
    return finishTest("animation");
}
