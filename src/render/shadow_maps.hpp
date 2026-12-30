// The pictures of the world as the sun sees it, one for each view, and as the lamps see it: a view's lamps share one, which is
// divided into LAMP_MAPS_ACROSS squared parts. Only for the renderer's own files.
#pragma once

#include <vector>

#include "gpu.hpp"
#include "stores.hpp"

// How the shadows look. A pixel of the map is one block of shadow.
constexpr std::uint32_t SHADOW_MAP_SIZE = 2048;  // pixels
constexpr float SHADOW_BLOCK = 0.15f;            // metres

struct ShadowMap {
    Image image;
    std::uint32_t texture = 0;  // its number for the shaders
};

class ShadowMaps {
public:
    ShadowMaps(Gpu& gpu, TextureStore& textures, const char* name) : m_gpu(gpu), m_textures(textures), m_name(name) {}
    ~ShadowMaps();
    ShadowMaps(const ShadowMaps&) = delete;
    ShadowMaps& operator=(const ShadowMaps&) = delete;

    // `view`: which of a window. Windows are drawn one after the other, so they share the maps.
    ShadowMap get(std::size_t view);
    // When the player doesn't want shadows any more.
    void freeAll();

private:
    Gpu& m_gpu;
    TextureStore& m_textures;
    const char* m_name;
    std::vector<ShadowMap> m_maps;
};
