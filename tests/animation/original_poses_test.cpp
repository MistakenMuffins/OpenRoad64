// Runs the original's animation code side by side with ours and compares every bit:
// 1. each animation at many places: set, blended and added, plain and mirrored;
// 2. a race that the original's computer riders ride: all riders, weapons and wheels in each frame;
// 3. riders and bikes with made-up values, so that every state comes up.
//
//     original_poses_test [frames of the race]
#include "console.h"

#include <array>
#include <bit>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <random>
#include <string>
#include <utility>

#include "../check_test.hpp"
#include "animation/pose.hpp"
#include "animation/rider_animation.hpp"
#include "assets/assets.hpp"

namespace {

// Where the original keeps the values, from the decomp's headers.
namespace racer { constexpr u32 SIZE = 280, INFO = 232; }
namespace info { constexpr u32 POSE_TIME = 92, POSE = 96; }
namespace rider {
constexpr u32 KIND = 12, ATTACK_MODEL = 1320, ATTACK_SIDE = 1356, ATTACK_TIME = 1368, ATTACK_ANIM_TIME = 1372, WEAPON = 1380,
              MOVE = 1384, BIKE = 1412, SHOW_WEAPON = 1460, WEAPON_NODE = 1468, DAZE_TIMER = 1476, BLIND_TIME = 1480,
              STUN_TIME = 1484, FALL_POSE = 1488;
}
namespace bike {
constexpr u32 SPEED = 388, FRONT_OMEGA = 804, REAR_OMEGA = 1004, THETA_AFTER_OMEGA = 4,
              DESIRED_ROLL = 1180, ANIM_LEAN = 1184, WHEELIE_TIMER = 1224, CRASH_TIMER = 1228, CRASH_ANIM_TIMER = 1232,
              AIRBORNE_TIMER = 1236, SLIDE_TIMER = 1244, SLIDE_ANIM = 1248, BRAKE_TIMER = 1268, FRONT_TRAVEL = 1372,
              REAR_TRAVEL = 1376, TUMBLING = 2038, STICK_PITCH = 2052, HOP_STEP = 2072, START_TIMER = 2140;
}
namespace inst { constexpr u32 OWNER = 4, LOD_DIST = 8, MODEL = 40, NEXT = 60, INDEX = 64; }
namespace node { constexpr u32 SIZE = 24, NEXT_GROUP = 2, TYPE = 4, FLAGS = 10, XFORM = 12, DATA = 20, TYPE_GROUP = 0x12, TYPE_ENTITY = 0x13; }
constexpr u32 XFORM_SIZE = 32;
constexpr u32 GROUP_POSITION = 56;
constexpr u32 ATTACK_MOVE_SIZE = 76;
constexpr int RIDER_ANIM_COUNT = 85;
constexpr int WEAPON_ANIM_COUNT = 24;
constexpr u32 CURSOR_ROT_KEY = 16, CURSOR_POS_KEY = 24, TRACK_SIZE = 12;
constexpr s32 FLAG_IS_PART = 0x100, FLAG_WRAP = 0x800;
constexpr OriginalBugs BUGS = OriginalBugs::defaults(BugScope::LOOK_ONLY);

bool isSame(float a, float b) { return std::bit_cast<u32>(a) == std::bit_cast<u32>(b); }

struct Tally {
    u64 compared = 0;
    u64 different = 0;
    float farthest = 0;
    int shown = 0;  // of the different ones
};

class Comparison {
public:
    Comparison(const Program& program, Console& game, const Assets& assets)
        : m_program(program), m_game(game), m_cpu(game.cpu), m_assets(assets), m_animations(assets.animations) {}

    void compareAnimations();
    void compareRace(u64 frames);
    void compareMadeUp(int count);
    int report();

private:
    using RiderBones = std::array<BonePose, RIDER_BONE_COUNT>;

    float value(u32 address) { return m_cpu.readFloat(address); }
    u32 at(const char* name) const { return m_program.address(name); }

