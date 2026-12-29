// The gray floor of the editors that show only one thing: large tiles of four metres.
#pragma once

#include "render/renderer.hpp"

class EditorFloor {
public:
    static constexpr float TILE = 4;  // metres

    explicit EditorFloor(Renderer& renderer);
    ~EditorFloor();
    EditorFloor(const EditorFloor&) = delete;
    EditorFloor& operator=(const EditorFloor&) = delete;

    // `passed`: how far it has moved backwards along x, for something that rides on the spot.
    Instance instance(float passed = 0) const;

private:
    Renderer& m_renderer;
    TextureId m_picture;
    ModelId m_floor;
};
