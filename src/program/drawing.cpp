#include "drawing.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <future>
#include <utility>
#include <vector>

#include "assets/new_pictures.hpp"
#include "core/lang.hpp"
#include "debug/log.hpp"
#include "object_files.hpp"

std::string artFolder() {
    const char* const program = SDL_GetBasePath();
    return std::string(program != nullptr ? program : "") + "art";
}

namespace {

std::filesystem::path pathOf(const std::string& folder) { return std::u8string(folder.begin(), folder.end()); }

// Nothing if it can't be read.
std::optional<Texture> readPicture(const std::string& path) {
    SDL_Surface* const loaded = SDL_LoadPNG(path.c_str());
    SDL_Surface* const surface = loaded != nullptr ? SDL_ConvertSurface(loaded, SDL_PIXELFORMAT_RGBA32) : nullptr;
    SDL_DestroySurface(loaded);
    if (surface == nullptr) {
        LOG_WARNING("art", "couldn't use a picture of the new graphics: {}", SDL_GetError());
        return std::nullopt;
    }
    Texture picture;
    picture.draw_mode = DrawMode::SEE_THROUGH;
    picture.repeats = false;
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
    const std::string folder = artFolder();
    const std::optional<Json> graphics = readNewGraphics(pathOf(folder));
    if (!graphics) {
        return pictures;
    }
    for (const auto& [id, file] : newPictures(*graphics)) {
        const Texture* const sprite = assets.sprites.find(id);
        const Texture* const original = sprite != nullptr ? sprite : assets.textures.find(id);
        if (std::optional<Texture> picture = original != nullptr ? readPicture(folder + "/" + file) : std::nullopt) {
            // To be used like the original's.
            picture->original_name = original->original_name;
            picture->draw_mode = original->draw_mode;
            picture->repeats = original->repeats;
            pictures.add(id, std::move(*picture));
        }
    }
    return pictures;
}

std::map<TextId, HudPicture> uploadHudPictures(Renderer& renderer) {
    // Reading a large picture takes longer than anything else here, so all are read at the same time.
    const std::string folder = artFolder();
    std::map<TextId, std::future<std::optional<Texture>>> reading;
    for (const auto& [id, file] : hudPictures(pathOf(folder))) {
        reading.emplace(id, std::async(std::launch::async, readPicture, folder + "/" + file));
    }
    std::map<TextId, HudPicture> pictures;
    for (auto& [id, result] : reading) {
        const std::optional<Texture> picture = result.get();
        if (const TextureId texture = picture ? renderer.addTexture(*picture, id.text()) : TextureId()) {
            pictures[id] = {texture, static_cast<float>(picture->width), static_cast<float>(picture->height)};
        }
    }
    return pictures;
}

// One picture of the whole ring, as strips side by side. No ID if it doesn't have the right size.
TextureSetId uploadRing(Renderer& renderer, const Texture& ring, const std::string& name) {
    constexpr int STRIPS = 16;  // as the original has
    if (ring.width < STRIPS || ring.width % STRIPS != 0) {
        LOG_WARNING("art", "{}: its width must be a multiple of {}, not {}", name, STRIPS, ring.width);
        return {};
    }
    std::vector<TextureId> strips;
    for (int number = 0; number < STRIPS; number++) {
        Texture strip;
        strip.draw_mode = ring.draw_mode;
        strip.repeats = false;
        strip.width = ring.width / STRIPS;
        strip.height = ring.height;
        const std::size_t row_size = std::size_t(4) * strip.width;
        for (int y = 0; y < ring.height; y++) {
            const auto row = ring.pixels.begin() + static_cast<std::ptrdiff_t>((std::size_t(y) * STRIPS + number) * row_size);
            strip.pixels.insert(strip.pixels.end(), row, row + static_cast<std::ptrdiff_t>(row_size));
        }
        strips.push_back(renderer.addTexture(strip, name));
    }
    return renderer.addTextureSet(strips);
}

float numberOf(const Json& json, std::string_view name) {
    const Json* const member = json.find(name);
    const double* const number = member != nullptr ? member->as<double>() : nullptr;
    return number != nullptr ? static_cast<float>(*number) : 0;
}

// "sky" in new_graphics.json. Without strips if it can't be used.
Panorama readNewSky(Renderer& renderer) {
    const std::string folder = artFolder();
    const std::optional<Json> graphics = readNewGraphics(pathOf(folder));
    const Json* const sky = graphics ? graphics->find("sky") : nullptr;
    const Json* const layers = sky != nullptr ? sky->find("clouds") : nullptr;
    const Json::List* const clouds = layers != nullptr ? layers->as<Json::List>() : nullptr;
    if (clouds == nullptr) {
        return {};
    }
    std::vector<std::string> files = {artFileName(sky->find("background"))};
    for (const Json& layer : *clouds) {
        files.push_back(artFileName(layer.find("file")));
    }
    // Reading them takes longer than all else, so it is done at the same time.
    std::vector<std::future<std::optional<Texture>>> reading;
    for (const std::string& file : files) {
        reading.push_back(std::async(std::launch::async, readPicture, folder + "/" + file));
    }
    std::vector<TextureSetId> rings;
    for (std::size_t i = 0; i < files.size(); i++) {
        const std::optional<Texture> picture = reading[i].get();
        rings.push_back(picture ? uploadRing(renderer, *picture, files[i]) : TextureSetId());
    }
    Panorama panorama;
    panorama.strips = rings.front();
    for (std::size_t i = 0; i < clouds->size(); i++) {
        const Json& layer = (*clouds)[i];
        if (rings[i + 1]) {
            panorama.clouds.push_back({rings[i + 1], numberOf(layer, "from"), numberOf(layer, "until"), numberOf(layer, "drift")});
        }
    }
    return panorama;
}

}  // namespace

