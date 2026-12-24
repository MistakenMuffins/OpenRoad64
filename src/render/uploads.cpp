#include "uploads.hpp"

#include <algorithm>
#include <cstring>

#include "debug/check.hpp"

namespace {

constexpr std::uint64_t STAGING_SIZE = 16 << 20;
constexpr std::uint64_t MOST_WAITING = 256 << 20;  // more is sent at once, or loading much would need much memory
constexpr std::uint64_t FRAME_CHUNK_SIZE = 4 << 20;
constexpr std::uint64_t ALIGNMENT = 64;  // enough for all we put into buffers

std::uint64_t aligned(std::uint64_t size) { return (size + ALIGNMENT - 1) / ALIGNMENT * ALIGNMENT; }

void addBarrier(Gpu& gpu, VkCommandBuffer commands, VkPipelineStageFlags2 from, VkAccessFlags2 written, VkPipelineStageFlags2 to,
                VkAccessFlags2 used) {
    const VkMemoryBarrier2 barrier = {
        .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2,
        .srcStageMask = from,
        .srcAccessMask = written,
        .dstStageMask = to,
        .dstAccessMask = used,
    };
    const VkDependencyInfo info = {.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO, .memoryBarrierCount = 1, .pMemoryBarriers = &barrier};
    gpu.vk.CmdPipelineBarrier2(commands, &info);
}

constexpr VkAccessFlags2 COPYING = VK_ACCESS_2_TRANSFER_READ_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT;

}  // namespace

// --- CommandBuffers ---

CommandBuffers::~CommandBuffers() {
    for (const Entry& entry : m_entries) {
        m_gpu.vk.DestroyCommandPool(m_gpu.device, entry.pool, nullptr);
    }
}

VkCommandBuffer CommandBuffers::begin() {
    const std::uint64_t finished = m_gpu.lastFinished();
    auto entry = std::ranges::find_if(m_entries, [&](const Entry& e) { return e.submission <= finished; });
    if (entry == m_entries.end()) {
        // A pool each, as only whole pools are quick to empty.
        Entry made = {};
        const VkCommandPoolCreateInfo pool_info = {
            .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
            .flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT,
            .queueFamilyIndex = m_gpu.queue_family,
        };
        require(m_gpu.vk.CreateCommandPool(m_gpu.device, &pool_info, nullptr, &made.pool), "CreateCommandPool");
        const VkCommandBufferAllocateInfo buffer_info = {
            .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
            .commandPool = made.pool,
            .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
            .commandBufferCount = 1,
        };
        const VkResult result = m_gpu.vk.AllocateCommandBuffers(m_gpu.device, &buffer_info, &made.buffer);
        if (result != VK_SUCCESS) {
            m_gpu.vk.DestroyCommandPool(m_gpu.device, made.pool, nullptr);
            throw VulkanError(result, "AllocateCommandBuffers");
        }
        m_gpu.setName(VK_OBJECT_TYPE_COMMAND_POOL, made.pool, m_name);
        m_gpu.setName(VK_OBJECT_TYPE_COMMAND_BUFFER, made.buffer, m_name);
        m_entries.push_back(made);
        entry = std::prev(m_entries.end());
    }
    entry->submission = m_gpu.lastSubmitted() + 1;
    require(m_gpu.vk.ResetCommandPool(m_gpu.device, entry->pool, 0), "ResetCommandPool");
    const VkCommandBufferBeginInfo begin_info = {
        .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
        .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT,
    };
    require(m_gpu.vk.BeginCommandBuffer(entry->buffer, &begin_info), "BeginCommandBuffer");
    return entry->buffer;
}

// --- Uploader ---

Uploader::~Uploader() {
    if (m_chunk.handle != VK_NULL_HANDLE) {
        m_gpu.destroy(m_chunk);
    }
}

VkCommandBuffer Uploader::commands() {
    if (m_commands == VK_NULL_HANDLE) {
        m_commands = m_command_buffers.begin();
        m_gpu.beginLabel(m_commands, "uploads");
        addBarrier(m_gpu, m_commands, VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_TRANSFER_BIT,
                   COPYING);
    }
    return m_commands;
}

