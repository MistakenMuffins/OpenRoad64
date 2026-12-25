// Windows and the pictures they show. Only for the renderer's own files.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "gpu.hpp"

struct SDL_Window;

// One window. Each has its own pictures to draw to (Vulkan's swapchain), so windows on screens of
// different speed don't wait for each other.
class WindowTarget {
public:
    enum class State {
        READY,      // image() can be drawn to
        WAITING,    // the screen still needs all pictures
        INVISIBLE,  // minimised
    };

    // Throws VulkanError if it can't be drawn to.
    WindowTarget(Gpu& gpu, SDL_Window* window, bool vsync);
    // Waits until the window's last picture was shown.
    ~WindowTarget();
    WindowTarget(const WindowTarget&) = delete;
    WindowTarget& operator=(const WindowTarget&) = delete;

    void setVsync(bool vsync);

    // Never waits. Stays READY until present().
    State prepare();
    // While WAITING: signalled when it becomes READY. Null if only asking again tells.
    VkFence waitingFor() const { return m_is_acquiring ? m_acquired_fence : VK_NULL_HANDLE; }

    VkImage image() const { return m_images[m_image].handle; }
    VkImageView view() const { return m_images[m_image].view; }
    VkFormat format() const { return m_format; }
    std::uint32_t width() const { return m_width; }
    std::uint32_t height() const { return m_height; }

    // The submission that draws to image() must wait for one semaphore and signal the other.
    VkSemaphore drawableSemaphore() const { return m_acquired; }
    VkSemaphore finishedSemaphore() const { return m_images[m_image].finished; }

    // After that submission: shows the pictures of these windows at the same time.
    static void present(Gpu& gpu, const std::vector<WindowTarget*>& windows);

private:
    struct Image {
        VkImage handle = VK_NULL_HANDLE;
        VkImageView view = VK_NULL_HANDLE;
        VkSemaphore finished = VK_NULL_HANDLE;
        VkFence shown = VK_NULL_HANDLE;  // signalled when the screen is done with it; only with present fences
        bool was_presented = false;
    };
    // A swapchain that was replaced, until the screen is done with its pictures.
    struct Old {
        VkSwapchainKHR swapchain = VK_NULL_HANDLE;
        std::vector<Image> images;
        std::uint64_t submission = 0;
    };

    bool makeSwapchain();
    VkExtent2D pictureSize(const VkSurfaceCapabilitiesKHR& able) const;
    VkPresentModeKHR presentMode() const;
    void addImage(VkImage handle);
    void giveUpImage();
    void retireSwapchain();
    bool isDone(const Old& old);
    void destroy(const Old& old);
    void destroyAll();
    VkSemaphore takeSemaphore();
    void waitForPresents();
    static void presentOn(Gpu& gpu, VkQueue queue, const std::vector<WindowTarget*>& windows);

    Gpu& m_gpu;
    SDL_Window* m_window;
    std::string m_name;
    bool m_vsync;
    VkQueue m_present_queue = VK_NULL_HANDLE;  // for the swapchain's kind of vsync
    VkSurfaceKHR m_surface = VK_NULL_HANDLE;
    VkSwapchainKHR m_swapchain = VK_NULL_HANDLE;
    VkFormat m_format = VK_FORMAT_UNDEFINED;
    VkColorSpaceKHR m_color_space = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
    std::uint32_t m_width = 0;
    std::uint32_t m_height = 0;
    bool m_is_outdated = true;

    std::vector<Image> m_images;
    std::vector<Old> m_old;
    std::uint32_t m_image = 0;
    bool m_is_acquiring = false;  // m_image is chosen, but the screen may still show it
    bool m_is_ready = false;
    VkSemaphore m_acquired = VK_NULL_HANDLE;
    VkFence m_acquired_fence = VK_NULL_HANDLE;
    // Semaphores that can be used again once the card has finished that submission.
    struct Used {
        VkSemaphore semaphore;
        std::uint64_t submission;
    };
    std::vector<Used> m_used_semaphores;
};
