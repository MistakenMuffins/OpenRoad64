// Where every part of a posed body is, for pointing at it.
#pragma once

#include <array>
#include <optional>
#include <span>
#include <vector>

#include "assets/model.hpp"
#include "render/scene.hpp"
#include "world_editor/editor_camera.hpp"

class PosedBody {
public:
    PosedBody() = default;
    // `bones` as for addPoses(). The body stands at `position`.
    PosedBody(const Model& model, std::span<const BonePose> bones, const Vec3f& position, const Quat& rotation);

    // Bones are numbered as in RIDER_BONE_NAMES.
    Vec3f placeOf(std::size_t bone, const Vec3f& point_at_rest) const;
    Quat rotationOf(std::size_t bone) const { return m_bones.at(bone + 1).rotation; }

    struct Face {
        std::size_t bone = 0;
        std::array<Vec3f, 3> corners;
    };
    const std::vector<Face>& faces() const { return m_faces; }
    std::optional<std::size_t> boneAt(const ViewRay& ray) const;

private:
    std::vector<BonePose> m_bones;  // where they are now, the whole body's first
    std::vector<Face> m_faces;
};