Uploader::Staging Uploader::stage(std::uint64_t size) {
    if (m_waiting_bytes > MOST_WAITING) {
        m_gpu.submit({takeCommands()});
        m_gpu.destroyRetired();
    }
    m_waiting_bytes += size;
    if (m_chunk_used + size > m_chunk.size) {
        if (m_chunk.handle != VK_NULL_HANDLE) {
            m_gpu.retire([&gpu = m_gpu, chunk = m_chunk] { gpu.destroy(chunk); });
            m_chunk = {};
        }
        m_chunk = m_gpu.createBuffer(std::max(size, STAGING_SIZE), VK_BUFFER_USAGE_TRANSFER_SRC_BIT, MemoryUse::TO_CARD, "staging");
        m_chunk_used = 0;
    }
    const Staging staging = {m_chunk.mapped + m_chunk_used, m_chunk.handle, m_chunk_used};
    m_chunk_used += aligned(size);
    return staging;
}

void Uploader::copyToBuffer(const Buffer& buffer, std::uint64_t offset, std::span<const std::byte> bytes) {
    CHECK(offset + bytes.size() <= buffer.size, "written beyond the end of a buffer", offset, bytes.size(), buffer.size);
    const Staging staging = stage(bytes.size());
    std::memcpy(staging.mapped, bytes.data(), bytes.size());
    const VkBufferCopy region = {staging.offset, offset, bytes.size()};
    m_gpu.vk.CmdCopyBuffer(commands(), staging.buffer, buffer.handle, 1, &region);
}

void Uploader::copyBuffer(const Buffer& from, const Buffer& to, std::uint64_t size) {
    // What was copied into `from` just now must be there, and what is copied into `to` next must win.
    constexpr VkPipelineStageFlags2 COPY = VK_PIPELINE_STAGE_2_TRANSFER_BIT;
    addBarrier(m_gpu, commands(), COPY, VK_ACCESS_2_TRANSFER_WRITE_BIT, COPY, COPYING);
    const VkBufferCopy region = {0, 0, size};
    m_gpu.vk.CmdCopyBuffer(commands(), from.handle, to.handle, 1, &region);
    addBarrier(m_gpu, commands(), COPY, VK_ACCESS_2_TRANSFER_WRITE_BIT, COPY, COPYING);
}

void Uploader::fillImage(const Image& image, std::span<const std::byte> pixels) {
    const Staging staging = stage(pixels.size());
    std::memcpy(staging.mapped, pixels.data(), pixels.size());

    VkImageMemoryBarrier2 barrier = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
        .dstStageMask = VK_PIPELINE_STAGE_2_TRANSFER_BIT,
        .dstAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT,
        .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED,
        .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .image = image.handle,
        .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, image.info.mips, 0, image.info.layers},
    };
    const VkDependencyInfo dependency = {
        .sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO, .imageMemoryBarrierCount = 1, .pImageMemoryBarriers = &barrier};
    m_gpu.vk.CmdPipelineBarrier2(commands(), &dependency);

    std::vector<VkBufferImageCopy> regions;
    std::uint64_t offset = 0;
    for (std::uint32_t mip = 0; mip < image.info.mips; mip++) {
        const std::uint32_t width = std::max(image.info.width >> mip, 1u);
        const std::uint32_t height = std::max(image.info.height >> mip, 1u);
        regions.push_back({
            .bufferOffset = staging.offset + offset,
            .imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, mip, 0, image.info.layers},
            .imageExtent = {width, height, 1},
        });
        offset += std::uint64_t(4) * width * height * image.info.layers;
    }
    CHECK(offset == pixels.size(), "a texture with too many or too few pixels", offset, pixels.size());
    m_gpu.vk.CmdCopyBufferToImage(commands(), staging.buffer, image.handle, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                  static_cast<std::uint32_t>(regions.size()), regions.data());

    barrier.srcStageMask = VK_PIPELINE_STAGE_2_TRANSFER_BIT;
    barrier.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
    barrier.dstStageMask = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
    barrier.dstAccessMask = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT;
    barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    m_gpu.vk.CmdPipelineBarrier2(commands(), &dependency);
}

