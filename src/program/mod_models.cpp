#include "mod_models.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <optional>
#include <string>

#include "assets/glb.hpp"
#include "assets/asset_names.hpp"
#include "assets/mod_assets.hpp"
#include "assets/model_places.hpp"
#include "debug/log.hpp"
#include "worlds/own_models.hpp"

namespace {

constexpr std::size_t MAX_BYTES = 256 * 1024 * 1024;  // of all mods together, on the graphics card
constexpr std::size_t LEAST_PICTURE_BYTES = 64 * 1024;  // even the smallest one takes about that much there

}  // namespace

std::optional<GlbPixels> readModPng(std::span<const std::uint8_t> png) {
    SDL_Surface* const loaded = SDL_LoadPNG_IO(SDL_IOFromConstMem(png.data(), png.size()), true);
    SDL_Surface* const surface = loaded != nullptr ? SDL_ConvertSurface(loaded, SDL_PIXELFORMAT_RGBA32) : nullptr;
    SDL_DestroySurface(loaded);
    if (surface == nullptr) {
        return std::nullopt;
    }
    GlbPixels pixels = {surface->w, surface->h, {}};
    const auto row_size = static_cast<std::size_t>(surface->w) * 4;
    for (int y = 0; y < surface->h; y++) {
        const auto* const row = static_cast<const std::uint8_t*>(surface->pixels) + static_cast<std::ptrdiff_t>(y) * surface->pitch;
        pixels.rgba.insert(pixels.rgba.end(), row, row + row_size);
    }
    SDL_DestroySurface(surface);
    return pixels;
}

ModModels::ModModels(Renderer& renderer, std::span<const Mod> mods, const Attachments& attachments) : m_renderer(renderer) {
    for (const auto& [id, kind] : attachments.kinds) {
        if (kind.model.mod() != "base" && !m_models.models.contains(kind.model)) {
            if (const ModAsset asset = findModAsset(mods, kind.model); asset.mod != nullptr) {
                const std::optional<WorldModel> object = objectOf(*asset.mod, kind.model);
                add({kind.model, asset.mod->info.id + "/" + asset.path, asset.mod->files.at(asset.path), object ? object->turns : std::vector<ModelTurn>()});
            } else {
                LOG_ERROR("mods", "no mod has the model {}", kind.model.text());
            }
        }
    }
}

ModModels::ModModels(Renderer& renderer, std::span<const File> files) : m_renderer(renderer) {
    for (const File& file : files) {
        add(file);
    }
}

ModModels::~ModModels() {
    for (const auto& [id, model] : m_models.uploaded) {
        m_renderer.remove(model);
    }
    for (const TextureId texture : m_textures) {
        m_renderer.remove(texture);
    }
}

void ModModels::addGestures(std::span<const Mod> mods, const Gestures& gestures, const Assets& assets) {
    for (const auto& [id, kind] : gestures.kinds) {
        std::array<Animation, 2>& animations = m_models.gestures.emplace_back();
        for (const SeatKind seat : {SeatKind::SPORT, SeatKind::CRUISER}) {
            const bool is_cruiser = seat == SeatKind::CRUISER;
            const TextId& animation = is_cruiser && !kind.on_cruiser.empty() ? kind.on_cruiser : kind.animation;
            const ModAsset asset = findModAsset(mods, animation);
            const Model* const rider = assets.models.find(baseId(is_cruiser ? MODEL_RIDER_CRUISER_MAN : MODEL_RIDER_SPORT_MAN));
            std::string problem = "there is no such file";
            std::optional<Animation> read;
            if (asset.mod != nullptr && rider != nullptr) {
                read = readGlbAnimation(asset.mod->files.at(asset.path), {&rider->levels.front(), RIDER_BONE_NAMES}, "", problem);
            }
            if (read) {
                animations[static_cast<std::size_t>(seat)] = std::move(*read);
            } else {
                LOG_ERROR("mods", "{}: {}", animation.text(), problem);
            }
        }
    }
}

void ModModels::add(const File& file) {
    const TextId& id = file.id;
    std::string problem;
    std::vector<std::string> parts = partsOf(file.turns);
    parts.insert(parts.end(), file.parts.begin(), file.parts.end());
    std::optional<GlbModel> read = readGlb(file.glb, readModPng, problem, parts);
    if (!read) {
        LOG_ERROR("mods", "{}: {}", file.name, problem);
        return;
    }
    for (const std::string& part : setTurns(*read, file.turns)) {
        LOG_ERROR("mods", "{}: there is no object '{}' in it, which {} wants to turn", file.name, part, WORLD_FILE);
    }
    if (file.change) {
        file.change(*read);
    }
    // A small file can use the same corners many times, so its own size says little.
    const DetailLevel& level = read->model.levels.front();
    std::size_t bytes = level.vertices.size() * sizeof(Vertex) + level.indices.size() * sizeof(level.indices[0]);
    for (const Texture& texture : read->textures) {
        bytes += std::max(texture.pixels.size(), LEAST_PICTURE_BYTES);
    }
    if (bytes > MAX_BYTES - m_bytes) {
        LOG_ERROR("mods", "{}: the mods' models and pictures are too large together", file.name);
        return;
    }
    m_bytes += bytes;

    std::map<TextId, TextureId> textures;
    for (std::size_t i = 0; i < read->textures.size(); i++) {
        const TextureId texture = m_renderer.addTexture(read->textures[i], id.text());
        textures.emplace(glbTexture(i), texture);
        m_textures.push_back(texture);
    }
    const ModelOptions options = {[&](const ModelPart& part) { return part.skin == SkinPicture::NONE ? PartPicture{textures[part.texture]} : PartPicture{{}, slotOf(part.skin)}; }, {}};
    if (const ModelId model = m_renderer.addModel(read->model, options, id.text())) {
        m_models.uploaded.emplace(id, model);
        m_models.models.emplace(id, std::move(read->model));
    }
}
