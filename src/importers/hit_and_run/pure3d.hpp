// Reads Pure3D files (.p3d): chunks inside of chunks, each with a number for its kind. The triangles are as the GameCube's
// graphics chip wants them. Everything is checked against the file's end; what is wrong throws an ImportProblem.
#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "game/core/vec.hpp"

using Bytes = std::span<const std::uint8_t>;

namespace p3d {

enum Kind : std::uint32_t {
    MESH = 0x10000,
    SKIN = 0x10001,
    MESH_PART = 0x10002,
    SKIN_JOINTS = 0x1000D,
    SHADER = 0x11000,
    SHADER_TEXTURE = 0x11002,
    SHADER_NUMBER = 0x11003,
    TEXTURE = 0x19000,
    TEXTURE_PICTURE = 0x19001,
    TEXTURE_DATA = 0x19002,
    SKELETON = 0x4500,
    JOINT = 0x4501,
    COMPOSITE = 0x4512,
    COMPOSITE_SKINS = 0x4513,
    COMPOSITE_PROPS = 0x4514,
    COMPOSITE_PROP = 0x4516,
    SCENE_BRANCH = 0x120102,
    SCENE_PLACE = 0x120103,
    SCENE_DRAWN = 0x120107,
    ROAD_PIECE = 0x3000002,
    ROAD = 0x3000003,
    CROSSING = 0x3000004,
    LOCATOR = 0x3000005,
    ROAD_SHAPE = 0x3000009,
    SURFACE_KINDS = 0x300000E,
    FENCE = 0x3000000,
    BEHAVIOR = 0x3000600,
    STATIC_WORLD = 0x3F00000,
    STATIC_SOLIDS = 0x3F00001,
    BREAKABLES = 0x3F00002,
    GROUND = 0x3F00003,
    FENCES = 0x3F00007,
    MOVABLES = 0x3F00008,
    PLACED_THINGS = 0x3F00009,
    STATIC_THINGS = 0x3F0000A,
    ANIMATED_THINGS = 0x3F0000E,
    ANIMATED_THING = 0x3F00010,
    SOLID = 0x7010001,
    SOLID_BALL = 0x7010002,
    SOLID_CYLINDER = 0x7010003,
    SOLID_BOX = 0x7010004,
    SOLID_VECTOR = 0x7010007,
};

struct Chunk {
    std::uint32_t kind = 0;
    Bytes data;
    std::vector<Chunk> parts;

    const Chunk* find(std::uint32_t wanted) const;
};

// One value after the other.
class Reader {
public:
    explicit Reader(Bytes bytes) : m_bytes(bytes) {}
    std::uint8_t u8() { return take(1)[0]; }
    std::uint16_t u16();
    std::uint32_t u32();
    float f32();
    Vec3f vec();
    std::string name();
    Bytes take(std::size_t count);
    std::size_t left() const { return m_bytes.size() - m_at; }

private:
    Bytes m_bytes;
    std::size_t m_at = 0;
};

class File {
public:
    explicit File(std::vector<std::uint8_t> packed);
    File(File&&) = default;
    const std::vector<Chunk>& chunks() const { return m_chunks; }

private:
    std::vector<std::uint8_t> m_bytes;
    std::vector<Chunk> m_chunks;  // into m_bytes
};

struct Corner {
    Vec3f place;
    float u = 0, v = 0;
    std::array<std::uint8_t, 4> color = {255, 255, 255, 255};
};

// Which joints of the skeleton hold a corner of a skin, and how much each of them does: 1 altogether.
struct Hold {
    std::array<std::uint32_t, 3> joints = {};
    std::array<float, 3> parts = {};
};

struct MeshPart {
    std::string shader;
    std::vector<Corner> corners;
    std::vector<Hold> holds;  // one for each corner. Empty if it isn't a skin
    std::vector<std::array<std::uint32_t, 3>> triangles;
};
// Of a MESH or a SKIN.
std::vector<MeshPart> readMesh(const Chunk& mesh);

// Rows, as the file has them: a place is multiplied from the left.
struct Matrix {
    std::array<std::array<float, 4>, 4> rows = {{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}}};

    Vec3f place(const Vec3f& p) const;
    Vec3f direction(const Vec3f& d) const;
    // First this one, then `outer`.
    Matrix then(const Matrix& outer) const;
    bool isMirrored() const;
};
Matrix readMatrix(Reader& reader);

}  // namespace p3d
