#include "renderer.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstring>
#include <optional>

#include "debug/check.hpp"
#include "pass_timer.hpp"
#include "pipelines.hpp"
#include "scene_drawer.hpp"
#include "shadow_maps.hpp"
#include "stores.hpp"
#include "uploads.hpp"
#include "view_images.hpp"
#include "windows.hpp"

struct RenderWindow {
    std::unique_ptr<WindowTarget> target;
};
struct RenderImage {
    Image image;
    bool was_drawn = false;
};

namespace {

using Clock = std::chrono::steady_clock;

// The CPU prepares a frame while the card draws the one before. More would only add delay.
constexpr int FRAMES_IN_FLIGHT = 2;
constexpr auto LONGEST_WAIT = std::chrono::milliseconds(100);  // for the screens
constexpr int N64_ROWS = 240;

// Who draws to an image, and how.
constexpr VkPipelineStageFlags2 COLOR_STAGE = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
constexpr VkAccessFlags2 COLOR_USE = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT;
constexpr VkPipelineStageFlags2 DEPTH_STAGE = VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
constexpr VkAccessFlags2 DEPTH_USE = VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT;

double msSince(Clock::time_point start) { return std::chrono::duration<double, std::milli>(Clock::now() - start).count(); }

void changeLayout(Gpu& gpu, VkCommandBuffer commands, const Image& image, VkImageAspectFlags aspect, VkPipelineStageFlags2 from,
                  VkAccessFlags2 written, VkPipelineStageFlags2 to, VkAccessFlags2 used, VkImageLayout old_layout, VkImageLayout new_layout) {
    const VkImageMemoryBarrier2 barrier = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
        .srcStageMask = from,
        .srcAccessMask = written,
        .dstStageMask = to,
        .dstAccessMask = used,
        .oldLayout = old_layout,
        .newLayout = new_layout,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .image = image.handle,
        .subresourceRange = {aspect, 0, 1, 0, 1},
    };
    const VkDependencyInfo info = {.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO, .imageMemoryBarrierCount = 1, .pImageMemoryBarriers = &barrier};
    gpu.vk.CmdPipelineBarrier2(commands, &info);
}

void setViewport(Gpu& gpu, VkCommandBuffer commands, const PixelRect& rect) {
    const VkViewport viewport = {static_cast<float>(rect.left), static_cast<float>(rect.top), static_cast<float>(rect.width()),
                                 static_cast<float>(rect.height()), 0, 1};
    gpu.vk.CmdSetViewport(commands, 0, 1, &viewport);
}

void setScissor(Gpu& gpu, VkCommandBuffer commands, const PixelRect& rect) {
    const VkRect2D scissor = {{rect.left, rect.top}, {static_cast<std::uint32_t>(rect.width()), static_cast<std::uint32_t>(rect.height())}};
    gpu.vk.CmdSetScissor(commands, 0, 1, &scissor);
}

// Neighbours share an edge, so there is no gap between them.
PixelRect rectOf(const View& view, int width, int height) {
    const auto pixel = [](float part, int size) { return static_cast<int>(std::lround(std::clamp(part, 0.0f, 1.0f) * size)); };
    return {pixel(view.left, width), pixel(view.top, height), pixel(view.right, width), pixel(view.bottom, height)};
}

}  // namespace

PictureArea pictureAreaIn(int width, int height, float aspect_ratio) {
    constexpr float NEARLY = 0.02f;
    if (aspect_ratio == FILLS_WINDOW || std::abs(static_cast<float>(width) / static_cast<float>(std::max(height, 1)) / aspect_ratio - 1) < NEARLY) {
        return {0, 0, width, height};
    }
    const int wide = std::clamp(static_cast<int>(std::lround(height * aspect_ratio)), 1, std::max(width, 1));
    const int high = std::clamp(static_cast<int>(std::lround(width / aspect_ratio)), 1, std::max(height, 1));
    return {(width - wide) / 2, (height - high) / 2, wide, high};
}

// Destroyed from the last to the first, so what is used stands above what uses it.
struct Renderer::Parts {
    // What one frame in flight needs.
    struct Slot {
        explicit Slot(Gpu& gpu) : memory(gpu), timer(gpu) {}
        FrameMemory memory;
        PassTimer timer;
        std::uint64_t submission = 0;
    };
    // A frame that can be drawn now, and where to.
    struct Target {
        const Frame* frame = nullptr;
        WindowTarget* window = nullptr;
        RenderImage* image = nullptr;  // if it isn't a window
        Image output;
        PixelRect picture;
        std::optional<ViewImages> views;  // none if there is nothing but the overlay
        std::vector<PixelRect> rects;  // of the views
        std::vector<SceneDrawer::ViewDraws> draws;
        std::vector<SceneDrawer::ViewDraws> shadows;  // for each view, if the player wants them
        std::vector<std::vector<SceneDrawer::ViewDraws>> lamp_shadows;  // the same for its lamps
    };

    explicit Parts(const RendererOptions& options) : gpu(options) {}
    ~Parts();

    DrawResult draw(std::span<const Frame> frames);
    std::vector<Target> chooseTargets(std::span<const Frame> frames);
    void prepare(Target& target, Slot& slot);
    void drawShadows(const Target& target, Slot& slot, VkCommandBuffer commands);
    // Into a map that is divided into so many parts across and down, one for each of `draws`.
    void drawShadowMap(const Image& map, std::span<const SceneDrawer::ViewDraws> draws, int parts, VkCommandBuffer commands);
    void drawViews(const Target& target, Slot& slot, VkCommandBuffer commands);
    void gatherWindowLight(const Target& target, VkCommandBuffer commands);
    void drawHalos(const Target& target, bool has_halos, bool has_windows, VkCommandBuffer commands);
    void drawRuns(const std::vector<SceneDrawer::Run>& runs, const SceneDrawer::ViewDraws& draws, VkSampleCountFlagBits samples_drawn,
                  VkCommandBuffer commands);
    void drawFinish(const Target& target, Slot& slot, VkCommandBuffer commands);
    void drawOverlay(const Target& target, Slot& slot, VkCommandBuffer commands);
    void usePipeline(VkCommandBuffer commands, PipelineKind kind, VkFormat format, VkSampleCountFlagBits samples_drawn);
    void push(VkCommandBuffer commands, const GpuDraw& draw);
    VkSampleCountFlagBits samples() const;
    void warmUp();

