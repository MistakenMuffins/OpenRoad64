#include "moving_parts.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <numbers>
#include <utility>

namespace {

// `since`: seconds since they began. `phase`: so many eighths of each are over already.
void playMotions(std::span<BonePose> poses, std::span<const PartMotion> motions, double since, int phase) {
    for (const PartMotion& motion : motions) {
        const std::size_t last = motion.positions.size() - 1;
        const double seconds = since + static_cast<double>(motion.seconds) * phase / StandingParts::PHASES;
        const double place = std::fmod(seconds, static_cast<double>(motion.seconds)) / static_cast<double>(motion.seconds) * static_cast<double>(last);
        const std::size_t before = std::min(static_cast<std::size_t>(place), last - 1);
        const auto part = static_cast<float>(place - static_cast<double>(before));
        BonePose& pose = poses[static_cast<std::size_t>(motion.bone)];
        pose.position = RR_vec3Lerp(motion.positions[before], motion.positions[before + 1], part);
        pose.rotation = RR_quatSlerp(part, motion.rotations[before], motion.rotations[before + 1]);
    }
}

void turnParts(std::span<BonePose> poses, const Model& model, const PartClock& clock, int phase) {
    for (const PartTurn& turn : model.turns) {
        // One radian from one to the next never looks the same, however many blades there are.
        const double angle = (turn.with_wind ? clock.wind_seconds : clock.seconds) * static_cast<double>(turn.speed) + phase;
        BonePose& pose = poses[static_cast<std::size_t>(turn.bone)];
        const auto once = static_cast<float>(std::fmod(angle, 2 * std::numbers::pi));
        pose.rotation = RR_quatMul(RR_quatFromAxisAngle(turn.axis, once), pose.rotation);
    }
}

std::uint32_t addPosesAtRest(Scene& scene, const Model& model) {
    const std::size_t first = scene.poses.size();
    for (const Bone& bone : model.levels.front().bones) {
        scene.poses.push_back({bone.position, bone.rotation});
    }
    return static_cast<std::uint32_t>(first);
}

}  // namespace

void moveParts(std::span<BonePose> poses, const Model& model, const PartClock& clock, int phase) {
    playMotions(poses, model.motions, clock.seconds, phase);
    turnParts(poses, model, clock, phase);
}

std::uint32_t addMovingPoses(Scene& scene, const Model& model, const PartClock& clock, int phase) {
    if (!model.movesByItself()) {
        return Instance::AT_REST;
    }
    const std::uint32_t first = addPosesAtRest(scene, model);
    moveParts(std::span(scene.poses).subspan(first), model, clock, phase);
    return first;
}

std::uint32_t addAnimatedPoses(Scene& scene, const Model& model, std::string_view name, double seconds, const PartClock& clock, int phase, bool stays) {
    const auto named = std::ranges::find(model.animations, name, &NamedMotion::name);
    if (named == model.animations.end()) {
        return addMovingPoses(scene, model, clock, phase);
    }
    const std::uint32_t first = addPosesAtRest(scene, model);
    const std::span<BonePose> poses = std::span(scene.poses).subspan(first);
    if (stays && !named->motions.empty()) {
        constexpr double ALMOST = 0.99999;  // at the very end it would begin again
        const float length = std::ranges::max(named->motions, {}, &PartMotion::seconds).seconds;
        seconds = std::min(seconds, static_cast<double>(length) * ALMOST);
    }
    playMotions(poses, named->motions, std::max(seconds, 0.0), 0);
    turnParts(poses, model, clock, phase);
    return first;
}

PartMove partNow(const Model& model, int bone, const PartClock& clock, int phase) {
    if (bone <= 0 || !model.movesByItself() || static_cast<std::size_t>(bone) >= model.levels.front().bones.size()) {
        return {};
    }
    const std::vector<Bone>& bones = model.levels.front().bones;
    std::vector<BonePose> poses;
    for (const Bone& each : bones) {
        poses.push_back({each.position, each.rotation});
    }
    moveParts(poses, model, clock, phase);
    PartMove rest, now;
    for (int i = bone; i != Bone::NONE; i = bones[static_cast<std::size_t>(i)].parent) {
        const auto add = [](PartMove& inner, const Vec3f& position, const Quat& rotation) {
            inner = {RR_vec3Add(RR_quatRotate(rotation, inner.position), position), RR_quatMul(rotation, inner.rotation)};
        };
        const auto number = static_cast<std::size_t>(i);
        add(rest, bones[number].position, bones[number].rotation);
        add(now, poses[number].position, poses[number].rotation);
    }
    PartMove move;
    move.rotation = RR_quatMul(now.rotation, {-rest.rotation.x, -rest.rotation.y, -rest.rotation.z, rest.rotation.w});
    move.position = RR_vec3Sub(now.position, RR_quatRotate(move.rotation, rest.position));
    return move;
}

int StandingParts::phaseAt(const Vec3d& place) {
    const auto metres = static_cast<long long>(std::floor(place.x)) * 5 + static_cast<long long>(std::floor(place.y)) * 3;
    return static_cast<int>(((metres % PHASES) + PHASES) % PHASES);
}

void StandingParts::add(std::size_t instance, const Model& model, const Vec3d& place) {
    if (model.movesByItself()) {
        m_moving.push_back({instance, &model, phaseAt(place)});
    }
}

void StandingParts::pose(Scene& scene, const PartClock& clock) const {
    scene.poses.clear();
    std::map<std::pair<const Model*, int>, std::uint32_t> done;
    for (const Moving& thing : m_moving) {
        const auto [first, is_new] = done.try_emplace({thing.model, thing.phase});
        if (is_new) {
            first->second = addMovingPoses(scene, *thing.model, clock, thing.phase);
        }
        scene.instances[thing.instance].first_pose = first->second;
    }
}
