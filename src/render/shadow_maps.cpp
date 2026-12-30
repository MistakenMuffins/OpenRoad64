#include "shadow_maps.hpp"

#include <format>

#include "pipelines.hpp"

ShadowMaps::~ShadowMaps() {
    for (const ShadowMap& map : m_maps) {
        m_gpu.destroy(map.image);
    }
}

ShadowMap ShadowMaps::get(std::size_t view) {
    while (m_maps.size() <= view) {
        ShadowMap made;
        made.image = m_gpu.createImage({.width = SHADOW_MAP_SIZE, .height = SHADOW_MAP_SIZE, .format = DEPTH_FORMAT,
                                        .usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT},
                                       std::format("{} {}", m_name, m_maps.size()));
        try {
            made.texture = m_textures.addView(made.image.view, SHADOW_MAP_SIZE, SHADOW_MAP_SIZE);
        } catch (...) {
            m_gpu.destroy(made.image);
            throw;
        }
        m_maps.push_back(made);
    }
    return m_maps[view];
}

void ShadowMaps::freeAll() {
    for (const ShadowMap& map : m_maps) {
        m_textures.removeView(map.texture);
        m_gpu.retire([&gpu = m_gpu, image = map.image] { gpu.destroy(image); });
    }
    m_maps.clear();
}
