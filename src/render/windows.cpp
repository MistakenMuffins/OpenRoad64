#include "windows.hpp"

#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>

#include <algorithm>
#include <format>

#include "debug/check.hpp"

namespace {

// One on the screen, one waiting for it, one being drawn.
constexpr std::uint32_t WANTED_IMAGES = 3;
constexpr std::uint64_t USUAL_WAIT = 2'000'000'000;  // ns: longer is worth a line in the log

VkFence makeFence(Gpu& gpu, const std::string& name) {
    const VkFenceCreateInfo info = {.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    VkFence fence = VK_NULL_HANDLE;
    require(gpu.vk.CreateFence(gpu.device, &info, nullptr, &fence), "CreateFence");
    gpu.setName(VK_OBJECT_TYPE_FENCE, fence, name);
    return fence;
}

VkSemaphore makeSemaphore(Gpu& gpu, const std::string& name) {
    const VkSemaphoreCreateInfo info = {.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
    VkSemaphore semaphore = VK_NULL_HANDLE;
    require(gpu.vk.CreateSemaphore(gpu.device, &info, nullptr, &semaphore), "CreateSemaphore");
    gpu.setName(VK_OBJECT_TYPE_SEMAPHORE, semaphore, name);
    return semaphore;
}

// Returns only when the card or the screen is done. On a busy PC that can take seconds, and going on
// sooner would destroy or reset what they still use.
void waitForFence(Gpu& gpu, VkFence fence, const std::string& window_name) {
    VkResult result = gpu.vk.WaitForFences(gpu.device, 1, &fence, VK_TRUE, USUAL_WAIT);
    if (result == VK_TIMEOUT) {
        LOG_INFO("render", "{}: the screen takes long", window_name);
        result = gpu.vk.WaitForFences(gpu.device, 1, &fence, VK_TRUE, UINT64_MAX);
    }
    require(result, "WaitForFences");
}

}  // namespace

WindowTarget::WindowTarget(Gpu& gpu, SDL_Window* window, bool vsync)
    : m_gpu(gpu), m_window(window), m_name(std::format("window {}", SDL_GetWindowID(window))), m_vsync(vsync) {
    if (!SDL_Vulkan_CreateSurface(window, gpu.instance, nullptr, &m_surface)) {
        throw VulkanError(VK_ERROR_INITIALIZATION_FAILED, std::format("{}: {}", m_name, SDL_GetError()));
    }
    try {
        VkBool32 can_present = VK_FALSE;
        gpu.vk.GetPhysicalDeviceSurfaceSupportKHR(gpu.card, gpu.queue_family, m_surface, &can_present);
        std::uint32_t count = 0;
        gpu.vk.GetPhysicalDeviceSurfaceFormatsKHR(gpu.card, m_surface, &count, nullptr);
        std::vector<VkSurfaceFormatKHR> formats(count);
        gpu.vk.GetPhysicalDeviceSurfaceFormatsKHR(gpu.card, m_surface, &count, formats.data());
        if (!can_present || formats.empty()) {
            throw VulkanError(VK_ERROR_FORMAT_NOT_SUPPORTED, m_name + " can't be shown by this card");
        }
        // Plain values: like the N64, we calculate with colours as the screen shows them.
        auto best = std::ranges::find_if(formats, [](const VkSurfaceFormatKHR& f) {
            return (f.format == VK_FORMAT_B8G8R8A8_UNORM || f.format == VK_FORMAT_R8G8B8A8_UNORM) &&
                   f.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
        });
        if (best == formats.end()) {
            best = formats.begin();
            LOG_WARNING("render", "{} has no usual colour format, so its colours may be wrong: {}", m_name, static_cast<int>(best->format));
        }
        m_format = best->format;
        m_color_space = best->colorSpace;
        m_acquired_fence = makeFence(gpu, m_name);
    } catch (...) {
        gpu.vk.DestroySurfaceKHR(gpu.instance, m_surface, nullptr);
        throw;
    }
}

WindowTarget::~WindowTarget() {
    try {
        destroyAll();
    } catch (const VulkanError& error) {
        // Only if the card is lost. Then nothing can be waited for any more.
        LOG_ERROR("render", "{} wasn't closed cleanly: {}", m_name, error.what());
    }
}

void WindowTarget::destroyAll() {
    retireSwapchain();
    m_gpu.waitFor(m_gpu.lastSubmitted());
    if (!m_gpu.has_present_fences) {
        waitForPresents();
    }
    for (const Old& old : m_old) {
        for (const Image& image : old.images) {
            if (image.shown != VK_NULL_HANDLE && image.was_presented) {
                waitForFence(m_gpu, image.shown, m_name);
            }
        }
        destroy(old);
    }
    for (const Used& used : m_used_semaphores) {
        m_gpu.vk.DestroySemaphore(m_gpu.device, used.semaphore, nullptr);
    }
    m_gpu.vk.DestroyFence(m_gpu.device, m_acquired_fence, nullptr);
    m_gpu.vk.DestroySurfaceKHR(m_gpu.instance, m_surface, nullptr);
}

// Without present fences there is no better way to know that the screen is done with a picture.
void WindowTarget::waitForPresents() {
    m_gpu.vk.QueueWaitIdle(m_gpu.present_queue_vsync);
    m_gpu.vk.QueueWaitIdle(m_gpu.present_queue);
}

void WindowTarget::setVsync(bool vsync) {
    m_is_outdated |= vsync != m_vsync;
    m_vsync = vsync;
}

VkSemaphore WindowTarget::takeSemaphore() {
    if (m_used_semaphores.empty() || m_used_semaphores.front().submission > m_gpu.lastFinished()) {
        return makeSemaphore(m_gpu, m_name + " drawable");
    }
    const VkSemaphore semaphore = m_used_semaphores.front().semaphore;
    m_used_semaphores.erase(m_used_semaphores.begin());
    return semaphore;
}

// Before the swapchain goes away: an image may have been asked for, but not drawn to.
void WindowTarget::giveUpImage() {
    if (!m_is_acquiring && !m_is_ready) {
        return;
    }
    if (m_is_acquiring) {
        waitForFence(m_gpu, m_acquired_fence, m_name);
        m_gpu.vk.ResetFences(m_gpu.device, 1, &m_acquired_fence);
    }
    m_is_acquiring = false;
    m_is_ready = false;
    // It is signalled and nobody waited for it, so it can't be used again.
    m_gpu.vk.DestroySemaphore(m_gpu.device, m_acquired, nullptr);
    m_acquired = VK_NULL_HANDLE;
}

void WindowTarget::retireSwapchain() {
    giveUpImage();
    if (m_swapchain != VK_NULL_HANDLE) {
        m_old.push_back({m_swapchain, std::move(m_images), m_gpu.lastSubmitted()});
        m_swapchain = VK_NULL_HANDLE;
        m_images.clear();
    }
}

bool WindowTarget::isDone(const Old& old) {
    if (old.submission > m_gpu.lastFinished()) {
        return false;
    }
    if (!m_gpu.has_present_fences) {
        waitForPresents();
        return true;
    }
    return std::ranges::all_of(old.images, [&](const Image& image) {
        return !image.was_presented || m_gpu.vk.GetFenceStatus(m_gpu.device, image.shown) == VK_SUCCESS;
    });
}

void WindowTarget::destroy(const Old& old) {
    for (const Image& image : old.images) {
        m_gpu.vk.DestroyImageView(m_gpu.device, image.view, nullptr);
        m_gpu.vk.DestroySemaphore(m_gpu.device, image.finished, nullptr);
        m_gpu.vk.DestroyFence(m_gpu.device, image.shown, nullptr);
    }
    m_gpu.vk.DestroySwapchainKHR(m_gpu.device, old.swapchain, nullptr);
}

// False while the window has no size.
VkExtent2D WindowTarget::pictureSize(const VkSurfaceCapabilitiesKHR& able) const {
    if (able.currentExtent.width != UINT32_MAX) {
        return able.currentExtent;
    }
    // Some systems leave the size to us.
    int width = 0;
    int height = 0;
    SDL_GetWindowSizeInPixels(m_window, &width, &height);
    return {std::clamp(static_cast<std::uint32_t>(width), able.minImageExtent.width, able.maxImageExtent.width),
            std::clamp(static_cast<std::uint32_t>(height), able.minImageExtent.height, able.maxImageExtent.height)};
}

VkPresentModeKHR WindowTarget::presentMode() const {
    std::uint32_t count = 0;
    m_gpu.vk.GetPhysicalDeviceSurfacePresentModesKHR(m_gpu.card, m_surface, &count, nullptr);
    std::vector<VkPresentModeKHR> modes(count);
    m_gpu.vk.GetPhysicalDeviceSurfacePresentModesKHR(m_gpu.card, m_surface, &count, modes.data());
    VkPresentModeKHR mode = VK_PRESENT_MODE_FIFO_KHR;  // with vsync; always there
    if (!m_vsync) {
        for (const VkPresentModeKHR better : {VK_PRESENT_MODE_MAILBOX_KHR, VK_PRESENT_MODE_IMMEDIATE_KHR}) {
            if (std::ranges::find(modes, better) != modes.end()) {
                mode = better;
            }
        }
    }
    return mode;
}

// With all that belongs to it. What is made before something fails is in m_images already, so it is destroyed too.
void WindowTarget::addImage(VkImage handle) {
    Image& image = m_images.emplace_back();
    image.handle = handle;
    m_gpu.setName(VK_OBJECT_TYPE_IMAGE, handle, m_name);
    const VkImageViewCreateInfo view_info = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
        .image = handle,
        .viewType = VK_IMAGE_VIEW_TYPE_2D,
        .format = m_format,
        .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1},
    };
    require(m_gpu.vk.CreateImageView(m_gpu.device, &view_info, nullptr, &image.view), "CreateImageView");
    m_gpu.setName(VK_OBJECT_TYPE_IMAGE_VIEW, image.view, m_name);
    image.finished = makeSemaphore(m_gpu, m_name + " finished");
    if (m_gpu.has_present_fences) {
        image.shown = makeFence(m_gpu, m_name + " shown");
    }
}

