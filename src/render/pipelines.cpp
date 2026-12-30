#include "pipelines.hpp"

#include <array>
#include <cstddef>
#include <span>

#include "gpu_types.hpp"

namespace {

// Compiled by CMake, see CMakeLists.txt.
constexpr std::uint32_t MODEL_VERT[] = {
#include "model.vert.inc"
};
constexpr std::uint32_t MODEL_FRAG[] = {
#include "model.frag.inc"
};
constexpr std::uint32_t SHADOW_FRAG[] = {
#include "shadow.frag.inc"
};
constexpr std::uint32_t SPRITE_VERT[] = {
#include "sprite.vert.inc"
};
constexpr std::uint32_t SPRITE_FRAG[] = {
#include "sprite.frag.inc"
};
constexpr std::uint32_t BACKGROUND_VERT[] = {
#include "background.vert.inc"
};
constexpr std::uint32_t BACKGROUND_FRAG[] = {
#include "background.frag.inc"
};
constexpr std::uint32_t FALLING_VERT[] = {
#include "falling.vert.inc"
};
constexpr std::uint32_t FALLING_FRAG[] = {
#include "falling.frag.inc"
};
constexpr std::uint32_t BEAM_VERT[] = {
#include "beam.vert.inc"
};
constexpr std::uint32_t BEAM_FRAG[] = {
#include "beam.frag.inc"
};
constexpr std::uint32_t HALO_VERT[] = {
#include "halo.vert.inc"
};
constexpr std::uint32_t HALO_FRAG[] = {
#include "halo.frag.inc"
};
constexpr std::uint32_t WINDOW_LIGHT_FRAG[] = {
#include "window_light.frag.inc"
};
constexpr std::uint32_t WINDOW_SPREAD_FRAG[] = {
#include "window_spread.frag.inc"
};
constexpr std::uint32_t WINDOW_GLOW_FRAG[] = {
#include "window_glow.frag.inc"
};
constexpr std::uint32_t FINISH_VERT[] = {
#include "finish.vert.inc"
};
constexpr std::uint32_t FINISH_FRAG[] = {
#include "finish.frag.inc"
};
constexpr std::uint32_t HEAT_FRAG[] = {
#include "heat.frag.inc"
};
constexpr std::uint32_t OVERLAY_VERT[] = {
#include "overlay.vert.inc"
};
constexpr std::uint32_t OVERLAY_FRAG[] = {
#include "overlay.frag.inc"
};

// ALPHA_USE in model.frag.
constexpr std::int32_t ALPHA_SOLID = 0;
constexpr std::int32_t ALPHA_CUT_OUT = 1;
constexpr std::int32_t ALPHA_CUT_OUT_SMOOTH = 2;
constexpr std::int32_t ALPHA_SEE_THROUGH = 3;

// Something on a surface must win against it. Two things make that hard: the depths of two flat
// things with different corners differ in the last bits, by a part of the distance; and corners are
// moved to 1/256 of a pixel, which matters most where the surface is seen at a flat angle.
constexpr float DECAL_NEARER = 0.0002f;   // of the distance
constexpr float DECAL_SLOPE = 1 / 64.0f;  // how far the depth changes over this part of a pixel. Above 0 is nearer

constexpr float SHADOW_SLOPE = -2.5f;  // the shadow map's surfaces lie a little further from the sun, or they would hide themselves

struct Shape {
    const char* name;
    std::span<const std::uint32_t> vertex;
    std::span<const std::uint32_t> fragment;
    std::int32_t alpha_use = ALPHA_SOLID;
    bool only_fronts = false;
    bool tests_depth = false;
    bool writes_depth = false;
    bool is_mixed = false;  // by alpha
    bool is_decal = false;
    bool is_shadow = false;
    bool is_added = false;  // with is_mixed: light, which hides nothing
};

Shape shapeOf(PipelineKind kind, bool is_smooth) {
    switch (kind) {
        case PipelineKind::SOLID:
            return {.name = "solid models", .vertex = MODEL_VERT, .fragment = MODEL_FRAG, .only_fronts = true, .tests_depth = true, .writes_depth = true};
        case PipelineKind::CUT_OUT:
            return {.name = "cut-out models", .vertex = MODEL_VERT, .fragment = MODEL_FRAG, .alpha_use = is_smooth ? ALPHA_CUT_OUT_SMOOTH : ALPHA_CUT_OUT,
                    .only_fronts = true, .tests_depth = true, .writes_depth = true, .is_mixed = !is_smooth};
        case PipelineKind::DECAL:
            return {.name = "decals", .vertex = MODEL_VERT, .fragment = MODEL_FRAG, .alpha_use = ALPHA_SEE_THROUGH,
                    .only_fronts = true, .tests_depth = true, .is_mixed = true, .is_decal = true};
        case PipelineKind::SEE_THROUGH:
            return {.name = "see-through models", .vertex = MODEL_VERT, .fragment = MODEL_FRAG, .alpha_use = ALPHA_SEE_THROUGH,
                    .only_fronts = true, .tests_depth = true, .is_mixed = true};
        case PipelineKind::SPRITE:
            return {.name = "sprites", .vertex = SPRITE_VERT, .fragment = SPRITE_FRAG, .alpha_use = ALPHA_SEE_THROUGH, .tests_depth = true, .is_mixed = true};
        case PipelineKind::BACKGROUND:
            return {.name = "background", .vertex = BACKGROUND_VERT, .fragment = BACKGROUND_FRAG, .tests_depth = true};
        case PipelineKind::FALLING:
            return {.name = "rain and snow", .vertex = FALLING_VERT, .fragment = FALLING_FRAG, .alpha_use = ALPHA_SEE_THROUGH, .tests_depth = true, .is_mixed = true};
        case PipelineKind::BEAM:
            return {.name = "beams", .vertex = BEAM_VERT, .fragment = BEAM_FRAG, .alpha_use = ALPHA_SEE_THROUGH, .tests_depth = true, .is_mixed = true, .is_added = true};
        case PipelineKind::HALO:
            return {.name = "halos", .vertex = HALO_VERT, .fragment = HALO_FRAG, .is_mixed = true, .is_added = true};
        case PipelineKind::WINDOW_LIGHT:
            return {.name = "light of windows", .vertex = FINISH_VERT, .fragment = WINDOW_LIGHT_FRAG};
        case PipelineKind::WINDOW_SPREAD:
            return {.name = "spread light of windows", .vertex = FINISH_VERT, .fragment = WINDOW_SPREAD_FRAG};
        case PipelineKind::WINDOW_GLOW:
            return {.name = "glow of windows", .vertex = FINISH_VERT, .fragment = WINDOW_GLOW_FRAG, .is_mixed = true, .is_added = true};
        case PipelineKind::SHADOW_SOLID:
            return {.name = "shadows of solid models", .vertex = MODEL_VERT, .fragment = SHADOW_FRAG, .tests_depth = true, .writes_depth = true, .is_shadow = true};
        case PipelineKind::SHADOW_CUT_OUT:
            return {.name = "shadows of cut-out models", .vertex = MODEL_VERT, .fragment = SHADOW_FRAG, .alpha_use = ALPHA_CUT_OUT,
                    .tests_depth = true, .writes_depth = true, .is_shadow = true};
        case PipelineKind::FINISH:
            return {.name = "finish", .vertex = FINISH_VERT, .fragment = FINISH_FRAG};
        case PipelineKind::HEAT:
            return {.name = "hot air", .vertex = FINISH_VERT, .fragment = HEAT_FRAG};
        case PipelineKind::OVERLAY:
            break;
    }
    return {.name = "overlay", .vertex = OVERLAY_VERT, .fragment = OVERLAY_FRAG, .is_mixed = true};
}

VkShaderModule makeShader(Gpu& gpu, std::span<const std::uint32_t> code) {
    const VkShaderModuleCreateInfo info = {
        .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
        .codeSize = code.size_bytes(),
        .pCode = code.data(),
    };
    VkShaderModule shader = VK_NULL_HANDLE;
    require(gpu.vk.CreateShaderModule(gpu.device, &info, nullptr, &shader), "CreateShaderModule");
    return shader;
}

VkPipelineRasterizationStateCreateInfo rasterizationOf(const Shape& shape) {
    return {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
        .cullMode = static_cast<VkCullModeFlags>(shape.only_fronts ? VK_CULL_MODE_BACK_BIT : VK_CULL_MODE_NONE),
        .frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE,
        .depthBiasEnable = shape.is_decal || shape.is_shadow,
        .depthBiasSlopeFactor = shape.is_decal ? DECAL_SLOPE : shape.is_shadow ? SHADOW_SLOPE : 0,
        .lineWidth = 1,
    };
}

// Nearer is a larger depth. The same depth wins too: later things cover earlier ones, as on the N64.
VkPipelineDepthStencilStateCreateInfo depthOf(const Shape& shape) {
    return {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO,
        .depthTestEnable = shape.tests_depth,
        .depthWriteEnable = shape.writes_depth,
        .depthCompareOp = VK_COMPARE_OP_GREATER_OR_EQUAL,
    };
}

// The alpha of the views is the light of windows, see model.frag: what covers one takes it away.
VkPipelineColorBlendAttachmentState mixingOf(const Shape& shape) {
    const bool has_coverage = shape.alpha_use == ALPHA_CUT_OUT_SMOOTH;  // its alpha isn't a colour's, and mustn't become a window's
    const VkBlendFactor left = shape.is_added ? VK_BLEND_FACTOR_ONE : has_coverage ? VK_BLEND_FACTOR_ZERO : VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    return {
        .blendEnable = shape.is_mixed || has_coverage,
        .srcColorBlendFactor = has_coverage ? VK_BLEND_FACTOR_ONE : VK_BLEND_FACTOR_SRC_ALPHA,
        .dstColorBlendFactor = left,
        .colorBlendOp = VK_BLEND_OP_ADD,
        .srcAlphaBlendFactor = VK_BLEND_FACTOR_ZERO,
        .dstAlphaBlendFactor = left,
        .alphaBlendOp = VK_BLEND_OP_ADD,
        .colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT,
    };
}

}  // namespace

