// For all shaders: the data, and how textures are read.
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_buffer_reference_uvec2 : require
#extension GL_EXT_nonuniform_qualifier : require
#extension GL_EXT_samplerless_texture_functions : require

#define ADDRESS_OF(type) type
layout(buffer_reference) readonly buffer Views;
#include "gpu_types.glsl"
layout(buffer_reference, std430, buffer_reference_align = 16) readonly buffer Views { GpuView view; };

layout(push_constant, std430) uniform Draw { GpuDraw draw; };

// The order of the samplers: see TextureStore::makeSamplers.
const uint SAMPLER_SMOOTH = 1u;
const uint SAMPLER_REPEATS = 2u;
const uint SAMPLER_MIPS = 4u;
layout(set = 0, binding = 0) uniform sampler samplers[8];
layout(set = 0, binding = 1) uniform texture2DArray pictures[];
