// What models and the ground have in common in the ROM. Only for the files that convert them.
#pragma once

#include <array>
#include <cmath>
#include <cstdint>

#include "model.hpp"
#include "rom_data.hpp"

inline Vec3f readVec3(RomReader& reader) {
    Vec3f vector;
    vector.x = reader.f32();
    vector.y = reader.f32();
    vector.z = reader.f32();
    return vector;
}

inline Quat readQuat(RomReader& reader) {
    Quat quat;
    quat.x = reader.f32();
    quat.y = reader.f32();
    quat.z = reader.f32();
    quat.w = reader.f32();
    const float length = std::sqrt(quat.x * quat.x + quat.y * quat.y + quat.z * quat.z + quat.w * quat.w);
    if (!(std::abs(length - 1) < 0.01f)) {
        throw DamagedData("something is turned by what is no rotation");
    }
    return quat;
}

// Up to 32 vertices, then the triangles between them.
struct RomMesh {
    static constexpr std::int64_t VERTICES = 8;
    static constexpr std::int64_t VERTEX_SIZE = 16;

    int triangle_count = 0;
    int vertex_count = 0;
    std::int64_t size = 0;  // of all of it

    explicit RomMesh(RomReader reader) {
        triangle_count = reader.u16();
        vertex_count = reader.u16();
        size = reader.u16();
        const std::int64_t vertices_size = reader.u16();
        if (size < VERTICES || vertices_size != vertex_count * VERTEX_SIZE) {
            throw DamagedData("the sizes of a mesh don't fit each other");
        }
    }
};

struct RomVertex {
    std::int16_t x = 0, y = 0, z = 0;
    std::int16_t s = 0, t = 0;            // place in the texture
    std::array<std::uint8_t, 4> extra{};  // of models the normal, of the ground the colour; then 255

    explicit RomVertex(RomReader& reader) {
        x = reader.s16();
        y = reader.s16();
        z = reader.s16();
        reader.skip(2);  // always 0
        s = reader.s16();
        t = reader.s16();
        for (std::uint8_t& value : extra) {
            value = reader.u8();
        }
    }

    // The N64 puts whole numbers in the middle of a pixel, PCs on its edge. Textures are upside down
    // in the ROM and get turned round, so v is too.
    float u(int texture_width) const { return (s / UNITS_PER_PIXEL + 0.5f) / static_cast<float>(texture_width); }
    float v(int texture_height) const { return 1 - (t / UNITS_PER_PIXEL + 0.5f) / static_cast<float>(texture_height); }

private:
    static constexpr float UNITS_PER_PIXEL = 64;  // 5 bits behind the point, and drawn at half size
};

// The corners of a triangle: numbers of vertices, 5 bits each. Seen from the front they go clockwise,
// the wrong way round for a PC.
inline std::array<int, 3> readTriangle(RomReader& reader, int vertex_count) {
    const int packed = reader.u16();
    const std::array corners = {packed >> 10 & 31, packed >> 5 & 31, packed & 31};
    for (const int corner : corners) {
        if (corner >= vertex_count) {
            throw DamagedData("a triangle has a corner that doesn't exist");
        }
    }
    return corners;
}
