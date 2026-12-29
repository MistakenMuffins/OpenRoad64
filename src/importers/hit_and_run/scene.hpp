// What the game's models look like, and how they become a .glb file.
//
// The game's axes: x to the right, y up, z ahead. A .glb has x to the left, so x changes its sign and all triangles go round
// the other way.
#pragma once

#include <map>
#include <optional>
#include <string>
#include <vector>

#include "importers/glb_writer.hpp"
#include "pure3d.hpp"

inline Vec3f toGlb(const Vec3f& place) { return {-place.x, place.y, place.z}; }

// The shaders and pictures of some files that belong together.
class SceneLooks {
public:
    // Those of a file come first for that file's own meshes: other files can have others with the same names.
    void add(const p3d::File& file, std::size_t file_number);

    // Null for what only shines, such as the glow of a lamp: that isn't part of an ordinary model.
    std::optional<GlbMaterial> materialOf(const std::string& shader, std::size_t file_number, GlbWriter& glb) const;

private:
    struct Shader {
        std::string picture;
        std::uint32_t blending = 0, cuts_out = 0, has_back = 0;
    };
    struct Look {
        std::string name;  // without two that are the same
        std::string png;
    };
    template <typename T>
    using ByFile = std::map<std::string, std::map<std::size_t, T>>;
    template <typename T>
    static const T* findIn(const ByFile<T>& all, const std::string& name, std::size_t file_number);
    std::string nameFor(const std::string& picture, const std::string& png);

    ByFile<Shader> m_shaders;
    ByFile<Look> m_pictures;
    std::map<std::string, std::string> m_names;  // which PNG has it
};

void addMesh(GlbWriter& glb, const SceneLooks& looks, std::size_t file_number, const p3d::Chunk& mesh, const p3d::Matrix& place);

// Where the meshes of a model of several parts are, in its resting pose.
struct PlacedMesh {
    const p3d::Chunk* mesh;
    p3d::Matrix place;
};
// `chunks` has the skeleton and the meshes, too.
std::vector<PlacedMesh> meshesOf(const p3d::Chunk& composite, const std::vector<p3d::Chunk>& chunks);
