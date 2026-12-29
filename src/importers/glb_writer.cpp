#include "glb_writer.hpp"

#include <algorithm>
#include <bit>
#include <cmath>

#include "core/json.hpp"

namespace {

constexpr int FLOAT32 = 5126, UINT32 = 5125, UINT16 = 5123;

template <typename T>
void add(std::string& bytes, T value) {
    for (std::size_t i = 0; i < sizeof(T); i++) {
        bytes.push_back(static_cast<char>(value >> (8 * i) & 0xFF));
    }
}
void add(std::string& bytes, float value) { add(bytes, std::bit_cast<std::uint32_t>(value)); }

void pad(std::string& bytes, char with) {
    while (bytes.size() % 4 != 0) {
        bytes.push_back(with);
    }
}

Json number(double value) { return Json{value}; }
Json count(std::size_t value) { return Json{static_cast<double>(value)}; }
Json text(const char* value) { return Json{std::string(value)}; }

// glTF's colours are light.
std::uint16_t lightOf(std::uint8_t shown) {
    const float part = static_cast<float>(shown) / 255;
    return static_cast<std::uint16_t>(std::lround((part <= 0.04045f ? part / 12.92f : std::pow((part + 0.055f) / 1.055f, 2.4f)) * 65535));
}

// The binary part, and the lists that say what is where in it.
struct Blob {
    std::string bytes;
    Json::List views, accessors;

    std::size_t addView(const std::string& data) {
        pad(bytes, 0);
        views.push_back(Json{Json::Object{{"buffer", number(0)}, {"byteOffset", count(bytes.size())}, {"byteLength", count(data.size())}}});
        bytes += data;
        return views.size() - 1;
    }
    std::size_t addColumn(const std::string& data, int component, std::size_t entries, const char* kind, Json::Object more = {}) {
        Json::Object accessor = {{"bufferView", count(addView(data))}, {"componentType", number(component)}, {"count", count(entries)}, {"type", text(kind)}};
        accessor.insert(accessor.end(), more.begin(), more.end());
        accessors.push_back(Json{std::move(accessor)});
        return accessors.size() - 1;
    }
};

}  // namespace

std::size_t GlbWriter::CornerHash::operator()(const GlbCorner& corner) const {
    std::uint64_t hash = 0xCBF29CE484222325;
    const auto mix = [&](std::uint32_t part) { hash = (hash ^ part) * 0x100000001B3; hash ^= hash >> 29; };
    for (const float part : {corner.place.x, corner.place.y, corner.place.z, corner.u, corner.v}) {
        mix(std::bit_cast<std::uint32_t>(part + 0.0f));  // -0 is equal to 0
    }
    mix(std::bit_cast<std::uint32_t>(corner.color));
    return static_cast<std::size_t>(hash);
}

void GlbWriter::addTriangle(const GlbMaterial& material, const std::array<GlbCorner, 3>& corners) {
    const Vec3f normal = RR_vec3Cross(RR_vec3Sub(corners[1].place, corners[0].place), RR_vec3Sub(corners[2].place, corners[0].place));
    if (!(RR_vec3Dot(normal, normal) > 0)) {
        return;  // there is nothing of it to see
    }
    Mesh& mesh = m_meshes[material];
    for (GlbCorner corner : corners) {
        if (!m_has_colors) {
            corner.color = {255, 255, 255, 255};
        }
        const auto [found, is_new] = mesh.known.try_emplace(corner, static_cast<std::uint32_t>(mesh.corners.size()));
        if (is_new) {
            mesh.corners.push_back(corner);
        }
        mesh.indices.push_back(found->second);
    }
}

std::size_t GlbWriter::triangleCount() const {
    std::size_t sum = 0;
    for (const auto& [material, mesh] : m_meshes) {
        sum += mesh.indices.size() / 3;
    }
    return sum;
}

std::string GlbWriter::write(const std::string& object_name) const {
    const Object object = {object_name, *this};
    return write({&object, 1});
}

std::string GlbWriter::writeAll(const std::map<std::string, GlbWriter>& objects) {
    std::vector<Object> list;
    for (const auto& [name, triangles] : objects) {
        list.push_back({name, triangles});
    }
    return write(list);
}

