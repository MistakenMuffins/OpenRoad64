// The images that views are drawn to before they are brought to a window. Only for the renderer's own files.
#pragma once

#include <cstdint>
#include <vector>

#include "gpu.hpp"
#include "stores.hpp"

struct ViewImages {
    std::uint32_t width = 0, height = 0;
    VkSampleCountFlagBits samples = VK_SAMPLE_COUNT_1_BIT;
    Image color;          // finished: one sample for each pixel
    Image color_samples;  // only with anti-aliasing
    Image depth;          // the same two. With anti-aliasing `depth` is only filled if somebody wants to read it
    Image depth_samples;
    Image window_light;  // with the N64's pixels: the light of windows far away, and what it becomes around them
    Image window_glow;
    std::uint32_t texture = 0, depth_texture = 0;  // the numbers of `color` and `depth`, for the shaders
    std::uint32_t window_light_texture = 0, window_glow_texture = 0;
};

// Windows are drawn one after the other, so those of the same size share their images.
class ViewImagePool {
public:
    ViewImagePool(Gpu& gpu, TextureStore& textures) : m_gpu(gpu), m_textures(textures) {}
    ~ViewImagePool();
    ViewImagePool(const ViewImagePool&) = delete;
    ViewImagePool& operator=(const ViewImagePool&) = delete;

    // Only handles: they stay good for this frame, even if others are made meanwhile.
    ViewImages get(std::uint32_t width, std::uint32_t height, VkSampleCountFlagBits samples);
    // Once a frame: frees those that weren't used for a while, as when a window was resized.
    void freeUnused();

private:
    struct Entry {
        ViewImages images;
        int unused_frames = 0;
    };
    void free(const ViewImages& images);

    Gpu& m_gpu;
    TextureStore& m_textures;
    std::vector<Entry> m_entries;
};