bool WindowTarget::makeSwapchain() {
    VkSurfaceCapabilitiesKHR able{};
    require(m_gpu.vk.GetPhysicalDeviceSurfaceCapabilitiesKHR(m_gpu.card, m_surface, &able), "GetPhysicalDeviceSurfaceCapabilities");
    const VkExtent2D size = pictureSize(able);
    if (size.width == 0 || size.height == 0) {
        return false;
    }

    const VkPresentModeKHR mode = presentMode();
    std::uint32_t image_count = std::max(WANTED_IMAGES, able.minImageCount);
    if (able.maxImageCount > 0) {
        image_count = std::min(image_count, able.maxImageCount);
    }

    const VkSwapchainKHR old = m_swapchain;
    const VkSwapchainCreateInfoKHR info = {
        .sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR,
        .surface = m_surface,
        .minImageCount = image_count,
        .imageFormat = m_format,
        .imageColorSpace = m_color_space,
        .imageExtent = size,
        .imageArrayLayers = 1,
        .imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,
        .preTransform = able.currentTransform,
        .compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR,
        .presentMode = mode,
        .clipped = VK_TRUE,
        .oldSwapchain = old,
    };
    giveUpImage();
    VkSwapchainKHR made = VK_NULL_HANDLE;
    const VkResult result = m_gpu.vk.CreateSwapchainKHR(m_gpu.device, &info, nullptr, &made);
    retireSwapchain();  // the old one is of no use now, whether that worked or not
    if (result == VK_ERROR_OUT_OF_DATE_KHR || result == VK_ERROR_INITIALIZATION_FAILED) {
        return false;  // the size changed just now: try again next time
    }
    require(result, "CreateSwapchain");
    m_swapchain = made;
    m_present_queue = m_vsync ? m_gpu.present_queue_vsync : m_gpu.present_queue;
    m_width = size.width;
    m_height = size.height;
    m_gpu.setName(VK_OBJECT_TYPE_SWAPCHAIN_KHR, m_swapchain, m_name);

    std::uint32_t count = 0;
    require(m_gpu.vk.GetSwapchainImagesKHR(m_gpu.device, m_swapchain, &count, nullptr), "GetSwapchainImages");
    std::vector<VkImage> handles(count);
    require(m_gpu.vk.GetSwapchainImagesKHR(m_gpu.device, m_swapchain, &count, handles.data()), "GetSwapchainImages");
    for (const VkImage handle : handles) {
        addImage(handle);
    }
    LOG_DEBUG("render", "{}: {}x{}, {} pictures, mode {}", m_name, m_width, m_height, count, static_cast<int>(mode));
    return true;
}