void updateSky(Drawing& drawing, const Settings& settings) {
    if (settings.has_new_clouds && !drawing.new_sky) {
        drawing.new_sky = readNewSky(*drawing.renderer);
    }
    const bool is_new = settings.has_new_clouds && drawing.new_sky->strips && !drawing.new_sky->clouds.empty();
    drawing.sky = is_new ? *drawing.new_sky : Panorama{drawing.uploaded.sky};
    drawing.sky.is_still = !settings.sky_turns;
}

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

    useObjectFiles(*assets, objectFolder());

    RendererStart start = Renderer::create({});
    if (!start.renderer) {
        problem = langText(start.problem_key, {{"reason", start.reason}});
        return nullptr;
    }
    auto drawing = std::make_unique<Drawing>(Drawing{std::move(*assets), std::move(start.renderer), {}, 0, {}, {}});
    drawing->renderer->setSettings(renderSettings(settings));
    drawing->graphics_style = settings.graphics_style;
    const bool is_new = static_cast<GraphicsStyle>(settings.graphics_style) == GraphicsStyle::NEW;
    drawing->uploaded = uploadAssets(*drawing->renderer, drawing->assets, is_new ? readNewPictures(drawing->assets) : ContentList<Texture>());
    updateSky(*drawing, settings);
    updateWindows(*drawing);
    drawing->hud_pictures = uploadHudPictures(*drawing->renderer);
    LOG_INFO("render", "drawing with {}", drawing->renderer->cardName());
    return drawing;
}

void updateWindows(Drawing& drawing) {
    std::vector<Renderer::PictureWindows> pictures;
    for (const auto& [id, windows] : drawing.assets.windows) {
        if (const Texture* const texture = drawing.assets.textures.find(id)) {
            pictures.push_back({drawing.uploaded.texture(id), texture->width, texture->height, &windows});
        }
    }
    drawing.windows = std::make_shared<const WindowTable>(drawing.renderer->windowTable(pictures));
}

