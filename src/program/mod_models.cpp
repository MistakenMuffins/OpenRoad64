#include "mod_models.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <optional>
#include <string>

#include "assets/glb.hpp"
#include "assets/mod_assets.hpp"
#include "debug/log.hpp"

namespace {

constexpr std::size_t MAX_BYTES = 256 * 1024 * 1024;  // of all mods together, on the graphics card
constexpr std::size_t LEAST_PICTURE_BYTES = 64 * 1024;  // even the smallest one takes about that much there

std::optional<GlbPixels> readPng(std::span<const std::uint8_t> png) {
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

}  // namespace

ModModels::ModModels(Renderer& renderer, std::span<const Mod> mods, const Attachments& attachments) : m_renderer(renderer) {
    for (const auto& [id, kind] : attachments.kinds) {
        if (kind.model.mod() != "base" && !m_models.models.contains(kind.model)) {
            if (const ModAsset asset = findModAsset(mods, kind.model); asset.mod != nullptr) {
                add({kind.model, asset.mod->info.id + "/" + asset.path, asset.mod->files.at(asset.path)});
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

void ModModels::add(const File& file) {
    const TextId& id = file.id;
    std::string problem;
    std::optional<GlbModel> read = readGlb(file.glb, readPng, problem);
    if (!read) {
        LOG_ERROR("mods", "{}: {}", file.name, problem);
        return;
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
    const ModelOptions options = {[&](const ModelPart& part) { return PartPicture{textures[part.texture]}; }, {}};
    if (const ModelId model = m_renderer.addModel(read->model, options, id.text())) {
        m_models.uploaded.emplace(id, model);
        m_models.models.emplace(id, std::move(read->model));
    }
}
