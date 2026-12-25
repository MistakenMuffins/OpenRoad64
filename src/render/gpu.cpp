#include "gpu.hpp"

#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>

#include <algorithm>
#include <cstring>
#include <format>

#include "debug/check.hpp"
#include "renderer.hpp"

namespace {

constexpr std::uint32_t NEEDED_VERSION = VK_API_VERSION_1_3;

std::string resultName(VkResult result) {
    switch (result) {
#define RESULT(name) case name: return #name;
        RESULT(VK_NOT_READY)
        RESULT(VK_TIMEOUT)
        RESULT(VK_ERROR_OUT_OF_HOST_MEMORY)
        RESULT(VK_ERROR_OUT_OF_DEVICE_MEMORY)
        RESULT(VK_ERROR_INITIALIZATION_FAILED)
        RESULT(VK_ERROR_DEVICE_LOST)
        RESULT(VK_ERROR_MEMORY_MAP_FAILED)
        RESULT(VK_ERROR_LAYER_NOT_PRESENT)
        RESULT(VK_ERROR_EXTENSION_NOT_PRESENT)
        RESULT(VK_ERROR_FEATURE_NOT_PRESENT)
        RESULT(VK_ERROR_INCOMPATIBLE_DRIVER)
        RESULT(VK_ERROR_TOO_MANY_OBJECTS)
        RESULT(VK_ERROR_FORMAT_NOT_SUPPORTED)
        RESULT(VK_ERROR_FRAGMENTED_POOL)
        RESULT(VK_ERROR_SURFACE_LOST_KHR)
        RESULT(VK_ERROR_NATIVE_WINDOW_IN_USE_KHR)
        RESULT(VK_ERROR_OUT_OF_DATE_KHR)
        RESULT(VK_ERROR_FULL_SCREEN_EXCLUSIVE_MODE_LOST_EXT)
#undef RESULT
        default:
            return std::format("VkResult {}", static_cast<int>(result));
    }
}

bool contains(const std::vector<VkExtensionProperties>& extensions, const char* name) {
    return std::ranges::any_of(extensions, [&](const VkExtensionProperties& e) { return std::strcmp(e.extensionName, name) == 0; });
}

#if OR64_DEV_TOOLS
constexpr const char* VALIDATION_LAYER = "VK_LAYER_KHRONOS_validation";

bool hasValidationLayer(const VulkanFunctions& vk) {
    std::uint32_t count = 0;
    vk.EnumerateInstanceLayerProperties(&count, nullptr);
    std::vector<VkLayerProperties> layers(count);
    vk.EnumerateInstanceLayerProperties(&count, layers.data());
    return std::ranges::any_of(layers, [](const VkLayerProperties& l) { return std::strcmp(l.layerName, VALIDATION_LAYER) == 0; });
}
#endif

// Fills in one of Vulkan's structs of features with what the card has.
void askForFeatures(const VulkanFunctions& vk, VkPhysicalDevice card, void* features) {
    VkPhysicalDeviceFeatures2 question = {.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, .pNext = features};
    vk.GetPhysicalDeviceFeatures2(card, &question);
}

// What the renderer needs from a card besides Vulkan 1.3 itself.
struct Features {
    VkPhysicalDeviceFeatures2 all = {.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
    VkPhysicalDeviceVulkan12Features v12 = {.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};
    VkPhysicalDeviceVulkan13Features v13 = {.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};

    Features() {
        all.pNext = &v12;
        v12.pNext = &v13;
    }
    Features(const Features&) = delete;
    Features& operator=(const Features&) = delete;

    struct Needed {
        const char* name;
        VkBool32* value;
    };
    std::vector<Needed> needed() {
        return {
            {"multiDrawIndirect", &all.features.multiDrawIndirect},
            {"drawIndirectFirstInstance", &all.features.drawIndirectFirstInstance},
            {"shaderClipDistance", &all.features.shaderClipDistance},
            {"samplerAnisotropy", &all.features.samplerAnisotropy},
            {"drawIndirectCount", &v12.drawIndirectCount},
            {"descriptorIndexing", &v12.descriptorIndexing},
            {"shaderSampledImageArrayNonUniformIndexing", &v12.shaderSampledImageArrayNonUniformIndexing},
            {"descriptorBindingSampledImageUpdateAfterBind", &v12.descriptorBindingSampledImageUpdateAfterBind},
            {"descriptorBindingUpdateUnusedWhilePending", &v12.descriptorBindingUpdateUnusedWhilePending},
            {"descriptorBindingPartiallyBound", &v12.descriptorBindingPartiallyBound},
            {"descriptorBindingVariableDescriptorCount", &v12.descriptorBindingVariableDescriptorCount},
            {"runtimeDescriptorArray", &v12.runtimeDescriptorArray},
            {"timelineSemaphore", &v12.timelineSemaphore},
            {"bufferDeviceAddress", &v12.bufferDeviceAddress},
            {"shaderDemoteToHelperInvocation", &v13.shaderDemoteToHelperInvocation},  // discard
            {"synchronization2", &v13.synchronization2},
            {"dynamicRendering", &v13.dynamicRendering},
        };
    }
};

}  // namespace

VulkanError::VulkanError(VkResult the_result, const std::string& what)
    : std::runtime_error(what + ": " + resultName(the_result)), result(the_result) {}

void require(VkResult result, const char* what) {
    if (result < 0) {
        throw VulkanError(result, what);
    }
}

// --- Start ---

Gpu::Gpu(const RendererOptions& options) {
    // The destructor doesn't run if this fails halfway.
    try {
        createInstance(options);
        chooseCard();
        createDevice();
    } catch (...) {
        finish();
        throw;
    }
}

Gpu::~Gpu() { finish(); }

// Returns what finds Vulkan's other functions.
PFN_vkGetInstanceProcAddr Gpu::loadVulkan() {
    if (!SDL_Vulkan_LoadLibrary(nullptr)) {
        throw NoRenderer("render.no_vulkan", SDL_GetError());
    }
    m_library_loaded = true;
    const auto get = reinterpret_cast<PFN_vkGetInstanceProcAddr>(SDL_Vulkan_GetVkGetInstanceProcAddr());
#define GLOBAL(name) vk.name = reinterpret_cast<PFN_vk##name>(get(VK_NULL_HANDLE, "vk" #name));
#include "vulkan_functions.inc"

    std::uint32_t version = VK_API_VERSION_1_0;
    if (vk.EnumerateInstanceVersion != nullptr) {
        vk.EnumerateInstanceVersion(&version);
    }
    if (version < NEEDED_VERSION) {
        throw NoRenderer("render.too_old", "Vulkan 1.3");
    }
    return get;
}

std::vector<const char*> Gpu::instanceExtensions(const std::vector<VkExtensionProperties>& available) {
    Uint32 sdl_count = 0;
    const char* const* const sdl_extensions = SDL_Vulkan_GetInstanceExtensions(&sdl_count);
    std::vector<const char*> extensions(sdl_extensions, sdl_extensions + sdl_count);
    for (const char* const name : extensions) {
        if (!contains(available, name)) {
            throw NoRenderer("render.no_vulkan", name);
        }
    }
    // Both are needed to learn when a window's pictures are no longer in use.
    if (contains(available, VK_EXT_SURFACE_MAINTENANCE_1_EXTENSION_NAME) &&
        contains(available, VK_KHR_GET_SURFACE_CAPABILITIES_2_EXTENSION_NAME)) {
        extensions.push_back(VK_EXT_SURFACE_MAINTENANCE_1_EXTENSION_NAME);
        extensions.push_back(VK_KHR_GET_SURFACE_CAPABILITIES_2_EXTENSION_NAME);
        m_has_present_fence_instance = true;
    }
    return extensions;
}

#if OR64_DEV_TOOLS
VkDebugUtilsMessengerCreateInfoEXT Gpu::messengerInfo() {
    return {
        .sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT,
        .messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT,
        .messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT |
                       VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT,
        .pfnUserCallback = onMessage,
        .pUserData = this,
    };
}
#endif

void Gpu::createInstance([[maybe_unused]] const RendererOptions& options) {
    const PFN_vkGetInstanceProcAddr get = loadVulkan();
    std::uint32_t count = 0;
    vk.EnumerateInstanceExtensionProperties(nullptr, &count, nullptr);
    std::vector<VkExtensionProperties> available(count);
    vk.EnumerateInstanceExtensionProperties(nullptr, &count, available.data());
    std::vector<const char*> extensions = instanceExtensions(available);

    const VkApplicationInfo application = {
        .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO,
        .pApplicationName = "Open Road 64",
        .apiVersion = NEEDED_VERSION,
    };
    VkInstanceCreateInfo info = {.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &application};

#if OR64_DEV_TOOLS
    // These point to each other, so they have to stay until the instance is made.
    const VkDebugUtilsMessengerCreateInfoEXT messenger = messengerInfo();
    const VkBool32 check_synchronization = options.check_synchronization;
    const VkLayerSettingEXT layer_setting = {VALIDATION_LAYER, "validate_sync", VK_LAYER_SETTING_TYPE_BOOL32_EXT, 1, &check_synchronization};
    const VkLayerSettingsCreateInfoEXT layer_settings = {
        .sType = VK_STRUCTURE_TYPE_LAYER_SETTINGS_CREATE_INFO_EXT,
        .pNext = &messenger,
        .settingCount = 1,
        .pSettings = &layer_setting,
    };
    const bool has_debug_utils = contains(available, VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
    if (has_debug_utils) {
        extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
        info.pNext = &messenger;
    }
    if (options.validation) {
        if (hasValidationLayer(vk)) {
            info.enabledLayerCount = 1;
            info.ppEnabledLayerNames = &VALIDATION_LAYER;
            info.pNext = &layer_settings;
            LOG_INFO("vulkan", "the validation layer is on");
        } else {
            LOG_INFO("vulkan", "no validation layer on this PC");
        }
    }
#endif

    info.enabledExtensionCount = static_cast<std::uint32_t>(extensions.size());
    info.ppEnabledExtensionNames = extensions.data();
    const VkResult result = vk.CreateInstance(&info, nullptr, &instance);
    if (result != VK_SUCCESS) {
        throw NoRenderer("render.no_vulkan", resultName(result));
    }
#define INSTANCE(name) vk.name = reinterpret_cast<PFN_vk##name>(get(instance, "vk" #name));
#define OPTIONAL_INSTANCE(name) INSTANCE(name)
#include "vulkan_functions.inc"

#if OR64_DEV_TOOLS
    if (has_debug_utils) {
        require(vk.CreateDebugUtilsMessengerEXT(instance, &messenger, nullptr, &m_messenger), "CreateDebugUtilsMessenger");
    }
#endif
}

// What a card lacks, as a list of names. Empty if it will do; then `family` is its queue family.
std::string Gpu::missingOn(VkPhysicalDevice candidate, std::uint32_t& family) const {
    VkPhysicalDeviceProperties2 candidate_properties = {.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};
    vk.GetPhysicalDeviceProperties2(candidate, &candidate_properties);
    if (candidate_properties.properties.apiVersion < NEEDED_VERSION) {
        return "Vulkan 1.3";  // the other questions need it
    }
    std::string missing;
    const auto add = [&](const char* name) { missing += (missing.empty() ? "" : ", ") + std::string(name); };

    Features features;
    vk.GetPhysicalDeviceFeatures2(candidate, &features.all);
    for (const Features::Needed& feature : features.needed()) {
        if (!*feature.value) {
            add(feature.name);
        }
    }
    std::uint32_t count = 0;
    vk.EnumerateDeviceExtensionProperties(candidate, nullptr, &count, nullptr);
    std::vector<VkExtensionProperties> extensions(count);
    vk.EnumerateDeviceExtensionProperties(candidate, nullptr, &count, extensions.data());
    if (!contains(extensions, VK_KHR_SWAPCHAIN_EXTENSION_NAME)) {
        add(VK_KHR_SWAPCHAIN_EXTENSION_NAME);
    }

    vk.GetPhysicalDeviceQueueFamilyProperties(candidate, &count, nullptr);
    std::vector<VkQueueFamilyProperties> families(count);
    vk.GetPhysicalDeviceQueueFamilyProperties(candidate, &count, families.data());
    const auto found = std::ranges::find_if(families, [&](const VkQueueFamilyProperties& f) {
        const auto index = static_cast<std::uint32_t>(&f - families.data());
        return (f.queueFlags & VK_QUEUE_GRAPHICS_BIT) != 0 && SDL_Vulkan_GetPresentationSupport(instance, candidate, index);
    });
    if (found == families.end()) {
        add("graphics queue");
    } else {
        family = static_cast<std::uint32_t>(found - families.begin());
    }
    return missing;
}

void Gpu::chooseCard() {
    std::uint32_t count = 0;
    vk.EnumeratePhysicalDevices(instance, &count, nullptr);
    std::vector<VkPhysicalDevice> cards(count);
    vk.EnumeratePhysicalDevices(instance, &count, cards.data());

    std::string problems;
    std::uint64_t best_score = 0;
    for (const VkPhysicalDevice candidate : cards) {
        VkPhysicalDeviceProperties2 candidate_properties = {.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};
        vk.GetPhysicalDeviceProperties2(candidate, &candidate_properties);
        const char* const name = candidate_properties.properties.deviceName;
        std::uint32_t family = 0;
        const std::string missing = missingOn(candidate, family);
        if (!missing.empty()) {
            LOG_WARNING("vulkan", "{} can't be used, it lacks: {}", name, missing);
            problems += std::format("{}{}: {}", problems.empty() ? "" : "; ", name, missing);
            continue;
        }
        // A card of its own before one inside the processor, then the one with the most memory.
        VkPhysicalDeviceMemoryProperties memory;
        vk.GetPhysicalDeviceMemoryProperties(candidate, &memory);
        std::uint64_t score = 1;
        for (std::uint32_t i = 0; i < memory.memoryHeapCount; i++) {
            if ((memory.memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) != 0) {
                score = std::max<std::uint64_t>(score, memory.memoryHeaps[i].size);
            }
        }
        if (candidate_properties.properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU) {
            score |= std::uint64_t(1) << 60;
        }
        if (score > best_score) {
            best_score = score;
            card = candidate;
            queue_family = family;
            properties = candidate_properties.properties;
        }
    }
    if (card == VK_NULL_HANDLE) {
        throw problems.empty() ? NoRenderer("render.no_card", "Vulkan") : NoRenderer("render.too_old", problems);
    }
}

void Gpu::createDevice() {
    std::uint32_t count = 0;
    vk.EnumerateDeviceExtensionProperties(card, nullptr, &count, nullptr);
    std::vector<VkExtensionProperties> available(count);
    vk.EnumerateDeviceExtensionProperties(card, nullptr, &count, available.data());
    std::vector<const char*> extensions = {VK_KHR_SWAPCHAIN_EXTENSION_NAME};

    // Each of these structs points to the next, so they have to stay until the device is made.
    Features features;
    for (const Features::Needed& feature : features.needed()) {
        *feature.value = VK_TRUE;
    }

    VkPhysicalDeviceSwapchainMaintenance1FeaturesEXT present_fences = {
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SWAPCHAIN_MAINTENANCE_1_FEATURES_EXT};
    if (m_has_present_fence_instance && contains(available, VK_EXT_SWAPCHAIN_MAINTENANCE_1_EXTENSION_NAME)) {
        askForFeatures(vk, card, &present_fences);
        has_present_fences = present_fences.swapchainMaintenance1;
    }
    if (has_present_fences) {
        extensions.push_back(VK_EXT_SWAPCHAIN_MAINTENANCE_1_EXTENSION_NAME);
        present_fences.pNext = features.all.pNext;
        features.all.pNext = &present_fences;
    }
#if OR64_DEV_TOOLS
    VkPhysicalDeviceFaultFeaturesEXT fault_info = {.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FAULT_FEATURES_EXT};
    if (contains(available, VK_EXT_DEVICE_FAULT_EXTENSION_NAME)) {
        askForFeatures(vk, card, &fault_info);
        m_has_fault_info = fault_info.deviceFault;
        fault_info.deviceFaultVendorBinary = VK_FALSE;
    }
    if (m_has_fault_info) {
        extensions.push_back(VK_EXT_DEVICE_FAULT_EXTENSION_NAME);
        fault_info.pNext = features.all.pNext;
        features.all.pNext = &fault_info;
    }
    if (contains(available, VK_NV_DEVICE_DIAGNOSTIC_CHECKPOINTS_EXTENSION_NAME)) {
        extensions.push_back(VK_NV_DEVICE_DIAGNOSTIC_CHECKPOINTS_EXTENSION_NAME);
    }
#endif

    vk.GetPhysicalDeviceQueueFamilyProperties(card, &count, nullptr);
    std::vector<VkQueueFamilyProperties> families(count);
    vk.GetPhysicalDeviceQueueFamilyProperties(card, &count, families.data());
    const float priorities[3] = {1, 1, 1};
    const std::uint32_t queue_count = std::min<std::uint32_t>(families[queue_family].queueCount, 3);
    const VkDeviceQueueCreateInfo queue_info = {
        .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
        .queueFamilyIndex = queue_family,
        .queueCount = queue_count,
        .pQueuePriorities = priorities,
    };
    const VkDeviceCreateInfo info = {
        .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
        .pNext = &features.all,
        .queueCreateInfoCount = 1,
        .pQueueCreateInfos = &queue_info,
        .enabledExtensionCount = static_cast<std::uint32_t>(extensions.size()),
        .ppEnabledExtensionNames = extensions.data(),
    };
    const VkResult result = vk.CreateDevice(card, &info, nullptr, &device);
    if (result != VK_SUCCESS) {
        throw NoRenderer("render.no_card", std::format("{}: {}", properties.deviceName, resultName(result)));
    }

#define DEVICE(name) vk.name = reinterpret_cast<PFN_vk##name>(vk.GetDeviceProcAddr(device, "vk" #name));
#define OPTIONAL_DEVICE(name) DEVICE(name)
#include "vulkan_functions.inc"

    takeQueues(queue_count);
    m_memory = std::make_unique<GpuMemory>(vk, card, device);
    createTimeline();
    readTextureLimit();
    LOG_INFO("vulkan", "{}, driver {:#x}, Vulkan {}.{}.{}", properties.deviceName, properties.driverVersion,
             VK_API_VERSION_MAJOR(properties.apiVersion), VK_API_VERSION_MINOR(properties.apiVersion),
             VK_API_VERSION_PATCH(properties.apiVersion));
}

// See gpu.hpp. `count`: how many the device was made with.
void Gpu::takeQueues(std::uint32_t count) {
    vk.GetDeviceQueue(device, queue_family, 0, &queue);
    vk.GetDeviceQueue(device, queue_family, count - 1, &present_queue);
    vk.GetDeviceQueue(device, queue_family, count > 2 ? 1 : 0, &present_queue_vsync);
    setName(VK_OBJECT_TYPE_QUEUE, present_queue, "presenting");
    setName(VK_OBJECT_TYPE_QUEUE, present_queue_vsync, "presenting with vsync");
    setName(VK_OBJECT_TYPE_QUEUE, queue, "drawing");
}

// Counts the submissions that the card has finished.
void Gpu::createTimeline() {
    const VkSemaphoreTypeCreateInfo timeline_info = {
        .sType = VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO,
        .semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE,
    };
    const VkSemaphoreCreateInfo semaphore_info = {.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO, .pNext = &timeline_info};
    require(vk.CreateSemaphore(device, &semaphore_info, nullptr, &m_timeline), "CreateSemaphore");
    setName(VK_OBJECT_TYPE_SEMAPHORE, m_timeline, "submissions");
}

void Gpu::readTextureLimit() {
    VkPhysicalDeviceVulkan12Properties v12 = {.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_PROPERTIES};
    VkPhysicalDeviceProperties2 all_properties = {.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, .pNext = &v12};
    vk.GetPhysicalDeviceProperties2(card, &all_properties);
    // At least 500,000 on every card with this feature. A few are for samplers.
    max_textures = std::min(v12.maxDescriptorSetUpdateAfterBindSampledImages, v12.maxPerStageDescriptorUpdateAfterBindSampledImages) - 64;
}

void Gpu::finish() {
    if (device != VK_NULL_HANDLE) {
        drain();
        vk.DestroySemaphore(device, m_timeline, nullptr);
        m_memory.reset();
        vk.DestroyDevice(device, nullptr);
        device = VK_NULL_HANDLE;
    }
    if (instance != VK_NULL_HANDLE) {
        if (m_messenger != VK_NULL_HANDLE) {
            vk.DestroyDebugUtilsMessengerEXT(instance, m_messenger, nullptr);
        }
        vk.DestroyInstance(instance, nullptr);
        instance = VK_NULL_HANDLE;
    }
    if (m_library_loaded) {
        SDL_Vulkan_UnloadLibrary();
        m_library_loaded = false;
    }
}

// --- Buffers and images ---

Buffer Gpu::createBuffer(std::uint64_t size, VkBufferUsageFlags usage, MemoryUse use, const std::string& name) {
    const VkBufferCreateInfo info = {
        .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
        .size = size,
        .usage = usage | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT,
    };
    Buffer buffer;
    buffer.size = size;
    require(vk.CreateBuffer(device, &info, nullptr, &buffer.handle), "CreateBuffer");
    setName(VK_OBJECT_TYPE_BUFFER, buffer.handle, name);
    VkMemoryRequirements needs;
    vk.GetBufferMemoryRequirements(device, buffer.handle, &needs);
    try {
        buffer.memory = m_memory->allocate(needs, use, false);
    } catch (...) {
        vk.DestroyBuffer(device, buffer.handle, nullptr);
        throw;
    }
    require(vk.BindBufferMemory(device, buffer.handle, buffer.memory.block->memory, buffer.memory.offset), "BindBufferMemory");
    if (use != MemoryUse::CARD) {
        buffer.mapped = buffer.memory.block->mapped + buffer.memory.offset;
    }
    const VkBufferDeviceAddressInfo address_info = {.sType = VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO, .buffer = buffer.handle};
    buffer.address = vk.GetBufferDeviceAddress(device, &address_info);
    return buffer;
}

Image Gpu::createImage(const ImageInfo& info, const std::string& name) {
    const VkImageCreateInfo image_info = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
        .imageType = VK_IMAGE_TYPE_2D,
        .format = info.format,
        .extent = {info.width, info.height, 1},
        .mipLevels = info.mips,
        .arrayLayers = info.layers,
        .samples = info.samples,
        .usage = info.usage,
    };
    Image image;
    image.info = info;
    require(vk.CreateImage(device, &image_info, nullptr, &image.handle), "CreateImage");
    setName(VK_OBJECT_TYPE_IMAGE, image.handle, name);
    VkMemoryRequirements needs;
    vk.GetImageMemoryRequirements(device, image.handle, &needs);
    try {
        image.memory = m_memory->allocate(needs, MemoryUse::CARD, true);
        require(vk.BindImageMemory(device, image.handle, image.memory.block->memory, image.memory.offset), "BindImageMemory");
        const bool is_depth = (info.usage & VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT) != 0;
        const VkImageViewCreateInfo view_info = {
            .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
            .image = image.handle,
            .viewType = VK_IMAGE_VIEW_TYPE_2D_ARRAY,
            .format = info.format,
            .subresourceRange = {static_cast<VkImageAspectFlags>(is_depth ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT),
                                 0, info.mips, 0, info.layers},
        };
        require(vk.CreateImageView(device, &view_info, nullptr, &image.view), "CreateImageView");
    } catch (...) {
        destroy(image);
        throw;
    }
    setName(VK_OBJECT_TYPE_IMAGE_VIEW, image.view, name);
    return image;
}

void Gpu::destroy(const Buffer& buffer) {
    vk.DestroyBuffer(device, buffer.handle, nullptr);
    m_memory->free(buffer.memory);
}

void Gpu::destroy(const Image& image) {
    vk.DestroyImageView(device, image.view, nullptr);
    vk.DestroyImage(device, image.handle, nullptr);
    m_memory->free(image.memory);
}

// --- Submissions ---

std::uint64_t Gpu::submit(const std::vector<VkCommandBuffer>& commands, const std::vector<Wait>& waits,
                          const std::vector<VkSemaphore>& signals) {
    std::vector<VkCommandBufferSubmitInfo> command_infos;
    for (const VkCommandBuffer buffer : commands) {
        command_infos.push_back({.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO, .commandBuffer = buffer});
    }
    std::vector<VkSemaphoreSubmitInfo> wait_infos;
    for (const Wait& wait : waits) {
        wait_infos.push_back({.sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO, .semaphore = wait.semaphore, .stageMask = wait.stage});
    }
    const std::uint64_t number = m_last_submitted + 1;
    std::vector<VkSemaphoreSubmitInfo> signal_infos = {{
        .sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO,
        .semaphore = m_timeline,
        .value = number,
        .stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
    }};
    for (const VkSemaphore semaphore : signals) {
        signal_infos.push_back({.sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO,
                                .semaphore = semaphore,
                                .stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT});
    }
    const VkSubmitInfo2 info = {
        .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO_2,
        .waitSemaphoreInfoCount = static_cast<std::uint32_t>(wait_infos.size()),
        .pWaitSemaphoreInfos = wait_infos.data(),
        .commandBufferInfoCount = static_cast<std::uint32_t>(command_infos.size()),
        .pCommandBufferInfos = command_infos.data(),
        .signalSemaphoreInfoCount = static_cast<std::uint32_t>(signal_infos.size()),
        .pSignalSemaphoreInfos = signal_infos.data(),
    };
    require(vk.QueueSubmit2(queue, 1, &info, VK_NULL_HANDLE), "QueueSubmit");
    m_last_submitted = number;
    return number;
}

std::uint64_t Gpu::lastFinished() {
    require(vk.GetSemaphoreCounterValue(device, m_timeline, &m_last_finished), "GetSemaphoreCounterValue");
    return m_last_finished;
}

void Gpu::waitFor(std::uint64_t submission) {
    if (submission <= m_last_finished) {
        return;
    }
    const VkSemaphoreWaitInfo info = {
        .sType = VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO,
        .semaphoreCount = 1,
        .pSemaphores = &m_timeline,
        .pValues = &submission,
    };
    require(vk.WaitSemaphores(device, &info, UINT64_MAX), "WaitSemaphores");
    m_last_finished = submission;
}

void Gpu::retire(std::function<void()> destroy) { m_retired.push_back({m_last_submitted + 1, std::move(destroy)}); }

void Gpu::destroyRetired() {
    const std::uint64_t finished = lastFinished();
    while (!m_retired.empty() && m_retired.front().submission <= finished) {
        const std::function<void()> destroy = std::move(m_retired.front().destroy);
        m_retired.pop_front();
        destroy();
    }
}

void Gpu::drain() {
    vk.DeviceWaitIdle(device);
    while (!m_retired.empty()) {
        const std::function<void()> destroy = std::move(m_retired.front().destroy);
        m_retired.pop_front();
        destroy();
    }
}

// --- For developers ---

void Gpu::setObjectName(VkObjectType type, std::uint64_t handle, const std::string& name) {
    if (vk.SetDebugUtilsObjectNameEXT == nullptr) {
        return;
    }
    const VkDebugUtilsObjectNameInfoEXT info = {
        .sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_OBJECT_NAME_INFO_EXT,
        .objectType = type,
        .objectHandle = handle,
        .pObjectName = name.c_str(),
    };
    vk.SetDebugUtilsObjectNameEXT(device, &info);
}

void Gpu::beginLabel([[maybe_unused]] VkCommandBuffer commands, [[maybe_unused]] const char* name) {
#if OR64_DEV_TOOLS
    if (vk.CmdBeginDebugUtilsLabelEXT != nullptr) {
        const VkDebugUtilsLabelEXT label = {.sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_LABEL_EXT, .pLabelName = name};
        vk.CmdBeginDebugUtilsLabelEXT(commands, &label);
    }
    if (vk.CmdSetCheckpointNV != nullptr) {
        vk.CmdSetCheckpointNV(commands, name);  // keeps only the pointer, so names must be literals
    }
#endif
}

void Gpu::endLabel([[maybe_unused]] VkCommandBuffer commands) {
#if OR64_DEV_TOOLS
    if (vk.CmdEndDebugUtilsLabelEXT != nullptr) {
        vk.CmdEndDebugUtilsLabelEXT(commands);
    }
#endif
}

void Gpu::logLostDevice() {
    LOG_ERROR("vulkan", "the graphics card stopped working");
#if OR64_DEV_TOOLS
    if (vk.GetQueueCheckpointData2NV != nullptr) {
        std::uint32_t count = 0;
        vk.GetQueueCheckpointData2NV(queue, &count, nullptr);
        std::vector<VkCheckpointData2NV> checkpoints(count, {.sType = VK_STRUCTURE_TYPE_CHECKPOINT_DATA_2_NV});
        vk.GetQueueCheckpointData2NV(queue, &count, checkpoints.data());
        for (const VkCheckpointData2NV& checkpoint : checkpoints) {
            LOG_ERROR("vulkan", "it had got to \"{}\", stage {:#x}",
                      checkpoint.pCheckpointMarker != nullptr ? static_cast<const char*>(checkpoint.pCheckpointMarker) : "nothing",
                      checkpoint.stage);
        }
    }
    if (m_has_fault_info && vk.GetDeviceFaultInfoEXT != nullptr) {
        VkDeviceFaultCountsEXT counts = {.sType = VK_STRUCTURE_TYPE_DEVICE_FAULT_COUNTS_EXT};
        if (vk.GetDeviceFaultInfoEXT(device, &counts, nullptr) < 0) {
            return;
        }
        std::vector<VkDeviceFaultAddressInfoEXT> addresses(counts.addressInfoCount);
        std::vector<VkDeviceFaultVendorInfoEXT> vendor_infos(counts.vendorInfoCount);
        counts.vendorBinarySize = 0;
        VkDeviceFaultInfoEXT info = {
            .sType = VK_STRUCTURE_TYPE_DEVICE_FAULT_INFO_EXT,
            .pAddressInfos = addresses.data(),
            .pVendorInfos = vendor_infos.data(),
        };
        if (vk.GetDeviceFaultInfoEXT(device, &counts, &info) < 0) {
            return;
        }
        LOG_ERROR("vulkan", "the driver says: {}", info.description);
        for (const VkDeviceFaultAddressInfoEXT& address : addresses) {
            LOG_ERROR("vulkan", "wrong address {:#x}, kind {}", address.reportedAddress, static_cast<int>(address.addressType));
        }
        for (const VkDeviceFaultVendorInfoEXT& vendor : vendor_infos) {
            LOG_ERROR("vulkan", "{} ({:#x}, {:#x})", vendor.description, vendor.vendorFaultCode, vendor.vendorFaultData);
        }
    }
#endif
}

VKAPI_ATTR VkBool32 VKAPI_CALL Gpu::onMessage(VkDebugUtilsMessageSeverityFlagBitsEXT severity, VkDebugUtilsMessageTypeFlagsEXT types,
                                              const VkDebugUtilsMessengerCallbackDataEXT* data, void* user) {
    if ((types & VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT) != 0) {
        static_cast<Gpu*>(user)->m_validation_messages++;
    }
    std::string objects;
    for (std::uint32_t i = 0; i < data->objectCount; i++) {
        if (data->pObjects[i].pObjectName != nullptr) {
            objects += std::format("{}\"{}\"", objects.empty() ? " Objects: " : ", ", data->pObjects[i].pObjectName);
        }
    }
    const LogLevel level = severity >= VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT ? LOG_LEVEL_ERROR : LOG_LEVEL_WARNING;
    LOG_AT(level, "vulkan", "{}{}", data->pMessage, objects);
    return VK_FALSE;
}
