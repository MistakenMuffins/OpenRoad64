#include "mod_models.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <optional>
#include <string>
#include <tuple>
#include <utility>

#include "animation/made_animation.hpp"
#include "assets/glb.hpp"
#include "assets/asset_names.hpp"
#include "assets/heard_names.hpp"
#include "assets/mod_assets.hpp"
#include "assets/fit_model.hpp"
#include "assets/model_places.hpp"
#include "debug/log.hpp"
#include "race_view/figures.hpp"
#include "worlds/own_models.hpp"

namespace {

constexpr std::size_t MAX_BYTES = 256 * 1024 * 1024;  // of all mods together, on the graphics card
constexpr const char* EFFECT_FILES = "effects/effect_";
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
        addModel(mods, kind.model);
    }
}

void ModModels::addModel(std::span<const Mod> mods, const TextId& model) {
    if (model.mod() == "base" || m_models.models.contains(model)) {
        return;
    }
    if (const ModAsset asset = findModAsset(mods, model); asset.mod != nullptr) {
        const std::optional<WorldModel> object = objectOf(*asset.mod, model);
        add({model, asset.mod->info.id + "/" + asset.path, asset.mod->files.at(asset.path), object ? object->turns : std::vector<ModelTurn>()});
    } else {
        LOG_ERROR("mods", "no mod has the model {}", model.text());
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
    for (const auto& [id, body] : m_models.rider_bodies) {
        m_renderer.remove(body.uploaded);
    }
    for (const TextureId texture : m_textures) {
        m_renderer.remove(texture);
    }
}

void ModModels::addRiderModels(std::span<const Mod> mods, const ContentList<RiderModel>& models, const Assets& assets) {
    for (const auto& [id, kind] : models) {
        for (const SeatKind seat : {SeatKind::SPORT, SeatKind::CRUISER}) {
            const TextId& own = seat == SeatKind::CRUISER ? kind.cruiser : kind.sport;
            for (const bool is_woman : {false, true}) {
                const TextId usual = riderModel(seat, {.is_woman = is_woman});
                const Model* const original = assets.models.find(usual);
                if (original == nullptr || original->levels.empty()) {
                    continue;
                }
                const ModAsset asset = findModAsset(mods, own);
                if (asset.mod == nullptr) {
                    if (own.mod() != "base") {
                        LOG_ERROR("mods", "no mod has the model {}", own.text());
                    }
                    continue;
                }
                const File file = {.id = own, .name = asset.mod->info.id + "/" + asset.path, .glb = asset.mod->files.at(asset.path),
                                   .parts = {RIDER_BONE_NAMES.begin(), RIDER_BONE_NAMES.end()}, .change = [&](GlbModel& model) { fitPerson(model, original->levels.front()); }};
                if (std::optional<std::pair<Model, ModelId>> added = upload(file)) {
                    m_models.rider_bodies[{id, usual}] = {std::move(added->first), added->second};
                }
            }
        }
    }
}

void ModModels::addGestures(std::span<const Mod> mods, const Gestures& gestures, const Assets& assets) {
    for (const auto& [id, kind] : gestures.kinds) {
        std::array<Animation, 2>& animations = m_models.gestures.emplace_back();
        for (const SeatKind seat : {SeatKind::SPORT, SeatKind::CRUISER}) {
            const bool is_cruiser = seat == SeatKind::CRUISER;
            const TextId& animation = is_cruiser && !kind.on_cruiser.empty() ? kind.on_cruiser : kind.animation;
            const ModAsset asset = findModAsset(mods, animation);
            std::string problem = "there is no such file";
            std::optional<Animation> read;
            if (asset.mod != nullptr) {
                read = readMovement(asset.path, asset.mod->files.at(asset.path), assets, is_cruiser ? FigureKind::CRUISER : FigureKind::SPORT, problem);
            }
            if (read) {
                animations[static_cast<std::size_t>(seat)] = std::move(*read);
            } else {
                LOG_ERROR("mods", "{}: {}", animation.text(), problem);
            }
        }
    }
}

bool haveEffects(std::span<const Mod> mods) {
    return std::ranges::any_of(mods, [](const Mod& mod) {
        const auto file = mod.files.lower_bound(EFFECT_FILES);
        return file != mod.files.end() && file->first.starts_with(EFFECT_FILES);
    });
}

std::optional<ModModels::Picture> ModModels::addPicture(std::span<const Mod> mods, const TextId& id, std::string& problem) {
    const ModAsset asset = findModAsset(mods, id);
    if (asset.mod == nullptr || !asset.path.ends_with(".png")) {
        problem = "its picture " + id.text() + " is missing or no .png";
        return std::nullopt;
    }
    const std::string& file = asset.mod->files.at(asset.path);
    const std::span<const std::uint8_t> png(reinterpret_cast<const std::uint8_t*>(file.data()), file.size());
    if (!isSafePng(png, "picture " + id.text(), problem)) {
        return std::nullopt;
    }
    std::optional<GlbPixels> pixels = readModPng(png);
    if (!pixels) {
        problem = "its picture " + id.text() + " is damaged";
        return std::nullopt;
    }
    const std::size_t bytes = std::max(pixels->rgba.size(), LEAST_PICTURE_BYTES);
    if (bytes > MAX_BYTES - m_bytes) {
        problem = "the mods' models and pictures are too large together";
        return std::nullopt;
    }
    m_bytes += bytes;
    Texture texture;
    texture.width = pixels->width;
    texture.height = pixels->height;
    texture.draw_mode = DrawMode::SEE_THROUGH;
    texture.repeats = false;
    texture.pixels = std::move(pixels->rgba);
    const TextureId uploaded = m_textures.emplace_back(m_renderer.addTexture(texture, id.text()));
    return Picture{uploaded, static_cast<float>(texture.width), static_cast<float>(texture.height)};
}

const ModModels::Picture* ModModels::picture(const TextId& id) {
    const auto known = m_drawn_pictures.find(id);
    if (known != m_drawn_pictures.end()) {
        return known->second ? &*known->second : nullptr;
    }
    std::string problem;
    std::optional<Picture>& added = m_drawn_pictures[id];
    if (findModAsset(m_drawn_mods, id).mod != nullptr) {  // else the script's own error says that there is none
        added = addPicture(m_drawn_mods, id, problem);
        if (!added) {
            LOG_ERROR("mods", "{}", problem);
        }
    }
    return added ? &*added : nullptr;
}

bool ModModels::hasModel(const TextId& id) {
    if (!m_models.models.contains(id) && m_looked_for.insert(id).second) {
        if (const ModAsset asset = findModAsset(m_drawn_mods, id); asset.mod != nullptr && asset.path.ends_with(".glb")) {
            const std::optional<WorldModel> object = objectOf(*asset.mod, id);
            add({id, asset.mod->info.id + "/" + asset.path, asset.mod->files.at(asset.path), object ? object->turns : std::vector<ModelTurn>()});
        }
    }
    return m_models.models.contains(id);
}

void ModModels::addEffects(std::span<const Mod> mods) {
    std::map<TextId, std::pair<TextureId, float>> pictures;
    std::map<TextId, std::string> refusals;  // so that each is looked at only once
    const auto findPicture = [&](EffectKind& kind, std::string& problem) {
        if (kind.picture.empty() || isGameAsset(kind.picture)) {
            return;
        }
        if (const auto found = pictures.find(kind.picture); found != pictures.end()) {
            std::tie(kind.texture, kind.shape) = found->second;
            return;
        }
        std::string& refused = refusals[kind.picture];
        const std::optional<Picture> picture = refused.empty() ? addPicture(mods, kind.picture, refused) : std::nullopt;
        if (!picture) {
            problem = refused;
            return;
        }
        kind.texture = picture->texture;
        kind.shape = picture->height / picture->width;
        pictures[kind.picture] = {kind.texture, kind.shape};
    };
    for (const Mod& mod : mods) {
        for (auto file = mod.files.lower_bound(EFFECT_FILES); file != mod.files.end() && file->first.starts_with(EFFECT_FILES); ++file) {
            const std::string name = file->first.substr(std::string_view(EFFECT_FILES).find('/') + 1);
            const std::optional<TextId> id = TextId::parse(mod.info.id + ":" + name.substr(0, name.rfind('.')));
            std::string problem = id && name.ends_with(".json") ? "" : "it must be a .json file";
            std::optional<EffectKind> kind = problem.empty() ? readEffect(file->second, problem) : std::nullopt;
            if (kind) {
                findPicture(*kind, problem);
            }
            if (!problem.empty()) {
                LOG_ERROR("mods", "{}/{}: {}", mod.info.id, file->first, problem);
                continue;
            }
            m_effects.kinds[*id] = std::move(*kind);
        }
    }
    for (const Mod& mod : mods) {  // the last one wins
        for (const auto& [original, own] : mod.replaces) {
            const std::optional<TextId> from = TextId::parse(original), to = TextId::parse(own);
            const int number = from ? numberIn(GAME_EFFECTS, *from) : -1;
            const auto kind = to ? m_effects.kinds.find(*to) : m_effects.kinds.end();
            if (number >= 0 && kind != m_effects.kinds.end()) {
                m_effects.looks[static_cast<std::size_t>(number)] = kind->second;
            }
        }
    }
}

void ModModels::add(const File& file) {
    if (std::optional<std::pair<Model, ModelId>> added = upload(file)) {
        m_models.uploaded.emplace(file.id, added->second);
        m_models.models.emplace(file.id, std::move(added->first));
    }
}

std::optional<std::pair<Model, ModelId>> ModModels::upload(const File& file) {
    const TextId& id = file.id;
    std::string problem;
    std::vector<std::string> parts = partsOf(file.turns);
    parts.insert(parts.end(), file.parts.begin(), file.parts.end());
    std::optional<GlbModel> read = readGlb(file.glb, readModPng, problem, parts);
    if (!read) {
        LOG_ERROR("mods", "{}: {}", file.name, problem);
        return std::nullopt;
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
        return std::nullopt;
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
        return std::pair{std::move(read->model), model};
    }
    return std::nullopt;
}
