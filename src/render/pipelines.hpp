// The shaders with their settings, made when they are first needed. Only for the renderer's own files.
#pragma once

#include <map>

#include "gpu.hpp"

enum class PipelineKind {
    SOLID,        // models
    CUT_OUT,      // models with holes
    DECAL,        // models on a surface
    SEE_THROUGH,  // models that are mixed with what is behind
    SPRITE,
    BACKGROUND,
    FALLING,      // rain and snow
    BEAM,         // lamps, in the air
    HALO,         // of lamps far away, on the finished picture
    WINDOW_LIGHT,   // of windows far away, in a small picture
    WINDOW_SPREAD,  // that light around them
    WINDOW_GLOW,    // and on the finished picture
    SHADOW_SOLID,    // models in the shadow map, which has only depth
    SHADOW_CUT_OUT,
    FINISH,       // brings the views to the window's size
    HEAT,         // the same for a view with hot air
    OVERLAY,
};

// How the views are drawn. Reversed depth: 1 is near, 0 infinitely far.
constexpr VkFormat VIEW_FORMAT = VK_FORMAT_R8G8B8A8_UNORM;
constexpr VkFormat GLOW_FORMAT = VK_FORMAT_R16G16B16A16_SFLOAT;  // the light of windows is faint before it is spread
constexpr VkFormat DEPTH_FORMAT = VK_FORMAT_D32_SFLOAT;

class Pipelines {
public:
    Pipelines(Gpu& gpu, VkDescriptorSetLayout textures);
    ~Pipelines();
    Pipelines(const Pipelines&) = delete;
    Pipelines& operator=(const Pipelines&) = delete;

    // `format` and `samples` are those of the image that is drawn to.
    VkPipeline get(PipelineKind kind, VkFormat format, VkSampleCountFlagBits samples);
    // All of them have the same.
    VkPipelineLayout layout() const { return m_layout; }

private:
    struct Key {
        PipelineKind kind;
        VkFormat format;
        VkSampleCountFlagBits samples;
        auto operator<=>(const Key&) const = default;
    };
    VkPipeline make(const Key& key);

    Gpu& m_gpu;
    VkPipelineLayout m_layout = VK_NULL_HANDLE;
    std::map<Key, VkPipeline> m_pipelines;
};