WindowTarget::State WindowTarget::prepare() {
    std::erase_if(m_old, [&](const Old& old) {
        const bool is_done = isDone(old);
        if (is_done) {
            destroy(old);
        }
        return is_done;
    });

    int width = 0;
    int height = 0;
    SDL_GetWindowSizeInPixels(m_window, &width, &height);
    if ((SDL_GetWindowFlags(m_window) & SDL_WINDOW_MINIMIZED) != 0 || width <= 0 || height <= 0) {
        return State::INVISIBLE;
    }
    if (static_cast<std::uint32_t>(width) != m_width || static_cast<std::uint32_t>(height) != m_height) {
        m_is_outdated = true;
    }
    if (m_is_outdated || m_swapchain == VK_NULL_HANDLE) {
        if (!makeSwapchain()) {
            return State::INVISIBLE;
        }
        m_is_outdated = false;
    }

    if (!m_is_ready && !m_is_acquiring) {
        if (m_acquired == VK_NULL_HANDLE) {
            m_acquired = takeSemaphore();
        }
        const VkResult result = m_gpu.vk.AcquireNextImageKHR(m_gpu.device, m_swapchain, 0, m_acquired, m_acquired_fence, &m_image);
        if (result == VK_NOT_READY || result == VK_TIMEOUT) {
            return State::WAITING;
        }
        if (result == VK_ERROR_OUT_OF_DATE_KHR) {
            m_is_outdated = true;
            return State::WAITING;
        }
        require(result, "AcquireNextImage");
        m_is_outdated = result == VK_SUBOPTIMAL_KHR;  // still good for this picture
        m_is_acquiring = true;
    }
    if (m_is_acquiring) {
        // Some drivers give out an image long before the screen is done with it. Drawing to it now would
        // make the card wait, and with it all other windows.
        const VkResult result = m_gpu.vk.GetFenceStatus(m_gpu.device, m_acquired_fence);
        require(result, "GetFenceStatus");
        if (result == VK_NOT_READY) {
            return State::WAITING;
        }
        require(m_gpu.vk.ResetFences(m_gpu.device, 1, &m_acquired_fence), "ResetFences");
        m_is_acquiring = false;
        m_is_ready = true;
    }
    return State::READY;
}

