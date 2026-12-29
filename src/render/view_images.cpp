#include "view_images.hpp"

#include <algorithm>
#include <format>

#include "pipelines.hpp"

namespace {

// Long enough for a window that is only shown now and then, short enough while dragging its border.
constexpr int KEPT_FRAMES = 30;

}  // namespace

ViewImagePool::~ViewImagePool() {
    for (const Entry& entry : m_entries) {
        m_gpu.destroy(entry.images.color);
        m_gpu.destroy(entry.images.color_samples);
        m_gpu.destroy(entry.images.depth);
        m_gpu.destroy(entry.images.depth_samples);
    }
}

ViewImages ViewImagePool::get(std::uint32_t width, std::uint32_t height, VkSampleCountFlagBits samples) {
    for (Entry& entry : m_entries) {
        if (entry.images.width == width && entry.images.height == height && entry.images.samples == samples) {
            entry.unused_frames = 0;
            return entry.images;
        }
    }
    const std::string name = std::format("views {}x{}", width, height);
    ViewImages made = {.width = width, .height = height, .samples = samples};
    try {
        made.color = m_gpu.createImage({.width = width, .height = height, .format = VIEW_FORMAT,
                                        .usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT}, name);
        if (samples != VK_SAMPLE_COUNT_1_BIT) {
            made.color_samples = m_gpu.createImage({.width = width, .height = height, .format = VIEW_FORMAT, .samples = samples,
                                                    .usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSIENT_ATTACHMENT_BIT},
                                                   name + " samples");
        }
        made.depth = m_gpu.createImage({.width = width, .height = height, .format = DEPTH_FORMAT,
                                        .usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT},
                                       name + " depth");
        if (samples != VK_SAMPLE_COUNT_1_BIT) {
            made.depth_samples = m_gpu.createImage({.width = width, .height = height, .format = DEPTH_FORMAT, .samples = samples,
                                                    .usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSIENT_ATTACHMENT_BIT},
                                                   name + " depth samples");
        }
        made.texture = m_textures.addView(made.color.view, width, height);
        made.depth_texture = m_textures.addView(made.depth.view, width, height);
    } catch (...) {
        m_gpu.destroy(made.color);
        m_gpu.destroy(made.color_samples);
        m_gpu.destroy(made.depth);
        m_gpu.destroy(made.depth_samples);
        throw;
    }
    return m_entries.emplace_back(made).images;
}

void ViewImagePool::freeUnused() {
    for (Entry& entry : m_entries) {
        if (++entry.unused_frames > KEPT_FRAMES) {
            free(entry.images);
        }
    }
    std::erase_if(m_entries, [](const Entry& entry) { return entry.unused_frames > KEPT_FRAMES; });
}

void ViewImagePool::free(const ViewImages& images) {
    m_textures.removeView(images.texture);
    m_textures.removeView(images.depth_texture);
    m_gpu.retire([&gpu = m_gpu, images] {
        gpu.destroy(images.color);
        gpu.destroy(images.color_samples);
        gpu.destroy(images.depth);
        gpu.destroy(images.depth_samples);
    });
}
