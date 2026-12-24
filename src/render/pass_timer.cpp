#include "pass_timer.hpp"

#include <algorithm>

PassTimer::~PassTimer() {
    if (m_times != VK_NULL_HANDLE) {
        m_gpu.vk.DestroyQueryPool(m_gpu.device, m_times, nullptr);
    }
}

#if OR64_DEV_TOOLS

std::vector<RenderStats::Pass> PassTimer::read() {
    std::vector<RenderStats::Pass> passes;
    if (m_names.empty()) {
        return passes;
    }
    std::vector<std::uint64_t> times(m_names.size() * 2);
    if (m_gpu.vk.GetQueryPoolResults(m_gpu.device, m_times, 0, static_cast<std::uint32_t>(times.size()), times.size() * sizeof(times[0]),
                                     times.data(), sizeof(times[0]), VK_QUERY_RESULT_64_BIT) != VK_SUCCESS) {
        return passes;
    }
    for (std::size_t i = 0; i < m_names.size(); i++) {
        auto pass = std::ranges::find(passes, m_names[i], &RenderStats::Pass::name);
        if (pass == passes.end()) {
            pass = passes.insert(passes.end(), {m_names[i], 0});
        }
        pass->gpu_ms += static_cast<double>(times[i * 2 + 1] - times[i * 2]) * m_gpu.properties.limits.timestampPeriod / 1e6;
    }
    return passes;
}

void PassTimer::start(VkCommandBuffer commands) {
    if (m_times == VK_NULL_HANDLE) {
        const VkQueryPoolCreateInfo info = {
            .sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO,
            .queryType = VK_QUERY_TYPE_TIMESTAMP,
            .queryCount = MOST_PASSES * 2,
        };
        require(m_gpu.vk.CreateQueryPool(m_gpu.device, &info, nullptr, &m_times), "CreateQueryPool");
        m_gpu.setName(VK_OBJECT_TYPE_QUERY_POOL, m_times, "pass times");
    }
    m_names.clear();
    m_gpu.vk.CmdResetQueryPool(commands, m_times, 0, MOST_PASSES * 2);
}

void PassTimer::begin(VkCommandBuffer commands, const char* name) {
    m_gpu.beginLabel(commands, name);
    m_is_measuring = m_names.size() < MOST_PASSES;
    if (m_is_measuring) {
        m_gpu.vk.CmdWriteTimestamp2(commands, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, m_times, static_cast<std::uint32_t>(m_names.size() * 2));
        m_names.push_back(name);
    }
}

void PassTimer::end(VkCommandBuffer commands) {
    if (m_is_measuring) {
        m_gpu.vk.CmdWriteTimestamp2(commands, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, m_times,
                                    static_cast<std::uint32_t>(m_names.size() * 2 - 1));
    }
    m_gpu.endLabel(commands);
}

#else

std::vector<RenderStats::Pass> PassTimer::read() { return {}; }
void PassTimer::start(VkCommandBuffer) {}
void PassTimer::begin(VkCommandBuffer, const char*) {}
void PassTimer::end(VkCommandBuffer) {}

#endif