    // Runs something that uses Vulkan. If that fails, logs why and returns `otherwise`.
    template <typename Result, typename Work>
    Result guarded(const char* what, Result otherwise, Work work) {
        if (is_lost) {
            return otherwise;
        }
        try {
            return work();
        } catch (const VulkanError& error) {
            LOG_ERROR("render", "{} failed: {}", what, error.what());
            if (error.result == VK_ERROR_DEVICE_LOST) {
                is_lost = true;
                gpu.logLostDevice();
            }
        }
        return otherwise;
    }

    Gpu gpu;
    Uploader uploader{gpu};
    TextureStore textures{gpu, uploader};
    ModelStore models{gpu, uploader, textures};
    Pipelines pipelines{gpu, textures.layout()};
    SceneDrawer drawer{textures, models};
    ViewImagePool view_images{gpu, textures};
    ShadowMaps shadow_maps{gpu, textures, "shadows"};
    ShadowMaps lamp_maps{gpu, textures, "shadows of lamps"};
    CommandBuffers command_buffers{gpu, "frame"};
    std::array<std::unique_ptr<Slot>, FRAMES_IN_FLIGHT> slots{std::make_unique<Slot>(gpu), std::make_unique<Slot>(gpu)};
    int next_slot = 0;
    SlotList<RenderWindow> windows;
    SlotList<RenderImage> images;

    RenderSettings settings;
    RenderStats stats;
    bool is_lost = false;
};

Renderer::Parts::~Parts() {
    windows.clear();
    for (const auto [id, image] : images) {
        gpu.retire([this, handles = image.image] { gpu.destroy(handles); });
    }
    gpu.drain();
}

VkSampleCountFlagBits Renderer::Parts::samples() const {
    const VkSampleCountFlags able = gpu.properties.limits.framebufferColorSampleCounts & gpu.properties.limits.framebufferDepthSampleCounts;
    for (int count = 8; count > 1; count /= 2) {
        if (count <= settings.anti_aliasing && (able & static_cast<VkSampleCountFlags>(count)) != 0) {
            return static_cast<VkSampleCountFlagBits>(count);
        }
    }
    return VK_SAMPLE_COUNT_1_BIT;
}

// Makes the pipelines for the settings, so that the game doesn't stop for them in the middle of a race.
void Renderer::Parts::warmUp() {
    for (const PipelineKind kind : {PipelineKind::SOLID, PipelineKind::CUT_OUT, PipelineKind::DECAL, PipelineKind::SEE_THROUGH,
                                    PipelineKind::SPRITE, PipelineKind::BACKGROUND, PipelineKind::BEAM, PipelineKind::FALLING}) {
        pipelines.get(kind, VIEW_FORMAT, samples());
    }
    if (settings.has_halos) {
        pipelines.get(PipelineKind::HALO, VIEW_FORMAT, VK_SAMPLE_COUNT_1_BIT);
        pipelines.get(PipelineKind::WINDOW_LIGHT, GLOW_FORMAT, VK_SAMPLE_COUNT_1_BIT);
        pipelines.get(PipelineKind::WINDOW_SPREAD, GLOW_FORMAT, VK_SAMPLE_COUNT_1_BIT);
        pipelines.get(PipelineKind::WINDOW_GLOW, VIEW_FORMAT, VK_SAMPLE_COUNT_1_BIT);
    }
    if (settings.has_shadows) {
        pipelines.get(PipelineKind::SHADOW_SOLID, VIEW_FORMAT, VK_SAMPLE_COUNT_1_BIT);
        pipelines.get(PipelineKind::SHADOW_CUT_OUT, VIEW_FORMAT, VK_SAMPLE_COUNT_1_BIT);
    }
    for (const auto [id, window] : windows) {
        pipelines.get(PipelineKind::FINISH, window.target->format(), VK_SAMPLE_COUNT_1_BIT);
        pipelines.get(PipelineKind::OVERLAY, window.target->format(), VK_SAMPLE_COUNT_1_BIT);
    }
}

// --- Drawing ---

