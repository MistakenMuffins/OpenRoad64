#include "drawing.hpp"

#include <SDL3/SDL.h>

#include <cstdint>
#include <utility>
#include <vector>

#include "core/lang.hpp"
#include "debug/log.hpp"

std::unique_ptr<Drawing> startDrawing(const Settings& settings, std::string& problem) {
    std::size_t size = 0;
    auto* const loaded = static_cast<std::uint8_t*>(SDL_LoadFile(settings.rom_path.c_str(), &size));
    if (loaded == nullptr) {
        problem = langText(settings.rom_path.empty() ? "launcher.start.refused" : "rom.cant_open");
        return nullptr;
    }
    std::vector<std::uint8_t> rom(loaded, loaded + size);
    SDL_free(loaded);
    std::optional<Assets> assets = loadAssets(std::move(rom));
    if (!assets) {
        problem = langText("rom.wrong_game");
        return nullptr;
    }

    RendererStart start = Renderer::create({});
    if (!start.renderer) {
        problem = langText(start.problem_key, {{"reason", start.reason}});
        return nullptr;
    }
    auto drawing = std::make_unique<Drawing>(Drawing{std::move(*assets), std::move(start.renderer), {}});
    drawing->renderer->setSettings(renderSettings(settings));
    drawing->uploaded = uploadAssets(*drawing->renderer, drawing->assets);
    LOG_INFO("render", "drawing with {}", drawing->renderer->cardName());
    return drawing;
}

RenderSettings renderSettings(const Settings& settings) {
    constexpr float DETAIL_DISTANCES[] = {1, 2, 4};  // Settings::detail_distance
    RenderSettings result;
    result.internal_resolution = settings.internal_resolution;
    result.anti_aliasing = settings.anti_aliasing;
    result.fill_window = settings.aspect_ratio == 1;
    result.texture_filter = static_cast<TextureFilter>(settings.texture_filter);
    result.smooth_distance = settings.smooth_distance;
    result.anisotropy = settings.anisotropy;
    result.draw_distance = static_cast<DrawDistance>(settings.draw_distance);
    result.detail_distance = DETAIL_DISTANCES[settings.detail_distance];
    return result;
}

std::vector<Instance> worldInstances(const Drawing& drawing, ShownArea area) {
    constexpr float BRIGHTNESS = 5 / 255.0f;  // the original adds this to the ground's colours
    std::vector<Instance> instances;
    const std::vector<WorldCell>& cells = drawing.assets.world.cells;
    for (std::size_t number = 0; number < cells.size(); number++) {
        const WorldCell& cell = cells[number];
        if (!isShown(cell, area)) {
            continue;
        }
        if (drawing.uploaded.cells[number]) {
            Instance ground;
            ground.model = drawing.uploaded.cells[number];
            ground.position = {cell.middle.x, cell.middle.y, cell.middle.z};
            ground.glow = {BRIGHTNESS, BRIGHTNESS, BRIGHTNESS, 0};
            instances.push_back(ground);
        }
        for (const SceneryItem& item : cell.scenery) {
            if (item.is_here) {
                Instance thing;
                thing.model = drawing.uploaded.model(item.model);
                thing.position = {item.position.x, item.position.y, item.position.z};
                thing.rotation = item.faces_camera ? Quat{} : item.rotation;
                thing.faces_eye = item.faces_camera;
                instances.push_back(thing);
            }
        }
    }
    return instances;
}