void WindowTarget::present(Gpu& gpu, const std::vector<WindowTarget*>& windows) {
    std::vector<WindowTarget*> rest = windows;
    while (!rest.empty()) {
        const VkQueue queue = rest.front()->m_present_queue;
        const auto others = std::stable_partition(rest.begin(), rest.end(), [&](const WindowTarget* w) { return w->m_present_queue == queue; });
        presentOn(gpu, queue, {rest.begin(), others});
        rest.erase(rest.begin(), others);
    }
}

void WindowTarget::presentOn(Gpu& gpu, VkQueue queue, const std::vector<WindowTarget*>& windows) {
    std::vector<VkSwapchainKHR> swapchains;
    std::vector<std::uint32_t> numbers;
    std::vector<VkSemaphore> semaphores;
    std::vector<VkFence> fences;
    for (WindowTarget* const window : windows) {
        CHECK(window->m_is_ready, "a window is shown without having been drawn");
        Image& image = window->m_images[window->m_image];
        swapchains.push_back(window->m_swapchain);
        numbers.push_back(window->m_image);
        semaphores.push_back(image.finished);
        if (gpu.has_present_fences) {
            if (image.was_presented) {
                // We got the image back, so the screen is done with it: this doesn't wait long.
                waitForFence(gpu, image.shown, window->m_name);
                require(gpu.vk.ResetFences(gpu.device, 1, &image.shown), "ResetFences");
            }
            fences.push_back(image.shown);
        }
        image.was_presented = true;
        // The submission that waits for it was the last one.
        window->m_used_semaphores.push_back({window->m_acquired, gpu.lastSubmitted()});
        window->m_acquired = VK_NULL_HANDLE;
        window->m_is_ready = false;
    }
    std::vector<VkResult> results(windows.size(), VK_SUCCESS);
    const VkSwapchainPresentFenceInfoEXT fence_info = {
        .sType = VK_STRUCTURE_TYPE_SWAPCHAIN_PRESENT_FENCE_INFO_EXT,
        .swapchainCount = static_cast<std::uint32_t>(fences.size()),
        .pFences = fences.data(),
    };
    const VkPresentInfoKHR info = {
        .sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR,
        .pNext = gpu.has_present_fences ? &fence_info : nullptr,
        .waitSemaphoreCount = static_cast<std::uint32_t>(semaphores.size()),
        .pWaitSemaphores = semaphores.data(),
        .swapchainCount = static_cast<std::uint32_t>(swapchains.size()),
        .pSwapchains = swapchains.data(),
        .pImageIndices = numbers.data(),
        .pResults = results.data(),
    };
    const VkResult all = gpu.vk.QueuePresentKHR(queue, &info);
    if (all == VK_ERROR_DEVICE_LOST) {
        require(all, "QueuePresent");
    }
    for (std::size_t i = 0; i < windows.size(); i++) {
        if (results[i] == VK_SUBOPTIMAL_KHR || results[i] == VK_ERROR_OUT_OF_DATE_KHR) {
            windows[i]->m_is_outdated = true;
        } else {
            require(results[i], "QueuePresent");
        }
    }
}
