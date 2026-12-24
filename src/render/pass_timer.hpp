// How long the card takes for each part of a frame, in developer builds. Only for the renderer's own files.
#pragma once

#include <cstdint>
#include <vector>

#include "gpu.hpp"
#include "renderer.hpp"

// For one frame at a time; each frame that can be in flight has its own. Also names the passes in the
// command buffer. Does nothing in the final build.
class PassTimer {
public:
    explicit PassTimer(Gpu& gpu) : m_gpu(gpu) {}
    ~PassTimer();
    PassTimer(const PassTimer&) = delete;
    PassTimer& operator=(const PassTimer&) = delete;

    // The card must be done with the last frame that used this. Passes of the same name are added up.
    std::vector<RenderStats::Pass> read();
    // Before the first pass of a frame.
    void start(VkCommandBuffer commands);
    // The name must be a literal. One pass at a time.
    void begin(VkCommandBuffer commands, const char* name);
    void end(VkCommandBuffer commands);

private:
    static constexpr std::uint32_t MOST_PASSES = 256;  // further ones are only not measured

    Gpu& m_gpu;
    VkQueryPool m_times = VK_NULL_HANDLE;
    std::vector<const char*> m_names;
    [[maybe_unused]] bool m_is_measuring = false;
};