VkCommandBuffer Uploader::takeCommands() {
    if (m_commands == VK_NULL_HANDLE) {
        return VK_NULL_HANDLE;
    }
    addBarrier(m_gpu, m_commands, VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
               VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_2_INDEX_INPUT_BIT,
               VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_INDEX_READ_BIT);
    m_gpu.endLabel(m_commands);
    require(m_gpu.vk.EndCommandBuffer(m_commands), "EndCommandBuffer");
    m_waiting_bytes = 0;
    return std::exchange(m_commands, VK_NULL_HANDLE);
}

// --- GrowingBuffer ---

GrowingBuffer::GrowingBuffer(Gpu& gpu, Uploader& uploader, std::string name, std::uint32_t element_size, std::uint64_t first_count,
                             VkBufferUsageFlags usage)
    : m_gpu(gpu), m_uploader(uploader), m_name(std::move(name)), m_element_size(element_size),
      m_usage(usage | VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT), m_elements(first_count),
      m_buffer(gpu.createBuffer(first_count * element_size, m_usage, MemoryUse::CARD, m_name)) {}

std::uint32_t GrowingBuffer::addBytes(std::span<const std::byte> bytes) {
    if (bytes.empty()) {
        return 0;
    }
    const std::uint64_t count = bytes.size() / m_element_size;
    std::uint64_t place = m_elements.allocate(count);
    if (place == RangeAllocator::NO_SPACE) {
        const std::uint64_t new_count = std::max(m_elements.size() * 2, m_elements.size() + count);
        if (new_count > UINT32_MAX) {
            throw VulkanError(VK_ERROR_OUT_OF_DEVICE_MEMORY, m_name);
        }
        const Buffer larger = m_gpu.createBuffer(new_count * m_element_size, m_usage, MemoryUse::CARD, m_name);
        m_uploader.copyBuffer(m_buffer, larger, m_buffer.size);
        m_gpu.retire([&gpu = m_gpu, old = m_buffer] { gpu.destroy(old); });
        m_buffer = larger;
        m_elements.grow(new_count);
        place = m_elements.allocate(count);
    }
    m_uploader.copyToBuffer(m_buffer, place * m_element_size, bytes);
    return static_cast<std::uint32_t>(place);
}

void GrowingBuffer::remove(std::uint32_t first, std::uint64_t count) {
    if (count > 0) {
        m_gpu.retire([this, first, count] { m_elements.free(first, count); });
    }
}

// --- FrameMemory ---

FrameMemory::~FrameMemory() {
    for (const Buffer& chunk : m_chunks) {
        m_gpu.destroy(chunk);
    }
}

FrameMemory::Part<std::byte> FrameMemory::allocateBytes(std::uint64_t size) {
    size = aligned(std::max<std::uint64_t>(size, 1));
    while (m_chunk < m_chunks.size() && m_used + size > m_chunks[m_chunk].size) {
        m_chunk++;
        m_used = 0;
    }
    if (m_chunk == m_chunks.size()) {
        // Each is larger than the last, so there are never many.
        const std::uint64_t last = m_chunks.empty() ? FRAME_CHUNK_SIZE / 2 : m_chunks.back().size;
        m_chunks.push_back(m_gpu.createBuffer(std::max(size, last * 2),
                                              VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT |
                                                  VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT,
                                              MemoryUse::TO_CARD, "frame memory"));
        m_used = 0;
    }
    const Buffer& chunk = m_chunks[m_chunk];
    const Part<std::byte> part = {chunk.mapped + m_used, chunk.address + m_used, chunk.handle, m_used};
    m_used += size;
    return part;
}

void FrameMemory::clear() {
    m_chunk = 0;
    m_used = 0;
}