// Waits only if there is nothing at all that could be drawn now.
std::vector<Renderer::Parts::Target> Renderer::Parts::chooseTargets(std::span<const Frame> frames) {
    std::vector<Target> targets;
    const Clock::time_point start = Clock::now();
    while (true) {
        std::vector<VkFence> waiting;
        bool is_waiting = false;
        for (const Frame& frame : frames) {
            Target target;
            target.frame = &frame;
            if (RenderWindow* const window = windows.find(frame.window)) {
                const WindowTarget::State state = window->target->prepare();
                if (state == WindowTarget::State::WAITING) {
                    is_waiting = true;
                    if (window->target->waitingFor() != VK_NULL_HANDLE) {
                        waiting.push_back(window->target->waitingFor());
                    }
                }
                if (state != WindowTarget::State::READY) {
                    continue;
                }
                target.window = window->target.get();
                target.output.handle = target.window->image();
                target.output.view = target.window->view();
                target.output.info = {.width = target.window->width(), .height = target.window->height(), .format = target.window->format()};
            } else if (RenderImage* const image = images.find(frame.image)) {
                target.image = image;
                target.output = image->image;
            } else {
                LOG_WARNING("render", "a frame has no window or image to draw to");
                continue;
            }
            CHECK(std::ranges::none_of(targets, [&](const Target& t) { return t.output.handle == target.output.handle; }),
                  "two frames for the same window");
            targets.push_back(std::move(target));
        }
        if (!targets.empty() || !is_waiting || Clock::now() - start > LONGEST_WAIT) {
            break;
        }
        constexpr std::uint64_t SHORT_WAIT = 2'000'000;  // ns: another window may become ready meanwhile
        if (waiting.empty()) {
            SDL_DelayPrecise(200'000);
        } else {
            gpu.vk.WaitForFences(gpu.device, static_cast<std::uint32_t>(waiting.size()), waiting.data(), VK_FALSE, SHORT_WAIT);
        }
    }
    stats.wait_ms += msSince(start);
    return targets;
}

void Renderer::Parts::prepare(Target& target, Slot& slot) {
    const int width = static_cast<int>(target.output.info.width);
    const int height = static_cast<int>(target.output.info.height);
    const PictureArea area = pictureAreaIn(width, height, settings.aspect_ratio);
    target.picture = {area.left, area.top, area.left + area.width, area.top + area.height};
    if (target.frame->views.empty()) {
        return;
    }
    int view_width = target.picture.width();
    int view_height = target.picture.height();
    if (settings.internal_resolution > 0) {
        const int most = static_cast<int>(gpu.properties.limits.maxImageDimension2D);
        const float aspect = static_cast<float>(view_width) / static_cast<float>(view_height);
        view_height = std::min(settings.internal_resolution * N64_ROWS, most);
        view_width = std::clamp(static_cast<int>(std::lround(static_cast<float>(view_height) * aspect)), 1, most);
    }
    target.views = view_images.get(view_width, view_height, samples());
    for (const View& view : target.frame->views) {
        const PixelRect rect = rectOf(view, view_width, view_height);
        target.rects.push_back(rect);
        if (rect.width() <= 0 || rect.height() <= 0 || view.scene == nullptr) {
            target.draws.emplace_back();
            target.shadows.emplace_back();
            target.lamp_shadows.emplace_back();
            continue;
        }
        const PixelRect all = {0, 0, view_width, view_height};
        if (settings.has_shadows) {
            const std::uint32_t map = shadow_maps.get(target.shadows.size()).texture;
            const SceneDrawer::ViewDraws& shadows = target.shadows.emplace_back(drawer.prepareShadows(view, settings, slot.memory));
            const auto& of_lamps = target.lamp_shadows.emplace_back(drawer.prepareLampShadows(view, settings, slot.memory));
            const std::uint32_t lamp_map = of_lamps.empty() ? NO_TEXTURE : lamp_maps.get(target.lamp_shadows.size() - 1).texture;
            target.draws.push_back(drawer.prepareView(view, rect, all, settings, slot.memory, target.views->depth_texture, &shadows, map, lamp_map));
        } else {
            target.draws.push_back(drawer.prepareView(view, rect, all, settings, slot.memory, target.views->depth_texture));
        }
        stats.instances_drawn += target.draws.back().instances;
        stats.triangles_drawn += target.draws.back().triangles;
    }
}

void Renderer::Parts::usePipeline(VkCommandBuffer commands, PipelineKind kind, VkFormat format, VkSampleCountFlagBits samples_drawn) {
    gpu.vk.CmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipelines.get(kind, format, samples_drawn));
}

void Renderer::Parts::push(VkCommandBuffer commands, const GpuDraw& draw) {
    gpu.vk.CmdPushConstants(commands, pipelines.layout(), VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(draw), &draw);
}

void Renderer::Parts::drawRuns(const std::vector<SceneDrawer::Run>& runs, const SceneDrawer::ViewDraws& draws, VkSampleCountFlagBits samples_drawn,
                               VkCommandBuffer commands) {
    for (const SceneDrawer::Run& run : runs) {
        usePipeline(commands, run.kind, VIEW_FORMAT, samples_drawn);
        constexpr std::uint32_t SIZE = sizeof(VkDrawIndexedIndirectCommand);
        const std::uint64_t offset = draws.commands_offset + std::uint64_t(run.first) * SIZE;
        if (run.kind == PipelineKind::SPRITE) {
            gpu.vk.CmdDrawIndirect(commands, draws.commands, offset, run.count, SIZE);
        } else {
            gpu.vk.CmdDrawIndexedIndirect(commands, draws.commands, offset, run.count, SIZE);
        }
    }
}

// The world as the sun sees it, one map for each view, and as its lamps do. The views read them.
void Renderer::Parts::drawShadows(const Target& target, Slot& slot, VkCommandBuffer commands) {
    if (models.indices().handle == VK_NULL_HANDLE) {
        return;
    }
    slot.timer.begin(commands, "shadows");
    gpu.vk.CmdBindIndexBuffer(commands, models.indices().handle, 0, VK_INDEX_TYPE_UINT32);
    for (std::size_t i = 0; i < target.shadows.size(); i++) {
        if (target.shadows[i].view != 0) {
            drawShadowMap(shadow_maps.get(i).image, {&target.shadows[i], 1}, 1, commands);
        }
    }
    slot.timer.end(commands);
    slot.timer.begin(commands, "shadows of lamps");
    for (std::size_t i = 0; i < target.lamp_shadows.size(); i++) {
        if (!target.lamp_shadows[i].empty()) {
            drawShadowMap(lamp_maps.get(i).image, target.lamp_shadows[i], static_cast<int>(LAMP_MAPS_ACROSS), commands);
        }
    }
    slot.timer.end(commands);
}