    void resetCursors();
    void writeBones(std::span<const BonePose> bones);
    u32 nextGroup(u32 node_at);
    BonePose readBone(u32 node_at);
    void compareBone(Tally& tally, const std::string& what, u32 node_at, const BonePose& ours);
    void compareBones(Tally& tally, const std::string& what, u32 first_node, std::span<const BonePose> ours);

    RiderLook readRider(u32 rider_at, u32 racer_index);
    BikeLook readBike(u32 bike_at);
    std::string describe(const RiderLook& look) const;
    void showAll();
    void takeOldPoses();
    void compareRiders(Tally& tally);
    void compareWeapons(Tally& tally);
    void takeWheelAngles();
    void compareWheels(Tally& tally);

    static constexpr u32 NODES = Console::SCRATCH;
    static constexpr u32 XFORMS = Console::SCRATCH + 0x400;

    const Program& m_program;
    Console& m_game;
    Cpu& m_cpu;
    const Assets& m_assets;
    AnimationSet m_animations;
    std::map<std::string, Tally> m_tallies;
    std::map<std::string, u64> m_states;
    std::map<u32, RiderPose> m_riders;  // by racer
    std::map<u32, WheelPoses> m_wheels;
    std::map<u32, u32> m_rider_models;
    int m_old_poses = 0;  // see takeOldPoses
    u64 m_frames_left = 0;  // of the race; the probes stay when it is over
};

void Comparison::resetCursors() {
    const auto reset = [&](u32 tracks, int count) {
        for (int i = 0; i < count; i++) {
            const u32 cursor = m_cpu.read32(tracks + static_cast<u32>(i) * TRACK_SIZE);
            if (cursor != 0) {
                m_cpu.write32(cursor + CURSOR_ROT_KEY, 0);
                m_cpu.write32(cursor + CURSOR_POS_KEY, 0);
            }
        }
    };
    reset(at("g_anims"), RIDER_ANIM_COUNT * RIDER_BONE_COUNT);
    reset(at("g_weapon_anims"), WEAPON_ANIM_COUNT * WEAPON_BONE_COUNT);
}

// A model of our own in the console's memory: an entity and one group after it for each bone.
void Comparison::writeBones(std::span<const BonePose> bones) {
    for (u32 i = 0; i <= bones.size(); i++) {
        const u32 node_at = NODES + i * node::SIZE;
        const u32 xform = XFORMS + i * XFORM_SIZE;
        m_cpu.write16(node_at + node::NEXT_GROUP, i < bones.size() ? node::SIZE / 8 : 0);
        m_cpu.write16(node_at + node::TYPE, i == 0 ? node::TYPE_ENTITY : node::TYPE_GROUP);
        m_cpu.write32(node_at + node::XFORM, xform);
        const BonePose pose = i == 0 ? BonePose() : bones[i - 1];
        const float values[] = {pose.position.x, pose.position.y, pose.position.z, pose.rotation.x, pose.rotation.y, pose.rotation.z, pose.rotation.w};
        for (u32 k = 0; k < std::size(values); k++) {
            m_cpu.writeFloat(xform + 4 * k, values[k]);
        }
    }
}

u32 Comparison::nextGroup(u32 node_at) {
    const auto link = static_cast<s16>(m_cpu.read16(node_at + node::NEXT_GROUP));
    return link == 0 ? 0 : node_at + static_cast<u32>(link * 8);
}

BonePose Comparison::readBone(u32 node_at) {
    const u32 xform = m_cpu.read32(node_at + node::XFORM);
    return {{value(xform), value(xform + 4), value(xform + 8)}, {value(xform + 12), value(xform + 16), value(xform + 20), value(xform + 24)}};
}

void Comparison::compareBone(Tally& tally, const std::string& what, u32 node_at, const BonePose& ours) {
    const BonePose original = readBone(node_at);
    const float a[] = {original.position.x, original.position.y, original.position.z, original.rotation.x, original.rotation.y, original.rotation.z, original.rotation.w};
    const float b[] = {ours.position.x, ours.position.y, ours.position.z, ours.rotation.x, ours.rotation.y, ours.rotation.z, ours.rotation.w};
    tally.compared++;
    bool same = true;
    for (int i = 0; i < 7; i++) {
        // The console has no numbers below 1e-38 and may keep the sign of a 0.
        same &= isSame(a[i], b[i]) || (a[i] == 0 && b[i] == 0);
        tally.farthest = std::max(tally.farthest, std::abs(a[i] - b[i]));
    }
    if (!same) {
        tally.different++;
        if (tally.shown++ < 5) {
            printf("  %s:\n    original", what.c_str());
            for (const float v : a) printf(" %.9g", v);
            printf("\n    ours    ");
            for (const float v : b) printf(" %.9g", v);
            printf("\n");
        }
    }
}

void Comparison::compareBones(Tally& tally, const std::string& what, u32 first_node, std::span<const BonePose> ours) {
    u32 node_at = nextGroup(first_node);
    for (std::size_t i = 0; i < ours.size() && node_at != 0; i++) {
        compareBone(tally, what + " bone " + std::to_string(i), node_at, ours[i]);
        node_at = nextGroup(node_at);
    }
}

void Comparison::compareAnimations() {
    std::vector<float> places;
    for (int i = -240; i <= 480; i++) {
        places.push_back(static_cast<float>(i) / 240);
    }
    std::mt19937 random(64);
    for (int i = 0; i < 200; i++) {
        places.push_back(std::uniform_real_distribution<float>(-1.1f, 1.1f)(random));
    }
    const auto randomPose = [&](std::span<BonePose> bones) {
        std::uniform_real_distribution<float> part(-1, 1);
        for (BonePose& bone : bones) {
            Quat q = {part(random), part(random), part(random), part(random)};
            const float scale = 1 / std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
            bone = {{part(random) * 40, part(random) * 40, part(random) * 40}, {q.x * scale, q.y * scale, q.z * scale, q.w * scale}};
        }
    };
    for (int i = 0; i < RIDER_ANIM_COUNT; i++) {
        const auto number = static_cast<AnimNumber>(i);
        const Animation& animation = m_animations[number];
        for (const float place : places) {
            const std::string what = "animation " + std::to_string(i) + " at " + std::to_string(place);
            RiderBones start;
            randomPose(start);
            const float weight = std::uniform_real_distribution<float>(-0.1f, 1.1f)(random);

            for (const bool wraps : {false, true}) {
                RiderBones ours = start;
                writeBones(start);
                resetCursors();
                m_game.callInt("RR_animPose", NODES, i, wraps ? FLAG_IS_PART | FLAG_WRAP : FLAG_IS_PART, place, 0.0f);
                RR_animPose(animation, place, ours, wraps ? AnimEnd::STARTS_AGAIN : AnimEnd::STAYS);
                compareBones(m_tallies["1 set"], what, NODES, ours);
            }
            RiderBones ours = start;
            writeBones(start);
            resetCursors();
            m_game.callInt("RR_animPoseBlend", NODES, i, FLAG_IS_PART, place, 0.0f, weight);
            RR_animPoseBlend(animation, place, weight, ours);
            compareBones(m_tallies["1 blend"], what + " weight " + std::to_string(weight), NODES, ours);

            ours = start;
            writeBones(start);
            resetCursors();
            m_game.callInt("RR_animPoseAdd", NODES, i, FLAG_IS_PART, place, 0.0f);
            RR_animPoseAdd(animation, place, ours);
            compareBones(m_tallies["1 add"], what, NODES, ours);
        }
    }
    for (int i = 0; i < WEAPON_ANIM_COUNT; i++) {
        const Animation& animation = m_animations[static_cast<AnimNumber>(1000 + i)];
        std::vector<BonePose> start(animation.tracks.size());
        for (const float place : places) {
            randomPose(start);
            std::vector<BonePose> ours = start;
            writeBones(start);
            resetCursors();
            m_game.callInt("RR_weaponAnimPose", NODES, i, FLAG_IS_PART, place, 0.0f);
            RR_weaponAnimPose(animation, place, ours);
            compareBones(m_tallies["1 weapon"], "weapon animation " + std::to_string(i) + " at " + std::to_string(place), NODES, ours);
        }
    }
}

RiderLook Comparison::readRider(u32 rider_at, u32 racer_index) {
    RiderLook look;
    const u32 bike_at = m_cpu.read32(rider_at + rider::BIKE);
    const u32 kind = m_cpu.read32(rider_at + rider::KIND);
    look.seat = kind == 1 ? SeatKind::CRUISER : SeatKind::SPORT;
    look.speed = value(bike_at + bike::SPEED);
    look.wanted_lean = value(bike_at + bike::DESIRED_ROLL);
    look.stick_pitch = value(bike_at + bike::STICK_PITCH);
    look.brake_time = value(bike_at + bike::BRAKE_TIMER);
    look.wheelie_time = value(bike_at + bike::WHEELIE_TIMER);
    look.airborne_time = value(bike_at + bike::AIRBORNE_TIMER);
    look.slide_time = value(bike_at + bike::SLIDE_TIMER);
    look.slide_kind = static_cast<int>(m_cpu.read32(bike_at + bike::SLIDE_ANIM));
    look.start_time = value(bike_at + bike::START_TIMER);
    look.blind_time = value(rider_at + rider::BLIND_TIME);
    look.stun_time = value(rider_at + rider::STUN_TIME);
    look.dazed_for = value(rider_at + rider::DAZE_TIMER);
    look.is_attacking = value(rider_at + rider::ATTACK_TIME) != 0;
    const u32 move = m_cpu.read32(rider_at + rider::MOVE);
    if (look.is_attacking && move != 0) {
        look.attack = static_cast<AttackMove>((move - at("g_attack_moves")) / ATTACK_MOVE_SIZE % ATTACK_MOVE_COUNT);
    }
    look.attack_side = value(rider_at + rider::ATTACK_SIDE);
    look.attack_place = value(rider_at + rider::ATTACK_ANIM_TIME);
    look.weapon = static_cast<Weapon>(m_cpu.read32(rider_at + rider::WEAPON));
    look.shows_weapon = m_cpu.read16(rider_at + rider::SHOW_WEAPON) != 0;
    if (const u32 info_at = m_cpu.read32(at("g_racers") + racer_index * racer::SIZE + racer::INFO); info_at != 0) {
        look.finish_time = value(info_at + info::POSE_TIME);
        look.finish_pose = static_cast<int>(m_cpu.read32(info_at + info::POSE));
    }
    look.is_tumbling = m_cpu.read16(bike_at + bike::TUMBLING) != 0;
    look.crash_time = value(bike_at + bike::CRASH_TIMER);
    look.fall_pose = static_cast<FallPose>(m_cpu.read32(rider_at + rider::FALL_POSE));
    return look;
}

BikeLook Comparison::readBike(u32 bike_at) {
    BikeLook look;
    look.speed = value(bike_at + bike::SPEED);
    look.is_in_air = value(bike_at + bike::AIRBORNE_TIMER) > 0 || m_cpu.read16(bike_at + bike::HOP_STEP) != 0;
    look.rear = {value(bike_at + bike::REAR_OMEGA), value(bike_at + bike::REAR_TRAVEL)};
    look.front = {value(bike_at + bike::FRONT_OMEGA), value(bike_at + bike::FRONT_TRAVEL)};
    return look;
}

std::string Comparison::describe(const RiderLook& look) const {
    if (look.is_tumbling) return "tumbling " + std::to_string(static_cast<int>(look.fall_pose));
    if (look.blind_time != 0) return "blinded";
    if (look.stun_time != 0) return "stunned";
    if (look.is_attacking) return "attack " + std::to_string(static_cast<int>(look.attack));
    if (look.start_time != 0) return "start";
    if (look.finish_time != 0) return "finish " + std::to_string(look.finish_pose);
    if (look.slide_time != 0) return "slide " + std::to_string(look.slide_kind);
    if (look.airborne_time > 0) return "ride airborne";
    if (look.wheelie_time > 0) return "ride wheelie";
    if (look.speed < 10) return "ride slow";
    return look.brake_time > 0 ? "ride brake" : "ride";
}

// The original leaves out what is far away or out of sight: brings everyone near.
void Comparison::showAll() {
    for (const char* list : {"g_rider_insts", "g_bike_insts"}) {
        for (u32 i = m_cpu.read32(at(list)); i != 0; i = m_cpu.read32(i + inst::NEXT)) {
            m_cpu.writeFloat(i + inst::LOD_DIST, 0);
            const u32 model = m_cpu.read32(i + inst::MODEL);
            m_cpu.write16(model + node::FLAGS, m_cpu.read16(model + node::FLAGS) & ~1u);
        }
    }
    takeOldPoses();
    resetCursors();
}

// The original has a model of its own for each detail level and poses only the one that shows. After the
// finish, a rider without a finish pose keeps the pose he had: when his level changes then, he has
// the one that the other model was left in. Ours is the same at all levels, so it starts from that.
void Comparison::takeOldPoses() {
    for (u32 i = m_cpu.read32(at("g_rider_insts")); i != 0; i = m_cpu.read32(i + inst::NEXT)) {
        const u32 index = m_cpu.read32(i + inst::INDEX);
        const u32 model = m_cpu.read32(i + inst::MODEL);
        const bool has_changed = std::exchange(m_rider_models[index], model) != model;
        if (has_changed && describe(readRider(m_cpu.read32(i + inst::OWNER), index)) == "finish -1") {
            u32 node_at = nextGroup(model);
            for (BonePose& bone : m_riders[index].bones) {
                bone = readBone(node_at);
                node_at = nextGroup(node_at);
            }
            m_old_poses++;
        }
    }
}

void Comparison::compareRiders(Tally& tally) {
    const float seconds = value(at("g_frame_dt"));
    for (u32 i = m_cpu.read32(at("g_rider_insts")); i != 0; i = m_cpu.read32(i + inst::NEXT)) {
        const u32 index = m_cpu.read32(i + inst::INDEX);
        const RiderLook look = readRider(m_cpu.read32(i + inst::OWNER), index);
        RiderPose& pose = m_riders[index];
        poseRider(m_animations, look, seconds, BUGS, pose);
        const std::string state = describe(look);
        m_states[state]++;
        compareBones(tally, "rider " + std::to_string(index) + ", " + state, m_cpu.read32(i + inst::MODEL), pose.bones);
    }
}

void Comparison::compareWeapons(Tally& tally) {
    for (u32 i = m_cpu.read32(at("g_rider_insts")); i != 0; i = m_cpu.read32(i + inst::NEXT)) {
        const u32 rider_at = m_cpu.read32(i + inst::OWNER);
        RiderLook look = readRider(rider_at, m_cpu.read32(i + inst::INDEX));
        if (!look.is_attacking || static_cast<s16>(m_cpu.read16(rider_at + rider::ATTACK_MODEL)) < 0) {
            continue;
        }
        look.shows_weapon = true;  // the original poses it already before it shows it
        const std::optional<WeaponPose> pose = poseWeapon(m_animations, look);
        const u32 weapon = m_cpu.read32(rider_at + rider::WEAPON_NODE);
        if (pose && weapon != 0) {
            const Model* const model = m_assets.models.find(baseId(pose->model));
            const std::size_t bones = model->levels[0].bones.size() - 1;
            compareBones(tally, "weapon " + std::to_string(static_cast<int>(look.weapon)) + " of rider", weapon,
                         std::span(pose->bones).first(std::min(bones, pose->bones.size())));
        }
    }
}

// The original doesn't turn wheels while a bike is so far away that its model has none, and starts at
// 0 when it is put back on the road. Nobody sees that, so each frame starts at its angles.
void Comparison::takeWheelAngles() {
    for (u32 i = m_cpu.read32(at("g_bike_insts")); i != 0; i = m_cpu.read32(i + inst::NEXT)) {
        const u32 bike_at = m_cpu.read32(i + inst::OWNER);
        m_wheels[bike_at].rear.angle = value(bike_at + bike::REAR_OMEGA + bike::THETA_AFTER_OMEGA);
        m_wheels[bike_at].front.angle = value(bike_at + bike::FRONT_OMEGA + bike::THETA_AFTER_OMEGA);
    }
}

void Comparison::compareWheels(Tally& tally) {
    const float seconds = value(at("g_frame_dt"));
    for (u32 i = m_cpu.read32(at("g_bike_insts")); i != 0; i = m_cpu.read32(i + inst::NEXT)) {
        const u32 bike_at = m_cpu.read32(i + inst::OWNER);
        const BikeLook look = readBike(bike_at);
        WheelPoses& wheels = m_wheels[bike_at];
        turnWheels(look, seconds, BUGS, wheels);
        if (look.speed < 10 || look.is_in_air) {
            continue;  // the original's model may be one that was just put there
        }
        // A model with just the two wheels, at the original's places at rest.
        u32 node_at = nextGroup(m_cpu.read32(i + inst::MODEL));
        for (const bool is_front : {false, true}) {
            if (node_at == 0) {
                break;
            }
            const u32 rest = m_cpu.read32(node_at + node::DATA) + GROUP_POSITION;
            const Vec3f at_rest = {value(rest), value(rest + 4), value(rest + 8)};
            const WheelPose& ours = is_front ? wheels.front : wheels.rear;
            // Through the function that the drawing uses, with a bike that has these two wheels.
            Model model;
            model.levels.resize(1);
            const Vec3f metres = {at_rest.x / 100, at_rest.y / 100, at_rest.z / 100};
            Bone wheel;
            wheel.is_wheel = true;
            wheel.position = metres;
            model.levels[0].bones = {wheel, wheel};
            Scene scene;
            addWheelPoses(scene, model, wheels, BUGS);
            const BonePose& pose = scene.poses[is_front ? 1 : 0];
            const BonePose original = readBone(node_at);
            tally.compared++;
            const bool same_turn = isSame(original.rotation.y, pose.rotation.y) && isSame(original.rotation.w, pose.rotation.w);
            const float away = std::max(std::abs(original.position.x / 100 - pose.position.x), std::abs(original.position.z / 100 - pose.position.z));
            tally.farthest = std::max(tally.farthest, away);
            if (!same_turn || away > 1e-6f) {
                tally.different++;
                if (tally.shown++ < 5) {
                    printf("  wheel %d: original turn %.9g %.9g, ours %.9g %.9g (angle %.9g, original's %.9g), %g m away\n", is_front,
                           original.rotation.y, original.rotation.w, pose.rotation.y, pose.rotation.w, ours.angle,
                           value(bike_at + (is_front ? bike::FRONT_OMEGA : bike::REAR_OMEGA) + bike::THETA_AFTER_OMEGA), away);
                }
            }
            node_at = nextGroup(node_at);
        }
    }
}

void Comparison::compareRace(u64 frames) {
    m_frames_left = frames;
    m_cpu.write16(at("s_variable_frame_rate"), 0);
    m_cpu.setProbe(at("RR_ridersAnimate"), [this] { if (m_frames_left > 0) showAll(); });
    m_cpu.setProbe(at("RR_weaponsAnimate"), [this] { if (m_frames_left > 0) compareRiders(m_tallies["2 race, riders"]); });
    m_cpu.setProbe(at("RR_wheelsAnimate"), [this] { 
        if (m_frames_left > 0) {
            compareWeapons(m_tallies["2 race, weapons"]);
            takeWheelAngles();
        }
    });
    m_cpu.setProbe(at("RR_propsAnimate"), [this] {
        if (m_frames_left > 0) {
            compareWheels(m_tallies["2 race, wheels"]);
            if (--m_frames_left == 0) {
                m_cpu.stop();
            }
        }
    });
    m_game.boot();
    m_game.run();
}

void Comparison::compareMadeUp(int count) {
    std::mt19937 random(4);
    const auto part = [&](float low, float high) { return std::uniform_real_distribution<float>(low, high)(random); };
    const auto whole = [&](int low, int high) { return std::uniform_int_distribution<int>(low, high)(random); };
    const auto oneIn = [&](int n) { return whole(1, n) == 1; };
    const u32 weapon_numbers = at("g_attack_moves");
    for (int round = 0; round < count; round++) {
        for (u32 i = m_cpu.read32(at("g_rider_insts")); i != 0; i = m_cpu.read32(i + inst::NEXT)) {
            const u32 rider_at = m_cpu.read32(i + inst::OWNER);
            const u32 bike_at = m_cpu.read32(rider_at + rider::BIKE);
            const u32 info_at = m_cpu.read32(at("g_racers") + m_cpu.read32(i + inst::INDEX) * racer::SIZE + racer::INFO);
            const u32 kind = m_cpu.read32(rider_at + rider::KIND);
            const auto set = [&](u32 address, float number) { m_cpu.writeFloat(address, number); };
            set(bike_at + bike::SPEED, oneIn(2) ? part(0, 12) : part(10, 90));
            set(bike_at + bike::DESIRED_ROLL, part(-1.2f, 1.2f));
            set(bike_at + bike::STICK_PITCH, oneIn(3) ? 0 : part(0, 1));
            set(bike_at + bike::BRAKE_TIMER, oneIn(2) ? 0 : part(0, 2.5f));
            set(bike_at + bike::WHEELIE_TIMER, oneIn(4) ? part(0, 3) : 0);
            set(bike_at + bike::AIRBORNE_TIMER, oneIn(5) ? part(0, 3) : 0);
            set(bike_at + bike::SLIDE_TIMER, oneIn(6) ? part(0, 1) : 0);
            m_cpu.write32(bike_at + bike::SLIDE_ANIM, static_cast<u32>(whole(0, 1)));
            set(bike_at + bike::START_TIMER, kind == 1 && oneIn(10) ? part(0, 1) : oneIn(20) ? part(0, 1) : 0);
            set(rider_at + rider::BLIND_TIME, oneIn(15) ? part(1, 5) : 0);
            set(rider_at + rider::STUN_TIME, oneIn(15) ? part(1, 5) : 0);
            set(rider_at + rider::DAZE_TIMER, part(0, 5));
            set(rider_at + rider::ATTACK_TIME, oneIn(2) ? part(0.01f, 1) : 0);
            set(rider_at + rider::ATTACK_ANIM_TIME, part(0, 1));
            set(rider_at + rider::ATTACK_SIDE, oneIn(2) ? 1.0f : -1.0f);
            // The move decides about the weapon.
            const int move = whole(1, ATTACK_MOVE_COUNT - 1);
            const int weapon = move < 7 ? 1 : move < 10 ? whole(2, 9) : move < 12 ? 13 : move < 14 ? 14 : move < 18 ? whole(2, 9) : 10 + (move - 18) / 2;
            m_cpu.write32(rider_at + rider::MOVE, weapon_numbers + (kind * ATTACK_MOVE_COUNT + static_cast<u32>(move)) * ATTACK_MOVE_SIZE);
            m_cpu.write32(rider_at + rider::WEAPON, static_cast<u32>(weapon));
            m_cpu.write16(rider_at + rider::ATTACK_MODEL, static_cast<u16>(weapon == 1 ? -1 : 0));
            if (info_at != 0) {
                set(info_at + info::POSE_TIME, oneIn(4) ? part(0, 2) : 0);
                m_cpu.write32(info_at + info::POSE, static_cast<u32>(whole(-1, 5)));
            }
            m_cpu.write16(bike_at + bike::TUMBLING, oneIn(5) ? 1 : 0);
            set(bike_at + bike::CRASH_TIMER, part(0, 7));
            const int fall_pose = whole(0, 4);
            m_cpu.write32(rider_at + rider::FALL_POSE, static_cast<u32>(fall_pose));
            // Both sides' own memory of a rider goes on from the same.
            RiderPose& pose = m_riders[m_cpu.read32(i + inst::INDEX)];
            if (m_cpu.read16(bike_at + bike::TUMBLING) != 0) {
                // The original's clock runs elsewhere, in the bike's step.
                set(bike_at + bike::CRASH_ANIM_TIMER, pose.rest_time + value(at("g_frame_dt")));
                set(bike_at + bike::ANIM_LEAN, 0);  // as when the bike is put back on the road
            }
            for (const u32 wheel : {bike::FRONT_OMEGA, bike::REAR_OMEGA}) {
                set(bike_at + wheel, part(-50, 300));
            }
            set(bike_at + bike::FRONT_TRAVEL, part(-0.15f, 0.12f));
            set(bike_at + bike::REAR_TRAVEL, part(-0.15f, 0.12f));
        }
        showAll();
        m_game.callInt("RR_ridersAnimate");
        compareRiders(m_tallies["3 made up, riders"]);
        m_game.callInt("RR_weaponsAnimate");
        compareWeapons(m_tallies["3 made up, weapons"]);
        takeWheelAngles();
        m_game.callInt("RR_wheelsAnimate");
        compareWheels(m_tallies["3 made up, wheels"]);
    }
}

int Comparison::report() {
    printf("old poses after the finish: %d\n", m_old_poses);
    printf("states:");
    for (const auto& [state, count] : m_states) {
        printf(" %s (%llu),", state.c_str(), count);
    }
    printf("\n");
    for (const auto& [name, tally] : m_tallies) {
        printf("%-22s %8llu bones, %llu different, farthest %g\n", name.c_str(), tally.compared, tally.different, tally.farthest);
        expect(tally.compared > 0, "something to compare");
        expect(tally.different == 0, "the same as the original");
    }
    return finishTest("original poses");
}

}  // namespace

int main(int argc, char** argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    const u64 frames = argc > 1 ? std::strtoull(argv[1], nullptr, 0) : 3000;
    std::unique_ptr<Program> program;  // these two outlive the try block, for the report
    std::unique_ptr<Console> game;
    try {
        std::ifstream file(TEST_ROM, std::ios::binary);
        const std::optional<Assets> assets = loadAssets({std::istreambuf_iterator<char>(file), {}});
        if (!assets) {
            printf("the ROM can't be read\n");
            return 1;
        }
        program = std::make_unique<Program>(DECOMP_FOLDER "build/roadrash64.elf", DECOMP_FOLDER "symbols/names.txt");
        game = std::make_unique<Console>(*program, TEST_ROM);
        Comparison comparison(*program, *game, *assets);
        comparison.compareRace(frames);  // first, as this also loads the original's animations
        printf("the race is over\n");
        comparison.compareAnimations();
        printf("all animations done\n");
        comparison.compareMadeUp(2000);
        return comparison.report();
    } catch (const std::exception& error) {
        printf("STOPPED: %s\n%s", error.what(), game ? game->crashReport().c_str() : "");
        return 1;
    }
}