std::string GlbWriter::write(std::span<const Object> objects) {
    Blob blob;
    Json::List nodes, node_numbers, meshes, materials, textures, images;
    std::map<std::string, std::size_t> texture_of;
    std::map<GlbMaterial, std::size_t> material_of;
    for (const Object& object : objects) {
        Json::List primitives;
        for (const auto& [material, mesh] : object.triangles.m_meshes) {
            std::string places, on_picture, colors, indices;
            Vec3f low = mesh.corners.front().place, high = low;
            for (const GlbCorner& corner : mesh.corners) {
                for (float Vec3f::*const part : {&Vec3f::x, &Vec3f::y, &Vec3f::z}) {
                    add(places, corner.place.*part);
                    low.*part = std::min(low.*part, corner.place.*part);
                    high.*part = std::max(high.*part, corner.place.*part);
                }
                add(on_picture, corner.u);
                add(on_picture, corner.v);
                for (std::size_t i = 0; i < 4; i++) {
                    add(colors, i < 3 ? lightOf(corner.color[i]) : std::uint16_t{65535});
                }
            }
            const bool is_small = mesh.corners.size() <= 65535;
            for (const std::uint32_t index : mesh.indices) {
                is_small ? add(indices, static_cast<std::uint16_t>(index)) : add(indices, index);
            }
            const auto listOf = [](const Vec3f& place) { return Json{Json::List{number(place.x), number(place.y), number(place.z)}}; };
            Json::Object attributes = {{"POSITION", count(blob.addColumn(places, FLOAT32, mesh.corners.size(), "VEC3", {{"min", listOf(low)}, {"max", listOf(high)}}))}};
            const auto picture = object.triangles.m_pictures.find(material.picture);
            if (picture != object.triangles.m_pictures.end()) {
                attributes.emplace_back("TEXCOORD_0", count(blob.addColumn(on_picture, FLOAT32, mesh.corners.size(), "VEC2")));
            }
            if (object.triangles.m_has_colors) {
                attributes.emplace_back("COLOR_0", count(blob.addColumn(colors, UINT16, mesh.corners.size(), "VEC4", {{"normalized", Json{true}}})));
            }
            const auto [number_of, is_new_material] = material_of.try_emplace(material, materials.size());
            if (is_new_material) {
                Json::Object look = {{"metallicFactor", number(0)}};
                if (picture != object.triangles.m_pictures.end()) {
                    const auto [texture, is_new] = texture_of.try_emplace(material.picture, textures.size());
                    if (is_new) {
                        images.push_back(Json{Json::Object{{"name", Json{material.picture}}, {"mimeType", text("image/png")}, {"bufferView", count(blob.addView(picture->second))}}});
                        textures.push_back(Json{Json::Object{{"source", count(images.size() - 1)}}});
                    }
                    look.emplace_back("baseColorTexture", Json{Json::Object{{"index", count(texture->second)}}});
                }
                Json::Object described = {{"name", Json{material.name}}, {"pbrMetallicRoughness", Json{std::move(look)}}};
                if (material.alpha != GlbAlpha::SOLID) {
                    described.emplace_back("alphaMode", text(material.alpha == GlbAlpha::CUT_OUT ? "MASK" : "BLEND"));
                }
                if (material.has_back) {
                    described.emplace_back("doubleSided", Json{true});
                }
                materials.push_back(Json{std::move(described)});
            }
            primitives.push_back(Json{Json::Object{{"attributes", Json{std::move(attributes)}},
                                                   {"indices", count(blob.addColumn(indices, is_small ? UINT16 : UINT32, mesh.indices.size(), "SCALAR"))},
                                                   {"material", count(number_of->second)}}});
        }
        node_numbers.push_back(count(nodes.size()));
        nodes.push_back(Json{Json::Object{{"name", Json{object.name}}, {"mesh", count(meshes.size())}}});
        meshes.push_back(Json{Json::Object{{"name", Json{object.name}}, {"primitives", Json{std::move(primitives)}}}});
    }
    pad(blob.bytes, 0);
    Json::Object file = {{"asset", Json{Json::Object{{"version", text("2.0")}}}},
                         {"scene", number(0)},
                         {"scenes", Json{Json::List{Json{Json::Object{{"nodes", Json{std::move(node_numbers)}}}}}}},
                         {"nodes", Json{std::move(nodes)}},
                         {"meshes", Json{std::move(meshes)}},
                         {"materials", Json{std::move(materials)}}};
    if (!images.empty()) {
        file.emplace_back("textures", Json{std::move(textures)});
        file.emplace_back("images", Json{std::move(images)});
    }
    file.emplace_back("accessors", Json{std::move(blob.accessors)});
    file.emplace_back("bufferViews", Json{std::move(blob.views)});
    file.emplace_back("buffers", Json{Json::List{Json{Json::Object{{"byteLength", count(blob.bytes.size())}}}}});
    std::string json = writeJson(Json{std::move(file)});
    pad(json, ' ');

    std::string out = "glTF";
    add(out, std::uint32_t{2});
    add(out, static_cast<std::uint32_t>(28 + json.size() + blob.bytes.size()));
    add(out, static_cast<std::uint32_t>(json.size()));
    out += "JSON" + json;
    add(out, static_cast<std::uint32_t>(blob.bytes.size()));
    out += std::string("BIN\0", 4) + blob.bytes;
    return out;
}