void Renderer::Parts::drawShadowMap(const Image& map, std::span<const SceneDrawer::ViewDraws> draws, int parts, VkCommandBuffer commands) {
    constexpr VkPipelineStageFlags2 READERS = VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
    changeLayout(gpu, commands, map, VK_IMAGE_ASPECT_DEPTH_BIT, READERS | DEPTH_STAGE, VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT, DEPTH_STAGE,
                 DEPTH_USE, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL);
    const VkRenderingAttachmentInfo depth = {
        .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,
        .imageView = map.view,
        .imageLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL,
        .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
        .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
        .clearValue = {.depthStencil = {0, 0}},  // as far from the light as can be
    };
    const VkRenderingInfo rendering = {
        .sType = VK_STRUCTURE_TYPE_RENDERING_INFO,
        .renderArea = {{0, 0}, {SHADOW_MAP_SIZE, SHADOW_MAP_SIZE}},
        .layerCount = 1,
        .pDepthAttachment = &depth,
    };
    gpu.vk.CmdBeginRendering(commands, &rendering);
    const int size = static_cast<int>(SHADOW_MAP_SIZE) / parts;
    for (int i = 0; i < static_cast<int>(draws.size()); i++) {
        const int left = i % parts * size, top = i / parts * size;
        const PixelRect part = {left, top, left + size, top + size};
        setViewport(gpu, commands, part);
        setScissor(gpu, commands, part);
        const SceneDrawer::ViewDraws& drawn = draws[static_cast<std::size_t>(i)];
        push(commands, {.view = drawn.view});
        drawRuns(drawn.solid, drawn, VK_SAMPLE_COUNT_1_BIT, commands);
        drawRuns(drawn.cut_out, drawn, VK_SAMPLE_COUNT_1_BIT, commands);
    }
    gpu.vk.CmdEndRendering(commands);
    changeLayout(gpu, commands, map, VK_IMAGE_ASPECT_DEPTH_BIT, DEPTH_STAGE, VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT, READERS,
                 VK_ACCESS_2_SHADER_SAMPLED_READ_BIT, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
}

void Renderer::Parts::drawViews(const Target& target, Slot& slot, VkCommandBuffer commands) {
    const ViewImages& into = *target.views;
    const bool has_samples = into.samples != VK_SAMPLE_COUNT_1_BIT;
    const bool has_halos = std::ranges::any_of(target.draws, [](const SceneDrawer::ViewDraws& draws) { return draws.halos > 0; });
    const bool has_windows = std::ranges::any_of(target.draws, &SceneDrawer::ViewDraws::windows_glow);
    const bool keeps_depth = has_halos || std::ranges::any_of(target.draws, &SceneDrawer::ViewDraws::is_hot);  // for shaders
    constexpr VkPipelineStageFlags2 READERS = VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
    // What was in them isn't needed. The last window that used them has read them in its fragment shader.
    changeLayout(gpu, commands, into.color, VK_IMAGE_ASPECT_COLOR_BIT, COLOR_STAGE | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, COLOR_USE,
                 COLOR_STAGE, COLOR_USE, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    // The depth of several samples is brought together where colours are, says Vulkan.
    changeLayout(gpu, commands, into.depth, VK_IMAGE_ASPECT_DEPTH_BIT, DEPTH_STAGE | COLOR_STAGE | READERS, DEPTH_USE | COLOR_USE,
                 DEPTH_STAGE | COLOR_STAGE, DEPTH_USE | COLOR_USE, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL);
    if (has_samples) {
        changeLayout(gpu, commands, into.depth_samples, VK_IMAGE_ASPECT_DEPTH_BIT, DEPTH_STAGE, DEPTH_USE, DEPTH_STAGE, DEPTH_USE,
                     VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL);
        changeLayout(gpu, commands, into.color_samples, VK_IMAGE_ASPECT_COLOR_BIT, COLOR_STAGE, COLOR_USE, COLOR_STAGE, COLOR_USE,
                     VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    }

    const PixelRect all = {0, 0, static_cast<int>(into.width), static_cast<int>(into.height)};
    const VkRenderingAttachmentInfo color = {
        .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,
        .imageView = has_samples ? into.color_samples.view : into.color.view,
        .imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
        .resolveMode = has_samples ? VK_RESOLVE_MODE_AVERAGE_BIT : VK_RESOLVE_MODE_NONE,
        .resolveImageView = has_samples ? into.color.view : VK_NULL_HANDLE,
        .resolveImageLayout = has_samples ? VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL : VK_IMAGE_LAYOUT_UNDEFINED,
        .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
        .storeOp = has_samples ? VK_ATTACHMENT_STORE_OP_DONT_CARE : VK_ATTACHMENT_STORE_OP_STORE,
        .clearValue = {.color = {.float32 = {0, 0, 0, 1}}},
    };
    const VkRenderingAttachmentInfo depth = {
        .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,
        .imageView = has_samples ? into.depth_samples.view : into.depth.view,
        .imageLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL,
        .resolveMode = has_samples && keeps_depth ? VK_RESOLVE_MODE_SAMPLE_ZERO_BIT : VK_RESOLVE_MODE_NONE,
        .resolveImageView = has_samples && keeps_depth ? into.depth.view : VK_NULL_HANDLE,
        .resolveImageLayout = has_samples && keeps_depth ? VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL : VK_IMAGE_LAYOUT_UNDEFINED,
        .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
        .storeOp = !has_samples && keeps_depth ? VK_ATTACHMENT_STORE_OP_STORE : VK_ATTACHMENT_STORE_OP_DONT_CARE,
        .clearValue = {.depthStencil = {0, 0}},  // infinitely far
    };
    const VkRenderingInfo rendering = {
        .sType = VK_STRUCTURE_TYPE_RENDERING_INFO,
        .renderArea = {{0, 0}, {into.width, into.height}},
        .layerCount = 1,
        .colorAttachmentCount = 1,
        .pColorAttachments = &color,
        .pDepthAttachment = &depth,
    };
    slot.timer.begin(commands, "views");
    gpu.vk.CmdBeginRendering(commands, &rendering);
    setViewport(gpu, commands, all);
    setScissor(gpu, commands, all);
    if (models.indices().handle != VK_NULL_HANDLE) {
        gpu.vk.CmdBindIndexBuffer(commands, models.indices().handle, 0, VK_INDEX_TYPE_UINT32);
    }
    for (std::size_t i = 0; i < target.draws.size(); i++) {
        const SceneDrawer::ViewDraws& draws = target.draws[i];
        if (draws.view == 0) {
            continue;
        }
        setViewport(gpu, commands, target.rects[i]);
        setScissor(gpu, commands, target.rects[i]);
        push(commands, {.view = draws.view});
        drawRuns(draws.solid, draws, into.samples, commands);
        // After what hides it, so that little of it is drawn in vain; before what it shines through.
        usePipeline(commands, PipelineKind::BACKGROUND, VIEW_FORMAT, into.samples);
        gpu.vk.CmdDraw(commands, 3, 1, 0, 0);
        drawRuns(draws.cut_out, draws, into.samples, commands);
        drawRuns(draws.decals, draws, into.samples, commands);
        drawRuns(draws.see_through, draws, into.samples, commands);
        if (draws.lights > 0) {
            usePipeline(commands, PipelineKind::BEAM, VIEW_FORMAT, into.samples);
            gpu.vk.CmdDraw(commands, LAMP_CORNERS, draws.lights, 0, 0);
        }
        if (draws.falling > 0) {
            usePipeline(commands, PipelineKind::FALLING, VIEW_FORMAT, into.samples);
            gpu.vk.CmdDraw(commands, 6, draws.falling, 0, 0);
        }
    }
    gpu.vk.CmdEndRendering(commands);
    slot.timer.end(commands);
    if (keeps_depth) {
        changeLayout(gpu, commands, into.depth, VK_IMAGE_ASPECT_DEPTH_BIT, DEPTH_STAGE | COLOR_STAGE, DEPTH_USE | COLOR_USE, READERS,
                     VK_ACCESS_2_SHADER_SAMPLED_READ_BIT, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    }
    if (has_halos || has_windows) {
        slot.timer.begin(commands, "halos");
        if (has_windows) {
            gatherWindowLight(target, commands);
        }
        drawHalos(target, has_halos, has_windows, commands);
        slot.timer.end(commands);
    }
    changeLayout(gpu, commands, into.color, VK_IMAGE_ASPECT_COLOR_BIT, COLOR_STAGE, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                 VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                 VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
}

// The light of windows far away, small and spread around them. The views wrote into their alpha where it is.
void Renderer::Parts::gatherWindowLight(const Target& target, VkCommandBuffer commands) {
    const ViewImages& into = *target.views;
    const PixelRect all = {0, 0, static_cast<int>(into.window_light.info.width), static_cast<int>(into.window_light.info.height)};
    const auto drawTo = [&](const Image& image, PipelineKind kind, const auto& draw) {
        changeLayout(gpu, commands, image, VK_IMAGE_ASPECT_COLOR_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | COLOR_STAGE, COLOR_USE, COLOR_STAGE, COLOR_USE,
                     VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        const VkRenderingAttachmentInfo color = {
            .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,
            .imageView = image.view,
            .imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
            .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
            .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
        };
        const VkRenderingInfo rendering = {
            .sType = VK_STRUCTURE_TYPE_RENDERING_INFO,
            .renderArea = {{0, 0}, {image.info.width, image.info.height}},
            .layerCount = 1,
            .colorAttachmentCount = 1,
            .pColorAttachments = &color,
        };
        gpu.vk.CmdBeginRendering(commands, &rendering);
        usePipeline(commands, kind, GLOW_FORMAT, VK_SAMPLE_COUNT_1_BIT);
        setViewport(gpu, commands, all);
        setScissor(gpu, commands, all);
        draw();
        gpu.vk.CmdEndRendering(commands);
        changeLayout(gpu, commands, image, VK_IMAGE_ASPECT_COLOR_BIT, COLOR_STAGE, COLOR_USE, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                     VK_ACCESS_2_SHADER_SAMPLED_READ_BIT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    };
    changeLayout(gpu, commands, into.color, VK_IMAGE_ASPECT_COLOR_BIT, COLOR_STAGE, COLOR_USE, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                 VK_ACCESS_2_SHADER_SAMPLED_READ_BIT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    drawTo(into.window_light, PipelineKind::WINDOW_LIGHT, [&] {
        push(commands, {.texture = into.texture});
        gpu.vk.CmdDraw(commands, 3, 1, 0, 0);
    });
    drawTo(into.window_glow, PipelineKind::WINDOW_SPREAD, [&] {
        const auto toSmall = [&](int pixel, bool rounds_up) { return (pixel * all.bottom + (rounds_up ? static_cast<int>(into.height) - 1 : 0)) / static_cast<int>(into.height); };
        for (std::size_t i = 0; i < target.draws.size(); i++) {
            if (target.draws[i].windows_glow) {
                const PixelRect& rect = target.rects[i];
                setScissor(gpu, commands, {toSmall(rect.left, false), toSmall(rect.top, false), std::min(toSmall(rect.right, true), all.right), std::min(toSmall(rect.bottom, true), all.bottom)});
                push(commands, {.view = target.draws[i].view, .texture = into.window_light_texture, .whole_picture = into.texture});
                gpu.vk.CmdDraw(commands, 3, 1, 0, 0);
            }
        }
    });
    changeLayout(gpu, commands, into.color, VK_IMAGE_ASPECT_COLOR_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0, COLOR_STAGE, COLOR_USE,
                 VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
}

// On the finished views: the shaders look into their depth to see which lamps are hidden, which they can't while it is drawn to.
void Renderer::Parts::drawHalos(const Target& target, bool has_halos, bool has_windows, VkCommandBuffer commands) {
    const ViewImages& into = *target.views;
    changeLayout(gpu, commands, into.color, VK_IMAGE_ASPECT_COLOR_BIT, COLOR_STAGE, COLOR_USE, COLOR_STAGE, COLOR_USE,
                 VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    const VkRenderingAttachmentInfo color = {
        .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,
        .imageView = into.color.view,
        .imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
        .loadOp = VK_ATTACHMENT_LOAD_OP_LOAD,
        .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
    };
    const VkRenderingInfo rendering = {
        .sType = VK_STRUCTURE_TYPE_RENDERING_INFO,
        .renderArea = {{0, 0}, {into.width, into.height}},
        .layerCount = 1,
        .colorAttachmentCount = 1,
        .pColorAttachments = &color,
    };
    gpu.vk.CmdBeginRendering(commands, &rendering);
    if (has_windows) {
        usePipeline(commands, PipelineKind::WINDOW_GLOW, VIEW_FORMAT, VK_SAMPLE_COUNT_1_BIT);
        const PixelRect all = {0, 0, static_cast<int>(into.width), static_cast<int>(into.height)};
        setViewport(gpu, commands, all);
        push(commands, {.texture = into.window_glow_texture});
        for (std::size_t i = 0; i < target.draws.size(); i++) {
            if (target.draws[i].windows_glow) {
                setScissor(gpu, commands, target.rects[i]);
                gpu.vk.CmdDraw(commands, 3, 1, 0, 0);
            }
        }
    }
    if (has_halos) {
        usePipeline(commands, PipelineKind::HALO, VIEW_FORMAT, VK_SAMPLE_COUNT_1_BIT);
    }
    for (std::size_t i = 0; i < target.draws.size(); i++) {
        if (target.draws[i].halos > 0) {
            setViewport(gpu, commands, target.rects[i]);
            setScissor(gpu, commands, target.rects[i]);
            push(commands, {.view = target.draws[i].view});
            gpu.vk.CmdDraw(commands, 6, target.draws[i].halos, 0, 0);
        }
    }
    gpu.vk.CmdEndRendering(commands);
}

// Brings the views to the window's size, with the overlay on top at that size.
void Renderer::Parts::drawFinish(const Target& target, Slot& slot, VkCommandBuffer commands) {
    const Image& output = target.output;
    // For a window, the same stage waits for its semaphore.
    changeLayout(gpu, commands, output, VK_IMAGE_ASPECT_COLOR_BIT, COLOR_STAGE | VK_PIPELINE_STAGE_2_TRANSFER_BIT, 0, COLOR_STAGE,
                 COLOR_USE, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    const VkRenderingAttachmentInfo color = {
        .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,
        .imageView = output.view,
        .imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
        .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
        .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
        .clearValue = {.color = {.float32 = {0, 0, 0, 1}}},
    };
    const VkRenderingInfo rendering = {
        .sType = VK_STRUCTURE_TYPE_RENDERING_INFO,
        .renderArea = {{0, 0}, {output.info.width, output.info.height}},
        .layerCount = 1,
        .colorAttachmentCount = 1,
        .pColorAttachments = &color,
    };
    slot.timer.begin(commands, "finish");
    gpu.vk.CmdBeginRendering(commands, &rendering);
    setViewport(gpu, commands, target.picture);
    setScissor(gpu, commands, target.picture);
    if (target.views.has_value()) {
        const bool is_same_size = static_cast<int>(target.views->width) == target.picture.width() &&
                                  static_cast<int>(target.views->height) == target.picture.height();
        usePipeline(commands, PipelineKind::FINISH, output.info.format, VK_SAMPLE_COUNT_1_BIT);
        const uint is_smooth = !is_same_size && settings.texture_filter != TextureFilter::SHARP ? 1 : 0;
        push(commands, {.texture = target.views->texture, .smooth_picture = is_smooth});
        gpu.vk.CmdDraw(commands, 3, 1, 0, 0);
        // The views with hot air once more, each only where it is.
        const auto across = [&](int pixel) { return target.picture.left + pixel * target.picture.width() / static_cast<int>(target.views->width); };
        const auto down = [&](int pixel) { return target.picture.top + pixel * target.picture.height() / static_cast<int>(target.views->height); };
        for (std::size_t i = 0; i < target.draws.size(); i++) {
            if (target.draws[i].is_hot) {
                const PixelRect& rect = target.rects[i];
                usePipeline(commands, PipelineKind::HEAT, output.info.format, VK_SAMPLE_COUNT_1_BIT);
                setScissor(gpu, commands, {across(rect.left), down(rect.top), across(rect.right), down(rect.bottom)});
                push(commands, {.view = target.draws[i].view, .texture = target.views->texture, .smooth_picture = is_smooth});
                gpu.vk.CmdDraw(commands, 3, 1, 0, 0);
            }
        }
        setScissor(gpu, commands, target.picture);
    }
    if (target.frame->overlay != nullptr && !target.frame->overlay->batches().empty()) {
        drawOverlay(target, slot, commands);
    }
    gpu.vk.CmdEndRendering(commands);
    slot.timer.end(commands);
    if (target.window != nullptr) {
        changeLayout(gpu, commands, output, VK_IMAGE_ASPECT_COLOR_BIT, COLOR_STAGE, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, COLOR_STAGE, 0,
                     VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
    } else {
        changeLayout(gpu, commands, output, VK_IMAGE_ASPECT_COLOR_BIT, COLOR_STAGE, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                     VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_READ_BIT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                     VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        target.image->was_drawn = true;
    }
}

void Renderer::Parts::drawOverlay(const Target& target, Slot& slot, VkCommandBuffer commands) {
    const Overlay& overlay = *target.frame->overlay;
    const float picture_width = static_cast<float>(target.picture.width());
    const float picture_height = static_cast<float>(target.picture.height());
    const float scale = picture_height / overlay.rows;  // pixels for each unit of the overlay
    const float to_x = 2 * scale / picture_width;
    const float to_y = 2 / overlay.rows;

    // The batches name their textures by ID; each corner gets its number.
    const auto corners = slot.memory.allocate<GpuCorner>(overlay.corners().size());
    const auto indices = slot.memory.allocate<std::uint32_t>(overlay.indices().size());
    std::memcpy(indices.data, overlay.indices().data(), overlay.indices().size() * sizeof(std::uint32_t));
    std::size_t corner_number = 0;
    for (const Overlay::Batch& batch : overlay.batches()) {
        const std::uint32_t texture = textures.numberOf(batch.texture);
        // Batches have their corners in the same order as their indices.
        std::size_t end = corner_number;
        for (std::uint32_t i = 0; i < batch.index_count; i++) {
            end = std::max<std::size_t>(end, overlay.indices()[batch.first_index + i] + std::size_t(1));
        }
        for (; corner_number < end; corner_number++) {
            const Overlay::Corner& corner = overlay.corners()[corner_number];
            corners.data[corner_number] = {corner.x * to_x - 1, corner.y * to_y - 1, corner.u, corner.v, packColor(corner.color),
                                           packColor(corner.second_color), texture, static_cast<std::uint32_t>(corner.colors)};
        }
    }

    usePipeline(commands, PipelineKind::OVERLAY, target.output.info.format, VK_SAMPLE_COUNT_1_BIT);
    gpu.vk.CmdBindIndexBuffer(commands, indices.buffer, indices.offset, VK_INDEX_TYPE_UINT32);
    push(commands, {.corners = corners.address, .textures = textures.list(),
                    .texture_filter = static_cast<std::uint32_t>(settings.texture_filter),
                    .time_ms = static_cast<std::uint32_t>(static_cast<std::uint64_t>(std::max(overlay.seconds, 0.0) * 1000))});
    for (const Overlay::Batch& batch : overlay.batches()) {
        PixelRect clip = target.picture;
        if (batch.is_clipped) {
            const auto x = [&](float at) {
                return std::clamp(target.picture.left + static_cast<int>(std::lround(at * scale)), target.picture.left, target.picture.right);
            };
            const auto y = [&](float at) {
                return std::clamp(target.picture.top + static_cast<int>(std::lround(at * scale)), target.picture.top, target.picture.bottom);
            };
            clip = {x(batch.clip_x), y(batch.clip_y), x(batch.clip_x + batch.clip_width), y(batch.clip_y + batch.clip_height)};
        }
        if (clip.width() > 0 && clip.height() > 0) {
            setScissor(gpu, commands, clip);
            gpu.vk.CmdDrawIndexed(commands, batch.index_count, 1, batch.first_index, 0, 0);
        }
    }
}

DrawResult Renderer::Parts::draw(std::span<const Frame> frames) {
    const Clock::time_point start = Clock::now();
    stats.wait_ms = 0;
    stats.windows_drawn = 0;
    stats.instances_drawn = 0;
    stats.triangles_drawn = 0;
    gpu.destroyRetired();
    std::vector<Target> targets = chooseTargets(frames);
    if (targets.empty()) {
        return DrawResult::NOTHING_TO_SHOW;
    }

    Slot& slot = *slots[next_slot];
    const Clock::time_point wait_start = Clock::now();
    gpu.waitFor(slot.submission);
    stats.wait_ms += msSince(wait_start);
    stats.passes = slot.timer.read();
    slot.memory.clear();

    std::vector<const Scene*> scenes;
    for (const Target& target : targets) {
        for (const View& view : target.frame->views) {
            for (const Scene* const scene : {view.scene, view.only_here}) {
                if (scene != nullptr) {
                    scenes.push_back(scene);
                }
            }
        }
    }
    drawer.placeScenes(scenes, slot.memory);
    for (Target& target : targets) {
        prepare(target, slot);
    }

    const VkCommandBuffer commands = command_buffers.begin();
    slot.timer.start(commands);
    const VkDescriptorSet descriptors = textures.descriptors();
    gpu.vk.CmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipelines.layout(), 0, 1, &descriptors, 0, nullptr);
    std::vector<Gpu::Wait> waits;
    std::vector<VkSemaphore> signals;
    std::vector<WindowTarget*> shown;
    for (const Target& target : targets) {
        if (target.views.has_value()) {
            if (settings.has_shadows) {
                drawShadows(target, slot, commands);
            }
            drawViews(target, slot, commands);
        }
        drawFinish(target, slot, commands);
        if (target.window != nullptr) {
            waits.push_back({target.window->drawableSemaphore(), VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT});
            signals.push_back(target.window->finishedSemaphore());
            shown.push_back(target.window);
        }
    }
    require(gpu.vk.EndCommandBuffer(commands), "EndCommandBuffer");

    std::vector<VkCommandBuffer> all;
    if (const VkCommandBuffer uploads = uploader.takeCommands()) {
        all.push_back(uploads);
    }
    all.push_back(commands);
    slot.submission = gpu.submit(all, waits, signals);
    next_slot = (next_slot + 1) % FRAMES_IN_FLIGHT;
    if (!shown.empty()) {
        WindowTarget::present(gpu, shown);
    }
    view_images.freeUnused();

    stats.windows_drawn = static_cast<int>(shown.size());
    stats.memory_used = gpu.memory().used();
    stats.memory_reserved = gpu.memory().reserved();
    stats.frames_finished = gpu.lastFinished();
    stats.cpu_ms = msSince(start) - stats.wait_ms;
    return DrawResult::DRAWN;
}

// --- Renderer ---

RendererStart Renderer::create(const RendererOptions& options) {
    RendererStart start;
    try {
        start.renderer.reset(new Renderer(std::make_unique<Parts>(options)));
        start.renderer->m_parts->warmUp();
    } catch (const NoRenderer& problem) {
        start.renderer.reset();
        start.problem_key = problem.key;
        start.reason = problem.what();
    } catch (const VulkanError& error) {
        start.renderer.reset();
        start.problem_key = "render.failed";
        start.reason = error.what();
    }
    if (!start.renderer) {
        LOG_ERROR("render", "no renderer: {} ({})", start.problem_key, start.reason);
    }
    return start;
}

Renderer::Renderer(std::unique_ptr<Parts> parts) : m_parts(std::move(parts)) {}
Renderer::~Renderer() = default;

std::string Renderer::cardName() const { return m_parts->gpu.properties.deviceName; }
const RenderSettings& Renderer::settings() const { return m_parts->settings; }

void Renderer::setSettings(const RenderSettings& settings) {
    if (settings == m_parts->settings) {
        return;
    }
    m_parts->guarded("changing the settings", false, [&] {
        m_parts->settings = settings;
        m_parts->textures.setAnisotropy(settings.anisotropy);
        if (!settings.has_shadows) {
            m_parts->shadow_maps.freeAll();
            m_parts->lamp_maps.freeAll();
        }
        m_parts->warmUp();
        return true;
    });
}

TextureId Renderer::addTexture(const Texture& texture, std::string_view name) {
    return m_parts->guarded("adding a texture", TextureId{}, [&] { return m_parts->textures.add(texture, name); });
}
ModelId Renderer::addModel(const Model& model, const ModelOptions& options, std::string_view name) {
    return m_parts->guarded("adding a model", ModelId{}, [&] { return m_parts->models.add(model, options, name); });
}
ModelId Renderer::addMesh(const Mesh& mesh, std::string_view name) {
    return m_parts->guarded("adding a mesh", ModelId{}, [&] { return m_parts->models.add(mesh, name); });
}
TextureSetId Renderer::addTextureSet(std::span<const TextureId> textures) {
    return m_parts->guarded("adding a texture set", TextureSetId{}, [&] { return m_parts->textures.addSet(textures); });
}

// All in one list: how many textures it knows. For each of them, by its number, where its windows begin in the list; 0: it has
// none. Then each picture's windows: its width and height, how strong they glow, how many they are, and two numbers for each,
// left | top << 16 and right | bottom << 16.
WindowTable Renderer::windowTable(std::span<const PictureWindows> pictures) const {
    WindowTable table = {0};
    for (const PictureWindows& picture : pictures) {
        const std::uint32_t number = m_parts->textures.numberOf(picture.texture);
        if (number != NO_TEXTURE && !picture.windows->windows.empty()) {
            table.front() = std::max(table.front(), number + 1);
        }
    }
    table.resize(1 + static_cast<std::size_t>(table.front()));
    for (const PictureWindows& picture : pictures) {
        const std::uint32_t number = m_parts->textures.numberOf(picture.texture);
        const std::vector<TextureWindow>& windows = picture.windows->windows;
        if (number == NO_TEXTURE || windows.empty()) {
            continue;
        }
        table[1 + static_cast<std::size_t>(number)] = static_cast<std::uint32_t>(table.size());
        table.insert(table.end(), {static_cast<std::uint32_t>(picture.width), static_cast<std::uint32_t>(picture.height),
                                   std::bit_cast<std::uint32_t>(picture.windows->glow), static_cast<std::uint32_t>(windows.size())});
        for (const TextureWindow& window : windows) {
            table.push_back(static_cast<std::uint32_t>(window.left) | static_cast<std::uint32_t>(window.top) << 16);
            table.push_back(static_cast<std::uint32_t>(window.right) | static_cast<std::uint32_t>(window.bottom) << 16);
        }
    }
    return table;
}

void Renderer::remove(TextureId id) { m_parts->textures.remove(id); }
void Renderer::remove(ModelId id) { m_parts->models.remove(id); }
void Renderer::remove(TextureSetId id) { m_parts->textures.removeSet(id); }

WindowId Renderer::addWindow(SDL_Window* window, bool vsync) {
    return m_parts->guarded("showing a window", WindowId{}, [&] {
        const WindowId id = m_parts->windows.add({std::make_unique<WindowTarget>(m_parts->gpu, window, vsync)});
        m_parts->warmUp();
        return id;
    });
}
void Renderer::setVsync(WindowId id, bool vsync) {
    if (RenderWindow* const window = m_parts->windows.find(id)) {
        window->target->setVsync(vsync);
    }
}
void Renderer::remove(WindowId id) { m_parts->windows.remove(id); }

ImageId Renderer::addImage(int width, int height) {
    return m_parts->guarded("making an image", ImageId{}, [&] {
        CHECK(width > 0 && height > 0, "an image without a size", width, height);
        RenderImage image;
        image.image = m_parts->gpu.createImage({.width = static_cast<std::uint32_t>(std::max(width, 1)),
                                                .height = static_cast<std::uint32_t>(std::max(height, 1)),
                                                .format = VIEW_FORMAT,
                                                .usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT},
                                               "picture");
        return m_parts->images.add(image);
    });
}
void Renderer::remove(ImageId id) {
    if (const RenderImage* const image = m_parts->images.find(id)) {
        m_parts->gpu.retire([&gpu = m_parts->gpu, handles = image->image] { gpu.destroy(handles); });
        m_parts->images.remove(id);
    }
}

Picture Renderer::readImage(ImageId id) {
    return m_parts->guarded("reading an image", Picture{}, [&] {
        Gpu& gpu = m_parts->gpu;
        Picture picture;
        const RenderImage* const image = m_parts->images.find(id);
        if (image == nullptr || !image->was_drawn) {
            LOG_WARNING("render", "nothing was drawn to the image that is read");
            return picture;
        }
        const ImageInfo& info = image->image.info;
        picture.width = static_cast<int>(info.width);
        picture.height = static_cast<int>(info.height);
        picture.pixels.resize(std::size_t(4) * info.width * info.height);
        const Buffer buffer = gpu.createBuffer(picture.pixels.size(), VK_BUFFER_USAGE_TRANSFER_DST_BIT, MemoryUse::FROM_CARD, "picture to read");
        const VkCommandBuffer commands = m_parts->command_buffers.begin();
        const VkBufferImageCopy region = {
            .imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
            .imageExtent = {info.width, info.height, 1},
        };
        gpu.vk.CmdCopyImageToBuffer(commands, image->image.handle, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, buffer.handle, 1, &region);
        const VkMemoryBarrier2 barrier = {
            .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2,
            .srcStageMask = VK_PIPELINE_STAGE_2_TRANSFER_BIT,
            .srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT,
            .dstStageMask = VK_PIPELINE_STAGE_2_HOST_BIT,
            .dstAccessMask = VK_ACCESS_2_HOST_READ_BIT,
        };
        const VkDependencyInfo dependency = {.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO, .memoryBarrierCount = 1, .pMemoryBarriers = &barrier};
        gpu.vk.CmdPipelineBarrier2(commands, &dependency);
        require(gpu.vk.EndCommandBuffer(commands), "EndCommandBuffer");
        std::vector<VkCommandBuffer> all;
        if (const VkCommandBuffer uploads = m_parts->uploader.takeCommands()) {
            all.push_back(uploads);
        }
        all.push_back(commands);
        gpu.waitFor(gpu.submit(all));
        std::memcpy(picture.pixels.data(), buffer.mapped, picture.pixels.size());
        gpu.destroy(buffer);
        return picture;
    });
}

DrawResult Renderer::draw(std::span<const Frame> frames) {
    const DrawResult result = m_parts->guarded("drawing", DrawResult::NOTHING_TO_SHOW, [&] { return m_parts->draw(frames); });
    m_parts->stats.validation_messages = m_parts->gpu.validationMessages();
    return m_parts->is_lost ? DrawResult::LOST : result;
}

const RenderStats& Renderer::stats() const { return m_parts->stats; }

void Renderer::waitUntilIdle() {
    m_parts->guarded("waiting for the card", false, [&] {
        m_parts->gpu.waitFor(m_parts->gpu.lastSubmitted());
        m_parts->gpu.destroyRetired();
        return true;
    });
}
