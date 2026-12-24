// Ways for data to get to the graphics card: once and for good, or anew for each frame.
// Only for the renderer's own files.
#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "gpu.hpp"

// Command buffers that are used again once the card is done with them.
class CommandBuffers {
public:
    CommandBuffers(Gpu& gpu, std::string name) : m_gpu(gpu), m_name(std::move(name)) {}
    ~CommandBuffers();
    CommandBuffers(const CommandBuffers&) = delete;
    CommandBuffers& operator=(const CommandBuffers&) = delete;

    // Begun and empty. Must be part of the next submission.
    VkCommandBuffer begin();

private:
    struct Entry {
        VkCommandPool pool;
        VkCommandBuffer buffer;
        std::uint64_t submission;
    };
    Gpu& m_gpu;
    std::string m_name;
    std::vector<Entry> m_entries;
};

// Copies things to the card's own memory. The copying is part of the next submission.
class Uploader {
public:
    explicit Uploader(Gpu& gpu) : m_gpu(gpu), m_command_buffers(gpu, "uploads") {}
    ~Uploader();

    void copyToBuffer(const Buffer& buffer, std::uint64_t offset, std::span<const std::byte> bytes);
    void copyBuffer(const Buffer& from, const Buffer& to, std::uint64_t size);
    // All layers of the largest mip, then all of the next one, each a tight RGBA picture.
    void fillImage(const Image& image, std::span<const std::byte> pixels);

    // The commands so far, which must go before all others of the next submission. Null if there are none.
    VkCommandBuffer takeCommands();

private:
    struct Staging {
        std::byte* mapped;
        VkBuffer buffer;
        std::uint64_t offset;
    };
    Staging stage(std::uint64_t size);
    VkCommandBuffer commands();

    Gpu& m_gpu;
    CommandBuffers m_command_buffers;
    VkCommandBuffer m_commands = VK_NULL_HANDLE;
    Buffer m_chunk;
    std::uint64_t m_chunk_used = 0;
    std::uint64_t m_waiting_bytes = 0;
};

// A list on the card, of one kind of element, that gets longer when it is full. Elements keep their
// place in the list, but the list may move: always take its address anew for a frame.
class GrowingBuffer {
public:
    GrowingBuffer(Gpu& gpu, Uploader& uploader, std::string name, std::uint32_t element_size, std::uint64_t first_count,
                  VkBufferUsageFlags usage);
    ~GrowingBuffer() { m_gpu.destroy(m_buffer); }
    GrowingBuffer(const GrowingBuffer&) = delete;
    GrowingBuffer& operator=(const GrowingBuffer&) = delete;

    // Returns the place of the first one. Nothing to add: 0.
    template <typename T>
    std::uint32_t add(std::span<const T> elements) {
        return addBytes(std::as_bytes(elements));
    }
    // Once the card is done with them.
    void remove(std::uint32_t first, std::uint64_t count);

    const Buffer& buffer() const { return m_buffer; }

private:
    std::uint32_t addBytes(std::span<const std::byte> bytes);

    Gpu& m_gpu;
    Uploader& m_uploader;
    std::string m_name;
    std::uint32_t m_element_size;
    VkBufferUsageFlags m_usage;
    RangeAllocator m_elements;
    Buffer m_buffer;
};

// Memory that the CPU fills for one frame. All of it is free again when the card has finished that frame.
class FrameMemory {
public:
    explicit FrameMemory(Gpu& gpu) : m_gpu(gpu) {}
    ~FrameMemory();
    FrameMemory(const FrameMemory&) = delete;
    FrameMemory& operator=(const FrameMemory&) = delete;

    // Only write to it, from front to back: reading is very slow.
    template <typename T>
    struct Part {
        T* data = nullptr;
        VkDeviceAddress address = 0;
        VkBuffer buffer = VK_NULL_HANDLE;
        std::uint64_t offset = 0;
    };
    template <typename T>
    Part<T> allocate(std::uint64_t count) {
        const Part<std::byte> bytes = allocateBytes(count * sizeof(T));
        return {reinterpret_cast<T*>(bytes.data), bytes.address, bytes.buffer, bytes.offset};
    }
    void clear();

private:
    Part<std::byte> allocateBytes(std::uint64_t size);

    Gpu& m_gpu;
    std::vector<Buffer> m_chunks;
    std::size_t m_chunk = 0;  // the one being filled
    std::uint64_t m_used = 0;
};
