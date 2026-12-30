#include "fit_model.hpp"

#include <algorithm>
#include <limits>
#include <optional>
#include <vector>

#include "animation.hpp"
#include "game/core/angles.hpp"
#include "model_places.hpp"

namespace {

// From the model into the bone.
Vec3f intoBone(const DetailLevel& level, int bone, Vec3f point) {
    std::vector<int> chain;
    for (; bone != Bone::NONE; bone = level.bones[static_cast<std::size_t>(bone)].parent) {
        chain.push_back(bone);
    }
    for (auto next = chain.rbegin(); next != chain.rend(); ++next) {
        const Bone& on_way = level.bones[static_cast<std::size_t>(*next)];
        const Quat& q = on_way.rotation;
        point = RR_quatRotate({-q.x, -q.y, -q.z, q.w}, RR_vec3Sub(point, on_way.position));
    }
    return point;
}

// The middle of what is at most `height` above the lowest point, and that point's height.
Vec3f footOf(const Model& model, float height) {
    constexpr float FAR_OUT = std::numeric_limits<float>::max();
    Vec2f low = {FAR_OUT, FAR_OUT}, high = {-FAR_OUT, -FAR_OUT};
    const DetailLevel& level = model.levels.front();
    for (const ModelPart& part : level.parts) {
        for (std::uint32_t i = part.first_index; i < part.first_index + part.index_count; i++) {
            const Vec3f point = placeAtRest(level, part.bone, level.vertices[level.indices[i]].position);
            if (point.z <= model.lowest.z + height) {
                low = {std::min(low.x, point.x), std::min(low.y, point.y)};
                high = {std::max(high.x, point.x), std::max(high.y, point.y)};
            }
        }
    }
    return {(low.x + high.x) / 2, (low.y + high.y) / 2, model.lowest.z};
}

}  // namespace

void fitToSkeleton(GlbModel& model, const DetailLevel& original, std::span<const std::string_view> names, int otherwise) {
    DetailLevel& level = model.model.levels.front();
    std::vector<int> goes_to(level.bones.size(), otherwise);
    for (std::size_t bone = 1; bone < level.bones.size(); bone++) {
        const auto name = std::ranges::find(names, std::string_view(model.bone_names[bone]));
        const auto number = static_cast<std::size_t>(name - names.begin()) + 1;
        const bool is_there = name != names.end() && number < original.bones.size();
        goes_to[bone] = is_there ? static_cast<int>(number) : goes_to[static_cast<std::size_t>(level.bones[bone].parent)];
    }
    std::vector<bool> is_done(level.vertices.size());
    for (ModelPart& part : level.parts) {
        const int bone = goes_to[static_cast<std::size_t>(part.bone)];
        for (std::uint32_t i = part.first_index; i < part.first_index + part.index_count; i++) {
            const std::uint32_t corner = level.indices[i];
            if (!is_done[corner]) {  // it belongs to one bone only
                is_done[corner] = true;
                Vec3f& place = level.vertices[corner].position;
                Vec3f& normal = level.vertices[corner].normal;
                const Vec3f tip = intoBone(original, bone, placeAtRest(level, part.bone, RR_vec3Add(place, normal)));
                place = intoBone(original, bone, placeAtRest(level, part.bone, place));
                normal = RR_vec3Sub(tip, place);
                RR_vec3Normalize(normal);
            }
        }
        part.bone = bone;
    }
    level.bones = original.bones;
    model.bone_names.assign(level.bones.size(), "");
    model.model.motions.clear();
    model.model.animations.clear();
    model.model.turns.clear();
    model.model.lights.clear();
    model.model.emitters.clear();
    measureModel(model.model);
}

namespace {

void useSkins(GlbModel& model) {
    constexpr std::pair<std::string_view, SkinPicture> SKINS[] = {{"skin_head", SkinPicture::HEAD}, {"skin_torso", SkinPicture::TORSO}};
    for (ModelPart& part : model.model.levels.front().parts) {
        for (std::size_t i = 0; i < model.materials.size(); i++) {
            for (const auto& [name, skin] : SKINS) {
                part.skin = part.texture == glbTexture(i) && model.materials[i] == name ? skin : part.skin;
            }
        }
    }
}

}  // namespace

void fitPerson(GlbModel& model, const DetailLevel& original) {
    useSkins(model);
    fitToSkeleton(model, original, RIDER_BONE_NAMES, BONE_TORSO);
}

void standLike(Model& model, const Model& original, float front, bool is_vehicle) {
    constexpr float FOOT = 0.3f;  // metres
    const Vec3f whole = {(original.lowest.x + original.highest.x) / 2, (original.lowest.y + original.highest.y) / 2, original.lowest.z};
    Bone& root = model.levels.front().bones.front();
    root.position = is_vehicle ? whole : footOf(original, FOOT);
    root.rotation = RR_quatFromAxisAngle({0, 0, 1}, front * PI / 180);
    // A bike goes around its rear wheel, so that is where its own has to be.
    const auto wheelOf = [](const Model& bike) {
        const DetailLevel& level = bike.levels.front();
        std::optional<Vec3f> rear;
        for (std::size_t bone = 1; bone < level.bones.size(); bone++) {
            const Vec3f place = placeAtRest(level, static_cast<int>(bone), {0, 0, 0});
            if (level.bones[bone].is_wheel && (!rear || place.x < rear->x)) {
                rear = place;
            }
        }
        return rear;
    };
    if (const std::optional<Vec3f> wheel = wheelOf(original), own = wheelOf(model); wheel && own) {
        root.position.x += wheel->x - own->x;
        root.position.y += wheel->y - own->y;
    }
    const auto moveAlong = [&root](Vec3f& place, Vec3f& way) {
        place = RR_vec3Add(root.position, RR_quatRotate(root.rotation, place));
        way = RR_quatRotate(root.rotation, way);
    };
    std::ranges::for_each(model.lights, [&](ObjectLight& light) { moveAlong(light.position, light.way); });
    std::ranges::for_each(model.emitters, [&](ModelEmitter& emitter) { moveAlong(emitter.position, emitter.way); });
    model.front = front;
    measureModel(model);
}
