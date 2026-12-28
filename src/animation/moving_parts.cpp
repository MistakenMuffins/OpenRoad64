#include "moving_parts.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <numbers>
#include <utility>

void moveParts(std::span<BonePose> poses, const Model& model, const PartClock& clock, int phase) {
    for (const PartMotion& motion : model.motions) {
        const std::size_t last = motion.positions.size() - 1;
        const double seconds = clock.seconds + static_cast<double>(motion.seconds) * phase / StandingParts::PHASES;
        const double place = std::fmod(seconds, static_cast<double>(motion.seconds)) / static_cast<double>(motion.seconds) * static_cast<double>(last);
        const std::size_t before = std::min(static_cast<std::size_t>(place), last - 1);
        const auto part = static_cast<float>(place - static_cast<double>(before));
        BonePose& pose = poses[static_cast<std::size_t>(motion.bone)];
        pose.position = RR_vec3Lerp(motion.positions[before], motion.positions[before + 1], part);
        pose.rotation = RR_quatSlerp(part, motion.rotations[before], motion.rotations[before + 1]);
    }
    for (const PartTurn& turn : model.turns) {
        // One radian from one to the next never looks the same, however many blades there are.
        const double angle = (turn.with_wind ? clock.wind_seconds : clock.seconds) * static_cast<double>(turn.speed) + phase;
        BonePose& pose = poses[static_cast<std::size_t>(turn.bone)];
        const auto once = static_cast<float>(std::fmod(angle, 2 * std::numbers::pi));
        pose.rotation = RR_quatMul(RR_quatFromAxisAngle(turn.axis, once), pose.rotation);
    }
}

std::uint32_t addMovingPoses(Scene& scene, const Model& model, const PartClock& clock, int phase) {
    if (!model.movesByItself()) {
        return Instance::AT_REST;
    }
    const std::size_t first = scene.poses.size();
    for (const Bone& bone : model.levels.front().bones) {
        scene.poses.push_back({bone.position, bone.rotation});
    }
    moveParts(std::span(scene.poses).subspan(first), model, clock, phase);
    return static_cast<std::uint32_t>(first);
}

void StandingParts::add(std::size_t instance, const Model& model, const Vec3d& place) {
    if (model.movesByItself()) {
        // By its place, so that it is the same each time.
        const auto metres = static_cast<long long>(std::floor(place.x)) * 5 + static_cast<long long>(std::floor(place.y)) * 3;
        m_moving.push_back({instance, &model, static_cast<int>(((metres % PHASES) + PHASES) % PHASES)});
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
