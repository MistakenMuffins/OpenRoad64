// Writes a .glb file: an object, whose triangles are sorted by their materials, or several. The same corner is only written once.
#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

#include "game/core/vec.hpp"

struct GlbCorner {
    Vec3f place;  // as glTF has it: +Z is ahead, +X to the left and +Y up
    float u = 0, v = 0;
    std::array<std::uint8_t, 4> color = {255, 255, 255, 255};  // as it is seen on the screen
    bool operator==(const GlbCorner& other) const {
        return place.x == other.place.x && place.y == other.place.y && place.z == other.place.z && u == other.u && v == other.v && color == other.color;
    }
};

enum class GlbAlpha : std::uint8_t { SOLID, CUT_OUT, SEE_THROUGH };

struct GlbMaterial {
    std::string name;
    std::string picture;  // a name that addPicture() got. Empty: plain white
    GlbAlpha alpha = GlbAlpha::SOLID;
    bool has_back = false;  // is seen from both sides
    auto operator<=>(const GlbMaterial&) const = default;
};

class GlbWriter {
public:
    explicit GlbWriter(bool has_colors) : m_has_colors(has_colors) {}

    bool hasPicture(const std::string& name) const { return m_pictures.contains(name); }
    void addPicture(const std::string& name, std::string png) { m_pictures.emplace(name, std::move(png)); }
    // Counterclockwise seen from the front.
    void addTriangle(const GlbMaterial& material, const std::array<GlbCorner, 3>& corners);

    template <typename Use>
    void forEach(Use use) const {
        for (const auto& [material, mesh] : m_meshes) {
            for (std::size_t i = 0; i + 2 < mesh.indices.size(); i += 3) {
                use(material, std::array<GlbCorner, 3>{mesh.corners[mesh.indices[i]], mesh.corners[mesh.indices[i + 1]], mesh.corners[mesh.indices[i + 2]]});
            }
        }
    }

    bool empty() const { return m_meshes.empty(); }
    std::size_t triangleCount() const;
    std::size_t materialCount() const { return m_meshes.size(); }
    std::string write(const std::string& object_name) const;
    // By the objects' names. Their pictures of the same name are the same.
    static std::string writeAll(const std::map<std::string, GlbWriter>& objects);

private:
    struct Object {
        const std::string& name;
        const GlbWriter& triangles;
    };
    static std::string write(std::span<const Object> objects);

    struct CornerHash {
        std::size_t operator()(const GlbCorner& corner) const;
    };
    struct Mesh {
        std::vector<GlbCorner> corners;
        std::vector<std::uint32_t> indices;
        std::unordered_map<GlbCorner, std::uint32_t, CornerHash> known;
    };

    bool m_has_colors;
    std::map<GlbMaterial, Mesh> m_meshes;
    std::map<std::string, std::string> m_pictures;
};
