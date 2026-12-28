#include "glow_outline.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <tuple>

namespace {

constexpr float THINNEST = 0.03f;  // metres

// Corners at the same place go the same way, so that the rim has no holes.
std::vector<Vec3f> waysOut(const Model& model, const std::vector<Vec3f>& places) {
    using Key = std::tuple<int, int, int>;
    const auto keyOf = [](const Vec3f& place) {
        const auto part = [](float value) { return static_cast<int>(std::lround(value * 1000)); };
        return Key{part(place.x), part(place.y), part(place.z)};
    };
    const DetailLevel& level = model.levels.front();
    std::map<Key, Vec3f> sums;
    for (std::size_t i = 0; i + 2 < level.indices.size(); i += 3) {
        const Vec3f &a = places[level.indices[i]], &b = places[level.indices[i + 1]], &c = places[level.indices[i + 2]];
        Vec3f normal = RR_vec3Cross(RR_vec3Sub(b, a), RR_vec3Sub(c, a));
        if (RR_vec3Normalize(normal) > 0) {
            for (const Vec3f& corner : {a, b, c}) {
                Vec3f& sum = sums[keyOf(corner)];
                sum = RR_vec3Add(sum, normal);
            }
        }
    }
    // A thin sign has a front and a back, which cancel each other: that one grows from its middle.
    const Vec3f middle = RR_vec3Scale(RR_vec3Add(model.lowest, model.highest), 0.5f);
    std::vector<Vec3f> ways;
    for (const Vec3f& place : places) {
        Vec3f way = sums[keyOf(place)];
        Vec3f from_middle = RR_vec3Sub(place, middle);
        RR_vec3Normalize(from_middle);
        if (RR_vec3Length(way) < 0.5f) {
            way = from_middle;
        }
        RR_vec3Normalize(way);
        ways.push_back(way);
    }
    return ways;
}

}  // namespace

GlowOutlines::~GlowOutlines() {
    for (const auto& [key, id] : m_hulls) {
        m_drawing.renderer->remove(id);
    }
    for (const auto& [key, id] : m_blacks) {
        if (id) {
            m_drawing.renderer->remove(id);
        }
    }
}

TextureId GlowOutlines::blackOf(const TextId& picture) {
    const auto [found, is_new] = m_blacks.try_emplace(picture);
    const Texture* const original = m_drawing.assets.textures.find(picture);
    if (is_new) {
        Texture black;
        black.width = black.height = 1;
        black.pixels = {0, 0, 0, 255};
        if (original != nullptr && original->draw_mode != DrawMode::SOLID) {
            black = *original;
            for (std::size_t i = 0; i < black.pixels.size(); i++) {
                black.pixels[i] = i % 4 == 3 ? black.pixels[i] : 0;
            }
        }
        found->second = m_drawing.renderer->addTexture(black, "outline");
    }
    return found->second;
}

ModelId GlowOutlines::hull(const TextId& id, int width, bool is_flat) {
    const auto [found, is_new] = m_hulls.try_emplace({id, width});
    const Model* const model = m_drawing.assets.models.find(id);
    if (!is_new || model == nullptr || model->levels.empty()) {
        return found->second;
    }
    const DetailLevel& level = model->levels.front();
    std::vector<Vec3f> places(level.vertices.size());
    for (const ModelPart& part : level.parts) {
        for (std::uint32_t i = 0; i < part.index_count; i++) {
            const std::uint32_t corner = level.indices[part.first_index + i];
            places[corner] = placeAtRest(level, part.bone, level.vertices[corner].position);
        }
    }
    const float metres = THINNEST * static_cast<float>(1 << width);
    const std::vector<Vec3f> ways = waysOut(*model, places);
    const Vec3f middle = RR_vec3Scale(RR_vec3Add(model->lowest, model->highest), 0.5f);
    const Vec3f half = RR_vec3Sub(model->highest, middle);
    Mesh mesh;
    for (std::size_t i = 0; i < places.size(); i++) {
        Vertex vertex = level.vertices[i];
        if (is_flat) {  // a tree is one picture: it only gets larger
            const auto grown = [&](float Vec3f::*axis) { return middle.*axis + (places[i].*axis - middle.*axis) * (1 + metres / std::max(half.*axis, metres)); };
            vertex.position = {grown(&Vec3f::x), grown(&Vec3f::y), grown(&Vec3f::z)};
        } else {
            vertex.position = RR_vec3Add(places[i], RR_vec3Scale(ways[i], metres));
        }
        mesh.vertices.push_back(vertex);
    }
    mesh.indices = level.indices;
    for (std::size_t i = 0; !is_flat && i + 2 < mesh.indices.size(); i += 3) {
        std::swap(mesh.indices[i + 1], mesh.indices[i + 2]);
    }
    for (const ModelPart& part : level.parts) {
        mesh.parts.push_back({part.first_index, part.index_count, {blackOf(part.texture), PartPicture::OWN}});
    }
    found->second = m_drawing.renderer->addMesh(mesh, "outline");
    return found->second;
}

void GlowOutlines::add(std::vector<Instance>& to, const TextId& model, const Instance& thing, const Vec3f& eye, const Rgba& color) {
    constexpr float WIDE = 0.005f;  // of the distance
    Vec3f away = RR_vec3Sub({static_cast<float>(thing.position.x), static_cast<float>(thing.position.y), static_cast<float>(thing.position.z)}, eye);
    const float distance = RR_vec3Normalize(away);
    const float scale = std::max({thing.scale.x, thing.scale.y, thing.scale.z});
    const int width = std::clamp(static_cast<int>(std::lround(std::log2(distance * WIDE / scale / THINNEST))), 0, WIDTHS - 1);
    Instance rim = thing;
    rim.model = hull(model, width, thing.faces_eye);
    rim.first_pose = Instance::AT_REST;  // the hull is one piece
    if (!rim.model) {
        return;
    }
    const float behind = THINNEST * static_cast<float>(1 << width) * scale;
    rim.position = {thing.position.x + away.x * behind, thing.position.y + away.y * behind, thing.position.z + away.z * behind};
    rim.glow = {color.red, color.green, color.blue, 0};
    rim.ignores_light = true;
    to.push_back(rim);
}
