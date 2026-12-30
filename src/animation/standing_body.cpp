#include "standing_body.hpp"

#include <cmath>

#include "game/core/numbers.hpp"

namespace {

constexpr std::size_t TORSO = 0, NECK = 5, HEAD = 6, THIGH = 7, LOWER_LEG = 8;
constexpr float CENTIMETRES = 100;

Vec3f middleOf(const DetailLevel& level, int bone) {
    Vec3f sum;
    int count = 0;
    for (const ModelPart& part : level.parts) {
        for (std::uint32_t i = 0; part.bone == bone && i < part.index_count; i++) {
            sum = RR_vec3Add(sum, placeAtRest(level, bone, level.vertices[level.indices[part.first_index + i]].position));
            count++;
        }
    }
    return count > 0 ? RR_vec3Scale(sum, 1 / static_cast<float>(count)) : sum;
}

// Where each limb points: to the next joint, or for the last ones to their own middle.
std::array<Vec3f, RIDER_BONE_COUNT> limbsOf(const Model& model, const Joints& joints) {
    std::array<Vec3f, RIDER_BONE_COUNT> limbs;
    for (std::size_t bone = 0; bone < limbs.size(); bone++) {
        limbs[bone] = RR_vec3Sub(middleOf(model.levels.front(), static_cast<int>(bone) + 1), joints[bone]);
    }
    for (std::size_t bone = 1; bone < limbs.size(); bone++) {
        if (const auto parent = static_cast<std::size_t>(RIDER_PARENTS[bone]); parent != TORSO) {
            limbs[parent] = RR_vec3Sub(joints[bone], joints[parent]);
        }
    }
    limbs[TORSO] = RR_vec3Sub(joints[NECK], joints[TORSO]);
    return limbs;
}

// The shortest turn from one direction to another.
Quat turnBetween(const Vec3f& from, const Vec3f& to) {
    const Vec3f axis = RR_vec3Cross(from, to);
    const float across = RR_vec3Length(axis);
    constexpr float ALONG = 1e-5f;
    return across > ALONG ? RR_quatFromAxisAngle(RR_vec3Scale(axis, 1 / across), std::atan2(across, RR_vec3Dot(from, to))) : Quat();
}

}  // namespace

StandingBody::StandingBody(const Model& rider, const Joints& rider_joints, const Model& person, const Joints& person_joints) : m_from(person_joints), m_to(rider_joints) {
    for (const Model* const model : {&rider, &person}) {
        if (model->levels.empty() || model->levels.front().bones.size() <= RIDER_BONE_COUNT) {
            return;
        }
    }
    m_is_known = true;
    const std::array<Vec3f, RIDER_BONE_COUNT> own = limbsOf(rider, m_to), wanted = limbsOf(person, m_from);
    for (std::size_t bone = 0; bone < m_turns.size(); bone++) {
        m_turns[bone] = bone == NECK || bone == HEAD ? Quat() : turnBetween(own[bone], wanted[bone]);
    }
    const auto legOf = [](const std::array<Vec3f, RIDER_BONE_COUNT>& limbs) { return RR_vec3Length(limbs[THIGH]) + 2 * RR_vec3Length(limbs[LOWER_LEG]); };
    m_higher = (legOf(own) - legOf(wanted)) * CENTIMETRES;
}

void StandingBody::change(std::span<BonePose, RIDER_BONE_COUNT> bones) const {
    if (!m_is_known) {
        return;
    }
    // Each bone's pose is counted from the bone that it hangs on.
    for (std::size_t bone = 0; bone < bones.size(); bone++) {
        const auto [position, rotation] = bones[bone];
        const Quat turned = RR_quatMul(rotation, m_turns[bone]);
        const Vec3f joint = RR_vec3Scale(m_to[bone], CENTIMETRES);
        if (bone == TORSO) {
            const Vec3f hips = RR_vec3Add(RR_quatRotate(rotation, RR_vec3Scale(m_from[bone], CENTIMETRES)), position);
            bones[bone].rotation = turned;
            bones[bone].position = RR_vec3Sub(RR_vec3Add(hips, RR_quatRotate(rotation, {0, 0, m_higher})), RR_quatRotate(turned, joint));
        } else {
            const Quat& parent = m_turns[static_cast<std::size_t>(RIDER_PARENTS[bone])];
            bones[bone].rotation = RR_quatMul({-parent.x, -parent.y, -parent.z, parent.w}, turned);
            bones[bone].position = RR_vec3Sub(joint, RR_quatRotate(bones[bone].rotation, joint));
        }
    }
}