namespace {

bool isSameModel(const OwnModel& a, const OwnModel& b) {
    return a.id == b.id && (a.glb == b.glb || *a.glb == *b.glb) && writeJson(a.object ? a.object->look : Json()) == writeJson(b.object ? b.object->look : Json());
}

// They stay on the graphics card as long as they are the same: in the editor the roads change all the time.
void useOwnModels(Drawing& drawing, std::span<const ModWorld> worlds) {
    std::vector<OwnModel> wanted;
    for (const ModWorld& world : worlds) {
        wanted.insert(wanted.end(), world.models.begin(), world.models.end());
    }
    if (std::ranges::equal(wanted, drawing.own_model_files, isSameModel)) {
        return;
    }
    Assets& assets = drawing.assets;
    if (drawing.own_models) {
        const auto& before = drawing.own_models->models().models;
        for (const auto& [id, model] : before) {
            drawing.uploaded.models.erase(id);
            assets.object_lights.erase(id);
            assets.ignore_light.erase(id);
        }
        assets.models.shrinkTo(assets.models.size() - before.size());  // they are the last ones
        drawing.own_models.reset();
    }
    drawing.own_model_files = std::move(wanted);
    if (drawing.own_model_files.empty()) {
        return;
    }
    std::vector<ModModels::File> files;
    for (const OwnModel& model : drawing.own_model_files) {
        files.push_back({model.id, model.mod + "/" + model.path, *model.glb, model.object ? model.object->turns : std::vector<ModelTurn>()});
    }
    drawing.own_models = std::make_unique<ModModels>(*drawing.renderer, files);
    const ExtraModels& extra = drawing.own_models->models();
    for (const auto& [id, model] : extra.models) {
        assets.models.add(id, model);
        drawing.uploaded.models.emplace(id, extra.uploaded.at(id));
    }
    for (const OwnModel& model : drawing.own_model_files) {
        const auto shown = extra.models.find(model.id);
        if (shown == extra.models.end()) {
            continue;
        }
        if (!shown->second.lights.empty()) {  // those of its file, unless its entry has others
            assets.object_lights[model.id] = shown->second.lights;
        }
        if (model.object) {
            if (shown->second.lights.empty() || model.object->look.find("lights") != nullptr) {
                assets.object_lights[model.id] = lightsIn(model.object->look, model.mod + "/" + WORLD_FILE + ", " + model.id.text());
            }
            if (ignoresLight(model.object->look)) {
                assets.ignore_light.insert(model.id);
            }
        }
    }
}

}  // namespace

namespace {

void leaveMap(Drawing& drawing) {
    if (!drawing.original) {
        return;
    }
    for (const ModelId cell : drawing.uploaded.cells) {
        if (cell) {
            drawing.renderer->remove(cell);
        }
    }
    for (const TextId& id : drawing.original->textures) {
        if (const auto texture = drawing.uploaded.textures.find(id); texture != drawing.uploaded.textures.end()) {
            drawing.renderer->remove(texture->second);
            drawing.uploaded.textures.erase(texture);
        }
    }
    drawing.assets.world = std::move(drawing.original->world);
    drawing.assets.tracks = std::move(drawing.original->tracks);
    drawing.uploaded.cells = std::move(drawing.original->cells);
    drawing.original.reset();
}

bool enterMap(Drawing& drawing, const ModMap& map) {
    const PngReader read_png = readModPng;
    std::optional<MapGround> ground = groundOf(map, &read_png, drawing.assets.world.object_kinds);
    if (!ground) {
        return false;
    }
    WaitingWorld& original = drawing.original.emplace();
    for (const auto& [id, texture] : ground->textures) {
        drawing.uploaded.textures[id] = drawing.renderer->addTexture(texture, id.text());
        original.textures.push_back(id);
    }
    original.cells = std::exchange(drawing.uploaded.cells, uploadGround(*drawing.renderer, ground->world, drawing.uploaded));
    original.world = std::exchange(drawing.assets.world, std::move(ground->world));
    original.tracks = std::exchange(drawing.assets.tracks, {});
    return true;
}

}  // namespace

