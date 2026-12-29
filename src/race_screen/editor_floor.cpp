#include "editor_floor.hpp"

#include <cmath>
#include <utility>

EditorFloor::EditorFloor(Renderer& renderer) : m_renderer(renderer) {
    constexpr int SIZE = 64;
    constexpr float HALF = 400;  // metres
    Texture picture;
    picture.width = picture.height = SIZE;
    std::uint32_t noise = 1;
    for (int i = 0; i < SIZE * SIZE; i++) {
        noise = noise * 1664525u + 1013904223u;
        const bool is_line = i / SIZE == 0 || i % SIZE == 0;
        const auto gray = static_cast<std::uint8_t>((is_line ? 120 : 84) + (noise >> 28));
        picture.pixels.insert(picture.pixels.end(), {gray, gray, gray, 255});
    }
    m_picture = renderer.addTexture(picture, "editor floor");
    Mesh mesh;
    for (const auto& [x, y] : {std::pair{-HALF, -HALF}, {HALF, -HALF}, {HALF, HALF}, {-HALF, HALF}}) {
        mesh.vertices.push_back({{x, y, 0}, {0, 0, 1}, x / TILE, y / TILE});
    }
    mesh.indices = {0, 1, 2, 0, 2, 3};
    mesh.parts = {{0, 6, {m_picture, PartPicture::OWN}}};
    m_floor = renderer.addMesh(mesh, "editor floor");
}

EditorFloor::~EditorFloor() {
    m_renderer.remove(m_floor);
    m_renderer.remove(m_picture);
}

Instance EditorFloor::instance(float passed) const {
    Instance floor;
    floor.model = m_floor;
    floor.position.x = -std::fmod(passed, TILE);
    return floor;
}
