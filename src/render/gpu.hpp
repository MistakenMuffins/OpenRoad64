// The graphics card: Vulkan's functions, the device with its one queue, memory, buffers and images.
// Only for the renderer's own files.
#pragma once

#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>

#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include "debug/log.hpp"
#include "range_allocator.hpp"

struct RendererOptions;

struct VulkanError : std::runtime_error {
    VulkanError(VkResult the_result, const std::string& what);
    VkResult result;
};

// Why there can't be a renderer on this PC: a language key, and names for its {reason}.
struct NoRenderer : std::runtime_error {
    NoRenderer(std::string the_key, const std::string& reason) : std::runtime_error(reason), key(std::move(the_key)) {}
    std::string key;
};

// Throws VulkanError if it failed.
void require(VkResult result, const char* what);

struct VulkanFunctions {
#define GLOBAL(name) PFN_vk##name name = nullptr;
#define INSTANCE(name) PFN_vk##name name = nullptr;
#define DEVICE(name) PFN_vk##name name = nullptr;
#define OPTIONAL_INSTANCE(name) PFN_vk##name name = nullptr;
#define OPTIONAL_DEVICE(name) PFN_vk##name name = nullptr;
#include "vulkan_functions.inc"
};

enum class MemoryUse {
    CARD,       // fast for the card; the CPU can't see it
    TO_CARD,    // written by the CPU each frame. Slow to read back
    FROM_CARD,  // read by the CPU
};

struct MemoryBlock {
    VkDeviceMemory memory = VK_NULL_HANDLE;
    std::uint32_t type = 0;
    bool is_for_images = false;
    std::byte* mapped = nullptr;
    RangeAllocator ranges;
};

struct Allocation {
    MemoryBlock* block = nullptr;
    std::uint64_t offset = 0;
    std::uint64_t size = 0;
};

struct Buffer {
    VkBuffer handle = VK_NULL_HANDLE;
    Allocation memory;
    std::uint64_t size = 0;
    VkDeviceAddress address = 0;
    std::byte* mapped = nullptr;  // unless it is for the CARD
};

struct ImageInfo {
    std::uint32_t width = 1;
    std::uint32_t height = 1;
    std::uint32_t mips = 1;
    std::uint32_t layers = 1;
    VkFormat format = VK_FORMAT_R8G8B8A8_UNORM;
    VkSampleCountFlagBits samples = VK_SAMPLE_COUNT_1_BIT;
    VkImageUsageFlags usage = 0;
    bool operator==(const ImageInfo&) const = default;
};

struct Image {
    VkImage handle = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;  // all of it, as an array
    Allocation memory;
    ImageInfo info;
};

// Gives out parts of a few large blocks: cards only allow some thousand blocks, and making one is slow.
class GpuMemory {
public:
    GpuMemory(const VulkanFunctions& vk, VkPhysicalDevice card, VkDevice device);
    ~GpuMemory();
    GpuMemory(const GpuMemory&) = delete;
    GpuMemory& operator=(const GpuMemory&) = delete;

    // Buffers and images never share a block, as some cards want a distance between them.
    Allocation allocate(const VkMemoryRequirements& needs, MemoryUse use, bool is_image);
    void free(const Allocation& allocation);

    std::uint64_t used() const;
    std::uint64_t reserved() const;

private:
    std::uint32_t findType(std::uint32_t allowed, MemoryUse use) const;

    const VulkanFunctions& m_vk;
    VkDevice m_device;
    VkPhysicalDeviceMemoryProperties m_types{};
    std::vector<std::unique_ptr<MemoryBlock>> m_blocks;
};

class Gpu {
public:
    // Throws NoRenderer with the reason if this PC can't do it.
    explicit Gpu(const RendererOptions& options);
    ~Gpu();
    Gpu(const Gpu&) = delete;
    Gpu& operator=(const Gpu&) = delete;

