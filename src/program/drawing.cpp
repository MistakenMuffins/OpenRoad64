#include "drawing.hpp"

#include <SDL3/SDL.h>

#include <cstdint>
#include <filesystem>
#include <utility>
#include <vector>

#include "assets/new_pictures.hpp"
#include "core/lang.hpp"
#include "debug/log.hpp"

namespace {

// The new graphics' picture, to be used like the original's. Nothing if it can't be read.
std::optional<Texture> readPicture(const std::string& path, const Texture& original) {
    SDL_Surface* const loaded = SDL_LoadPNG(path.c_str());
    SDL_Surface* const surface = loaded != nullptr ? SDL_ConvertSurface(loaded, SDL_PIXELFORMAT_RGBA32) : nullptr;
    SDL_DestroySurface(loaded);
    if (surface == nullptr) {
        LOG_WARNING("art", "couldn't use a picture of the new graphics: {}", SDL_GetError());
        return std::nullopt;
    }
    Texture picture;
    picture.original_name = original.original_name;
    picture.draw_mode = original.draw_mode;
    picture.repeats = original.repeats;
    picture.width = surface->w;
    picture.height = surface->h;
    const auto row_size = static_cast<std::size_t>(surface->w) * 4;
    for (int y = 0; y < surface->h; y++) {
        const auto* const row = static_cast<const std::uint8_t*>(surface->pixels) + static_cast<std::ptrdiff_t>(y) * surface->pitch;
        picture.pixels.insert(picture.pixels.end(), row, row + row_size);
    }
    SDL_DestroySurface(surface);
    return picture;
}

ContentList<Texture> readNewPictures(const Assets& assets) {
    ContentList<Texture> pictures;
    const char* const program = SDL_GetBasePath();
    const std::string folder = std::string(program != nullptr ? program : "") + "art";
    const std::optional<Json> graphics = readNewGraphics(std::filesystem::path(std::u8string(folder.begin(), folder.end())));
    if (!graphics) {
        return pictures;
    }
    for (const auto& [id, file] : newPictures(*graphics)) {
        const Texture* const sprite = assets.sprites.find(id);
        const Texture* const original = sprite != nullptr ? sprite : assets.textures.find(id);
        if (std::optional<Texture> picture = original != nullptr ? readPicture(folder + "/" + file, *original) : std::nullopt) {
            pictures.add(id, std::move(*picture));
        }
    }
    return pictures;
}

}  // namespace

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
    drawing->graphics_style = settings.graphics_style;
    const bool is_new = static_cast<GraphicsStyle>(settings.graphics_style) == GraphicsStyle::NEW;
    drawing->uploaded = uploadAssets(*drawing->renderer, drawing->assets, is_new ? readNewPictures(drawing->assets) : ContentList<Texture>());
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
