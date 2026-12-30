// A rider's body that moves like somebody on foot. At rest the models of riders sit and those of people stand, so the same turns of the
// same bones don't suit both: each limb is turned from how it is on the one to how it is on the other.
#pragma once

#include <array>
#include <span>

#include "assets/joints.hpp"
#include "assets/model.hpp"
#include "render/scene.hpp"

class StandingBody {
public:
    StandingBody() = default;  // changes nothing
    StandingBody(const Model& rider, const Joints& rider_joints, const Model& person, const Joints& person_joints);

    // From the pose of somebody on foot to that of the rider's model with the feet as low.
    void change(std::span<BonePose, RIDER_BONE_COUNT> bones) const;

private:
    bool m_is_known = false;
    Joints m_from{}, m_to{};  // the joints of a person, and those of the rider
    std::array<Quat, RIDER_BONE_COUNT> m_turns;  // of each limb at rest, from the rider's to the person's
    float m_higher = 0;  // centimetres that the rider's hips are higher than the person's, because of longer legs
};
