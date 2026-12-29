#include "posed_body.hpp"

PosedBody::PosedBody(const Model& model, std::span<const BonePose> bones, const Vec3f& position, const Quat& rotation) {
    constexpr float CENTIMETRES = 100;
    const DetailLevel& level = model.levels.front();
    const auto put = [](const BonePose& bone, const Vec3f& point) { return RR_vec3Add(bone.position, RR_quatRotate(bone.rotation, point)); };
    for (std::size_t i = 0; i < level.bones.size(); i++) {
        BonePose own = {level.bones[i].position, level.bones[i].rotation};
        if (i > 0 && i <= bones.size()) {
            own = {RR_vec3Scale(bones[i - 1].position, 1 / CENTIMETRES), bones[i - 1].rotation};
        }
        const BonePose parent = level.bones[i].parent == Bone::NONE ? BonePose{position, rotation} : m_bones[static_cast<std::size_t>(level.bones[i].parent)];
        m_bones.push_back({put(parent, own.position), RR_quatNormalize(RR_quatMul(parent.rotation, own.rotation))});
    }
    for (const ModelPart& part : level.parts) {
        const auto bone = static_cast<std::size_t>(part.bone);
        for (std::uint32_t i = part.first_index; bone > 0 && i + 2 < part.first_index + part.index_count; i += 3) {
            Face& face = m_faces.emplace_back(Face{bone - 1, {}});
            for (std::uint32_t corner = 0; corner < 3; corner++) {
                face.corners[corner] = put(m_bones[bone], level.vertices[level.indices[i + corner]].position);
            }
        }
    }
}

Vec3f PosedBody::placeOf(std::size_t bone, const Vec3f& point_at_rest) const {
    const BonePose& place = m_bones.at(bone + 1);
    return RR_vec3Add(place.position, RR_quatRotate(place.rotation, point_at_rest));
}

std::optional<std::size_t> PosedBody::boneAt(const ViewRay& ray) const {
    std::optional<std::size_t> found;
    float nearest = 1e9f;
    for (const Face& face : m_faces) {
        const Vec3f ab = RR_vec3Sub(face.corners[1], face.corners[0]), ac = RR_vec3Sub(face.corners[2], face.corners[0]);
        const Vec3f across = RR_vec3Cross(ray.direction, ac);
        const float facing = RR_vec3Dot(ab, across);
        if (facing < 1e-9f) {
            continue;  // seen from behind
        }
        const Vec3f from_a = RR_vec3Sub(ray.from, face.corners[0]), up = RR_vec3Cross(from_a, ab);
        const float u = RR_vec3Dot(from_a, across) / facing, v = RR_vec3Dot(ray.direction, up) / facing, distance = RR_vec3Dot(ac, up) / facing;
        if (u >= 0 && v >= 0 && u + v <= 1 && distance > 0 && distance < nearest) {
            nearest = distance;
            found = face.bone;
        }
    }
    return found;
}