    VulkanFunctions vk;
    VkInstance instance = VK_NULL_HANDLE;
    VkPhysicalDevice card = VK_NULL_HANDLE;
    VkDevice device = VK_NULL_HANDLE;
    VkQueue queue = VK_NULL_HANDLE;
    // A queue shows its pictures one after the other, so one that waits for a screen would hold back
    // all later ones, and the drawing too. If the card has too few queues, these are the same as `queue`.
    VkQueue present_queue_vsync = VK_NULL_HANDLE;
    VkQueue present_queue = VK_NULL_HANDLE;
    std::uint32_t queue_family = 0;
    VkPhysicalDeviceProperties properties{};
    std::uint32_t max_textures = 0;  // in one descriptor set
    bool has_present_fences = false;  // VK_EXT_swapchain_maintenance1

    Buffer createBuffer(std::uint64_t size, VkBufferUsageFlags usage, MemoryUse use, const std::string& name);
    Image createImage(const ImageInfo& info, const std::string& name);
    void destroy(const Buffer& buffer);
    void destroy(const Image& image);
    const GpuMemory& memory() const { return *m_memory; }

    // Every submission has a number, one higher than the last. submit() returns its number.
    struct Wait {
        VkSemaphore semaphore;
        VkPipelineStageFlags2 stage;
    };
    std::uint64_t submit(const std::vector<VkCommandBuffer>& commands, const std::vector<Wait>& waits = {},
                         const std::vector<VkSemaphore>& signals = {});
    std::uint64_t lastSubmitted() const { return m_last_submitted; }
    std::uint64_t lastFinished();
    void waitFor(std::uint64_t submission);

    // Runs it once the card can't be using something any more that is no longer drawn from now on:
    // after the next submission, which may still hold uploads.
    void retire(std::function<void()> destroy);
    void destroyRetired();
    // Waits for the card and destroys everything retired, before what it belongs to goes away.
    void drain();

    // Names show up in validation messages and in tools like RenderDoc. Nothing in the final build.
    template <typename T>
    void setName(VkObjectType type, T handle, const std::string& name) {
#if OR64_DEV_TOOLS
        setObjectName(type, reinterpret_cast<std::uint64_t>(handle), name);
#else
        (void)type, (void)handle, (void)name;
#endif
    }
    // Marks what follows in a command buffer, for the same tools and for logLostDevice().
    void beginLabel(VkCommandBuffer commands, const char* name);
    void endLabel(VkCommandBuffer commands);
    // Says what the card was doing when it stopped, as far as it tells.
    void logLostDevice();

    int validationMessages() const { return m_validation_messages; }

private:
    PFN_vkGetInstanceProcAddr loadVulkan();
    void createInstance(const RendererOptions& options);
    std::vector<const char*> instanceExtensions(const std::vector<VkExtensionProperties>& available);
    VkDebugUtilsMessengerCreateInfoEXT messengerInfo();
    void chooseCard();
    std::string missingOn(VkPhysicalDevice candidate, std::uint32_t& family) const;
    void createDevice();
    void takeQueues(std::uint32_t count);
    void createTimeline();
    void readTextureLimit();
    void finish();
    void setObjectName(VkObjectType type, std::uint64_t handle, const std::string& name);
    static VKAPI_ATTR VkBool32 VKAPI_CALL onMessage(VkDebugUtilsMessageSeverityFlagBitsEXT severity,
                                                    VkDebugUtilsMessageTypeFlagsEXT types,
                                                    const VkDebugUtilsMessengerCallbackDataEXT* data, void* user);

    bool m_library_loaded = false;
    [[maybe_unused]] bool m_has_fault_info = false;  // only developer builds ask
    bool m_has_present_fence_instance = false;
    VkDebugUtilsMessengerEXT m_messenger = VK_NULL_HANDLE;
    int m_validation_messages = 0;
    std::unique_ptr<GpuMemory> m_memory;
    VkSemaphore m_timeline = VK_NULL_HANDLE;
    std::uint64_t m_last_submitted = 0;
    std::uint64_t m_last_finished = 0;

    struct Retired {
        std::uint64_t submission;
        std::function<void()> destroy;
    };
    std::deque<Retired> m_retired;
};
