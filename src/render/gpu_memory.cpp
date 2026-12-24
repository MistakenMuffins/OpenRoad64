#include <algorithm>

#include "gpu.hpp"

namespace {

constexpr std::uint64_t BLOCK_SIZE = 64 << 20;

}  // namespace

GpuMemory::GpuMemory(const VulkanFunctions& vk, VkPhysicalDevice card, VkDevice device) : m_vk(vk), m_device(device) {
    vk.GetPhysicalDeviceMemoryProperties(card, &m_types);
}

GpuMemory::~GpuMemory() {
    for (const std::unique_ptr<MemoryBlock>& block : m_blocks) {
        if (block->ranges.used() > 0) {
            LOG_ERROR("vulkan", "{} bytes of memory were never freed", block->ranges.used());
        }
        m_vk.FreeMemory(m_device, block->memory, nullptr);
    }
}

// The best kind of memory for the use, of those that are allowed.
std::uint32_t GpuMemory::findType(std::uint32_t allowed, MemoryUse use) const {
    constexpr VkMemoryPropertyFlags CPU = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    VkMemoryPropertyFlags wanted = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
    VkMemoryPropertyFlags needed = 0;
    if (use == MemoryUse::TO_CARD) {
        needed = CPU;
    } else if (use == MemoryUse::FROM_CARD) {
        needed = CPU;
        wanted = VK_MEMORY_PROPERTY_HOST_CACHED_BIT;
    }
    std::uint32_t best = UINT32_MAX;
    int best_score = -1;
    for (std::uint32_t i = 0; i < m_types.memoryTypeCount; i++) {
        const VkMemoryType& type = m_types.memoryTypes[i];
        if ((allowed >> i & 1) == 0 || (type.propertyFlags & needed) != needed) {
            continue;
        }
        int score = (type.propertyFlags & wanted) == wanted ? 2 : 0;
        // Older cards let the CPU see only 256 MB of theirs, which others need more.
        constexpr std::uint64_t SMALL_HEAP = 300 << 20;
        if (use == MemoryUse::TO_CARD && score > 0 && m_types.memoryHeaps[type.heapIndex].size < SMALL_HEAP) {
            score = 0;
        }
        // Not taking what the CPU can see when it doesn't need to.
        if (use == MemoryUse::CARD && (type.propertyFlags & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT) == 0) {
            score++;
        }
        if (score > best_score) {
            best_score = score;
            best = i;
        }
    }
    if (best == UINT32_MAX) {
        throw VulkanError(VK_ERROR_OUT_OF_DEVICE_MEMORY, "no memory of the right kind");
    }
    return best;
}

Allocation GpuMemory::allocate(const VkMemoryRequirements& needs, MemoryUse use, bool is_image) {
    const std::uint32_t type = findType(needs.memoryTypeBits, use);
    for (const std::unique_ptr<MemoryBlock>& block : m_blocks) {
        if (block->type == type && block->is_for_images == is_image) {
            const std::uint64_t offset = block->ranges.allocate(needs.size, needs.alignment);
            if (offset != RangeAllocator::NO_SPACE) {
                return {block.get(), offset, needs.size};
            }
        }
    }

    auto block = std::make_unique<MemoryBlock>();
    // Something very large gets a block of its own, which goes away with it.
    std::uint64_t block_size = needs.size > BLOCK_SIZE / 2 ? needs.size : BLOCK_SIZE;
    block_size = std::max(needs.size, std::min(block_size, m_types.memoryHeaps[m_types.memoryTypes[type].heapIndex].size / 8));
    block->type = type;
    block->is_for_images = is_image;
    block->ranges.grow(block_size);
    const VkMemoryAllocateFlagsInfo flags = {
        .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO,
        .flags = VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT,
    };
    const VkMemoryAllocateInfo info = {
        .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
        .pNext = &flags,
        .allocationSize = block_size,
        .memoryTypeIndex = type,
    };
    require(m_vk.AllocateMemory(m_device, &info, nullptr, &block->memory), "AllocateMemory");
    if (use != MemoryUse::CARD) {
        void* mapped = nullptr;
        const VkResult result = m_vk.MapMemory(m_device, block->memory, 0, VK_WHOLE_SIZE, 0, &mapped);
        if (result != VK_SUCCESS) {
            m_vk.FreeMemory(m_device, block->memory, nullptr);
            throw VulkanError(result, "MapMemory");
        }
        block->mapped = static_cast<std::byte*>(mapped);
    }
    m_blocks.push_back(std::move(block));
    return {m_blocks.back().get(), m_blocks.back()->ranges.allocate(needs.size), needs.size};
}

void GpuMemory::free(const Allocation& allocation) {
    if (allocation.block == nullptr) {
        return;
    }
    MemoryBlock& block = *allocation.block;
    block.ranges.free(allocation.offset, allocation.size);
    if (block.ranges.used() > 0) {
        return;
    }
    // Keep one empty block of each kind, so that one thing coming and going doesn't make blocks all the time.
    const bool has_other_empty = std::ranges::any_of(m_blocks, [&](const std::unique_ptr<MemoryBlock>& other) {
        return other.get() != &block && other->type == block.type && other->is_for_images == block.is_for_images &&
               other->ranges.used() == 0;
    });
    if (has_other_empty || block.ranges.size() > BLOCK_SIZE) {
        m_vk.FreeMemory(m_device, block.memory, nullptr);
        std::erase_if(m_blocks, [&](const std::unique_ptr<MemoryBlock>& other) { return other.get() == &block; });
    }
}

std::uint64_t GpuMemory::used() const {
    std::uint64_t sum = 0;
    for (const std::unique_ptr<MemoryBlock>& block : m_blocks) {
        sum += block->ranges.used();
    }
    return sum;
}

std::uint64_t GpuMemory::reserved() const {
    std::uint64_t sum = 0;
    for (const std::unique_ptr<MemoryBlock>& block : m_blocks) {
        sum += block->ranges.size();
    }
    return sum;
}
