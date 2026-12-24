// The structs that the shaders read, for C++. Only for the renderer's own files.
#pragma once

#include <vulkan/vulkan.h>

#include <cstdint>

using uint = std::uint32_t;
#define ADDRESS_OF(type) VkDeviceAddress
#include "shaders/gpu_types.glsl"
#undef ADDRESS_OF

static_assert(sizeof(GpuVertex) == 32 && sizeof(GpuInstance) == 80 && sizeof(GpuSprite) == 64 && sizeof(GpuTexture) == 32);
static_assert(sizeof(GpuBone) == 48 && sizeof(GpuCorner) == 32 && sizeof(GpuView) % 8 == 0);