bool useWorlds(Drawing& drawing, std::span<const ModWorld> all_worlds, const ModMap* map) {
    const std::span<const ModWorld> worlds = map != nullptr ? std::span(&map->things, 1) : all_worlds;
    if (drawing.worlds.checksum == checksumOf(worlds) && drawing.original.has_value() == (map != nullptr)) {
        return true;
    }
    for (const DrawnRoad& road : drawing.roads) {
        drawing.renderer->remove(road.model);
        for (const TextureId picture : road.pictures) {
            drawing.renderer->remove(picture);
        }
    }
    drawing.roads.clear();
    removeWorlds(drawing.assets.world, drawing.assets.tracks, drawing.worlds);
    leaveMap(drawing);
    if (map != nullptr && !enterMap(drawing, *map)) {
        useWorlds(drawing, all_worlds);
        return false;
    }
    useOwnModels(drawing, worlds);
    if (worlds.empty()) {
        return true;
    }
    drawing.worlds = addWorlds(drawing.assets.world, drawing.assets.tracks, worlds);
    for (const RoadMesh& road : drawing.worlds.roads) {
        DrawnRoad& drawn = drawing.roads.emplace_back();
        drawn.origin = road.origin;
        Mesh mesh = {road.vertices, road.colors, road.indices, {}};
        for (const RoadMesh::Part& part : road.parts) {
            const bool is_painted = !part.painted.pixels.empty();
            if (is_painted) {
                drawn.pictures.push_back(drawing.renderer->addTexture(part.painted, "road of a mod"));
            }
            mesh.parts.push_back({part.first_index, part.index_count, {is_painted ? drawn.pictures.back() : drawing.uploaded.texture(part.picture), PartPicture::OWN}, part.is_road});
        }
        drawn.model = drawing.renderer->addMesh(mesh, "road of a mod");
    }
    if (map != nullptr) {
        addRaces(drawing.assets.world, drawing.assets.tracks, *map);
    }
    return true;
}

void useReplacements(Drawing& drawing, std::span<const Mod> mods) { drawing.replacements.use(mods, drawing.assets, drawing.uploaded, *drawing.renderer); }

RenderSettings renderSettings(const Settings& settings) {
    constexpr float DETAIL_DISTANCES[] = {1, 2, 4};  // Settings::detail_distance
    // By AspectRatio. What is sold as 21:9 is 2560x1080 or 3440x1440.
    constexpr float ASPECTS[ASPECT_COUNT] = {ORIGINAL_ASPECT, FILLS_WINDOW, 16 / 9.0f, 64 / 27.0f, 32 / 9.0f};
    RenderSettings result;
    result.internal_resolution = settings.internal_resolution;
    result.anti_aliasing = settings.anti_aliasing;
    result.aspect_ratio = ASPECTS[settings.aspect_ratio];
    result.texture_filter = static_cast<TextureFilter>(settings.texture_filter);
    result.smooth_distance = settings.smooth_distance;
    result.anisotropy = settings.anisotropy;
    result.draw_distance = static_cast<DrawDistance>(settings.draw_distance);
    result.detail_distance = DETAIL_DISTANCES[settings.detail_distance];
    result.has_sunlight = settings.has_sunlight;
    result.has_shadows = settings.has_shadows;
    result.has_halos = settings.has_halos;
    return result;
}

std::vector<Instance> worldInstances(const Drawing& drawing, ShownArea area, StandingParts* parts, std::vector<std::size_t>* standing) {
    if (parts != nullptr) {
        parts->clear();
    }
    if (standing != nullptr) {
        standing->clear();
    }
    // As roadThings() in race_content.cpp counts them.
    const auto isStanding = [](const SceneryItem& item) { return item.is_here && !item.faces_camera; };
    constexpr float BRIGHTNESS = 5 / 255.0f;  // the original adds this to the ground's colours
    std::vector<Instance> instances;
    const std::vector<WorldCell>& cells = drawing.assets.world.cells;
    for (std::size_t number = 0; number < cells.size(); number++) {
        const WorldCell& cell = cells[number];
        if (!isShown(cell, area)) {
            if (standing != nullptr) {
                standing->resize(standing->size() + static_cast<std::size_t>(std::ranges::count_if(cell.scenery, isStanding)), SIZE_MAX);
            }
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
                thing.scale = item.scale;
                if (const Model* const model = parts != nullptr ? drawing.assets.models.find(item.model) : nullptr) {
                    parts->add(instances.size(), *model, thing.position);
                }
                if (standing != nullptr && isStanding(item)) {
                    standing->push_back(instances.size());
                }
                instances.push_back(thing);
            }
        }
    }
    for (const DrawnRoad& road : drawing.roads) {
        if (!area || drawing.assets.world.areaAt(road.origin.x, road.origin.y) == *area) {
            Instance drawn;
            drawn.model = road.model;
            drawn.position = {road.origin.x, road.origin.y, road.origin.z};
            drawn.glow = {BRIGHTNESS, BRIGHTNESS, BRIGHTNESS, 0};
            instances.push_back(drawn);
        }
    }
    return instances;
}