Pipelines::Pipelines(Gpu& gpu, VkDescriptorSetLayout textures) : m_gpu(gpu) {
    const VkPushConstantRange draw = {VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(GpuDraw)};
    const VkPipelineLayoutCreateInfo info = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
        .setLayoutCount = 1,
        .pSetLayouts = &textures,
        .pushConstantRangeCount = 1,
        .pPushConstantRanges = &draw,
    };
    require(m_gpu.vk.CreatePipelineLayout(m_gpu.device, &info, nullptr, &m_layout), "CreatePipelineLayout");
}

Pipelines::~Pipelines() {
    for (const auto& [key, pipeline] : m_pipelines) {
        m_gpu.vk.DestroyPipeline(m_gpu.device, pipeline, nullptr);
    }
    m_gpu.vk.DestroyPipelineLayout(m_gpu.device, m_layout, nullptr);
}

VkPipeline Pipelines::get(PipelineKind kind, VkFormat format, VkSampleCountFlagBits samples) {
    const Key key = {kind, format, samples};
    const auto found = m_pipelines.find(key);
    if (found != m_pipelines.end()) {
        return found->second;
    }
    const VkPipeline made = make(key);
    m_pipelines.emplace(key, made);
    return made;
}

// Vulkan wants everything about it at once. All that `info` at the end points to lives in here until then.
VkPipeline Pipelines::make(const Key& key) {
    const bool is_smooth = key.samples != VK_SAMPLE_COUNT_1_BIT;
    const Shape shape = shapeOf(key.kind, is_smooth);
    const bool is_in_view = shape.tests_depth;

    struct Constants {
        float nearer;
        std::int32_t alpha_use;
        VkBool32 is_shadow_map;
    };
    const Constants constants = {shape.is_decal ? DECAL_NEARER : 0, shape.alpha_use, shape.is_shadow};
    const VkSpecializationMapEntry entries[3] = {
        {0, offsetof(Constants, nearer), 4}, {1, offsetof(Constants, alpha_use), 4}, {2, offsetof(Constants, is_shadow_map), 4}};
    const VkSpecializationInfo specialization = {3, entries, sizeof(constants), &constants};

    std::array<VkPipelineShaderStageCreateInfo, 2> stages{};
    std::array<VkShaderModule, 2> modules{};
    for (int i = 0; i < 2; i++) {
        modules[i] = makeShader(m_gpu, i == 0 ? shape.vertex : shape.fragment);
        stages[i] = {
            .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
            .stage = i == 0 ? VK_SHADER_STAGE_VERTEX_BIT : VK_SHADER_STAGE_FRAGMENT_BIT,
            .module = modules[i],
            .pName = "main",
            .pSpecializationInfo = &specialization,
        };
    }

    // The shaders fetch the vertices themselves.
    const VkPipelineVertexInputStateCreateInfo vertex_input = {.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    const VkPipelineInputAssemblyStateCreateInfo assembly = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,
        .topology = key.kind == PipelineKind::SPRITE ? VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP : VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,
    };
    const VkPipelineViewportStateCreateInfo viewport = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO,
        .viewportCount = 1,
        .scissorCount = 1,
    };
    const VkPipelineRasterizationStateCreateInfo rasterization = rasterizationOf(shape);
    const VkPipelineMultisampleStateCreateInfo multisample = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO,
        .rasterizationSamples = key.samples,
        .alphaToCoverageEnable = shape.alpha_use == ALPHA_CUT_OUT_SMOOTH,
    };
    const VkPipelineDepthStencilStateCreateInfo depth = depthOf(shape);
    const VkPipelineColorBlendAttachmentState mixing = mixingOf(shape);
    const VkPipelineColorBlendStateCreateInfo blend = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO,
        .attachmentCount = shape.is_shadow ? 0u : 1u,
        .pAttachments = &mixing,
    };
    const VkDynamicState dynamic_states[2] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    const VkPipelineDynamicStateCreateInfo dynamic = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO,
        .dynamicStateCount = 2,
        .pDynamicStates = dynamic_states,
    };
    const VkPipelineRenderingCreateInfo rendering = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO,
        .colorAttachmentCount = shape.is_shadow ? 0u : 1u,
        .pColorAttachmentFormats = &key.format,
        .depthAttachmentFormat = is_in_view ? DEPTH_FORMAT : VK_FORMAT_UNDEFINED,
    };
    const VkGraphicsPipelineCreateInfo info = {
        .sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO,
        .pNext = &rendering,
        .stageCount = 2,
        .pStages = stages.data(),
        .pVertexInputState = &vertex_input,
        .pInputAssemblyState = &assembly,
        .pViewportState = &viewport,
        .pRasterizationState = &rasterization,
        .pMultisampleState = &multisample,
        .pDepthStencilState = &depth,
        .pColorBlendState = &blend,
        .pDynamicState = &dynamic,
        .layout = m_layout,
    };
    VkPipeline pipeline = VK_NULL_HANDLE;
    const VkResult result = m_gpu.vk.CreateGraphicsPipelines(m_gpu.device, VK_NULL_HANDLE, 1, &info, nullptr, &pipeline);
    for (const VkShaderModule module : modules) {
        m_gpu.vk.DestroyShaderModule(m_gpu.device, module, nullptr);
    }
    require(result, "CreateGraphicsPipelines");
    m_gpu.setName(VK_OBJECT_TYPE_PIPELINE, pipeline, shape.name);
    return pipeline;
}
