#include "replacements.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <utility>

#include "assets/asset_names.hpp"
#include "assets/fit_model.hpp"
#include "assets/mod_assets.hpp"
#include "assets/model_places.hpp"
#include "core/json.hpp"
#include "debug/log.hpp"
#include "game/core/angles.hpp"
#include "game/race/race_content.hpp"
#include "object_files.hpp"
#include "race_view/figures.hpp"
#include "race_view/object_lights.hpp"
#include "worlds/own_models.hpp"

namespace {

// The bones of what a rider holds. The first one is in his hand.
constexpr std::array<std::string_view, WEAPON_BONE_COUNT> WEAPON_BONE_NAMES = {"grip", "part_2", "part_3", "part_4"};

std::string_view nameOf(const TextId& id) { return std::string_view(id.text()).substr(id.mod().size() + 1); }
bool isModel(const Replacement& replacement) { return nameOf(replacement.original).starts_with("model_"); }

bool isPerson(const Model& model) {
    return std::ranges::any_of(model.levels.front().parts, [](const ModelPart& part) { return part.skin != SkinPicture::NONE; });
}
bool isWeapon(const TextId& id) { return nameOf(id).starts_with("model_weapon_"); }

std::vector<std::string> bonesOf(const TextId& id, const Model& original) {
    if (isPerson(original)) {
        return {RIDER_BONE_NAMES.begin(), RIDER_BONE_NAMES.end()};
    }
    return isWeapon(id) ? std::vector<std::string>(WEAPON_BONE_NAMES.begin(), WEAPON_BONE_NAMES.end()) : std::vector<std::string>();
}

bool isVehicle(const TextId& id, const Assets& assets) {
    const auto is_it = [&](const VehicleModel& vehicle) { return assets.world.object_kinds[static_cast<std::size_t>(vehicle.object_kind)].model == id; };
    return isBikeModel(id) || std::ranges::any_of(vehicleModels(assets.world), is_it);
}

// Materials with these names have the pictures of whoever it is, as the original's do.
void useSkins(GlbModel& model) {
    constexpr std::pair<std::string_view, SkinPicture> SKINS[] = {{"skin_head", SkinPicture::HEAD}, {"skin_torso", SkinPicture::TORSO}};
    for (ModelPart& part : model.model.levels.front().parts) {
        for (std::size_t i = 0; i < model.materials.size(); i++) {
            for (const auto& [name, skin] : SKINS) {
                part.skin = part.texture == glbTexture(i) && model.materials[i] == name ? skin : part.skin;
            }
        }
    }
}

void fit(GlbModel& model, const TextId& id, const Model& original, const Assets& assets) {
    const DetailLevel& level = original.levels.front();
    if (isPerson(original)) {
        useSkins(model);
        fitToSkeleton(model, level, RIDER_BONE_NAMES, BONE_TORSO);
    } else if (isWeapon(id) && level.bones.size() > 1) {
        fitToSkeleton(model, level, WEAPON_BONE_NAMES, 1);
    } else {
        const float front = frontOf(id, original);
        standLike(model.model, original, front, front != 0 || isVehicle(id, assets));
    }
}

const Model* findOriginal(const Assets& assets, const Replacement& replacement) {
    const Model* const original = assets.models.find(replacement.original);
    if (original == nullptr || original->levels.empty()) {
        LOG_ERROR("mods", "{}: the game has no {}", replacement.name, replacement.original.text());
        return nullptr;
    }
    return original;
}

std::vector<ModelTurn> turnsOf(const Replacement& replacement) { return replacement.object ? replacement.object->turns : std::vector<ModelTurn>(); }

// Under which name the lights of such a model are: a bike's are its own.
TextId lightsName(const Assets& assets, const TextId& model) {
    const auto bike = std::ranges::find_if(assets.bike_tunings, [&](const auto& entry) { return bikeModel(entry.id) == model; });
    return bike != assets.bike_tunings.end() ? bike->id : model;
}

// They are where the mod's file has them, and `model` was moved to where the original is.
std::vector<ObjectLight> movedWith(const Model& model, std::vector<ObjectLight> lights) {
    const Bone& root = model.levels.front().bones.front();
    for (ObjectLight& light : lights) {
        light.position = RR_vec3Add(root.position, RR_quatRotate(root.rotation, light.position));
        light.turn += model.front.value_or(0);
    }
    return lights;
}

std::optional<Animation> readAnimation(const Assets& assets, const Replacement& replacement) {
    const std::string_view name = nameOf(replacement.original);
    const Animation* const original = assets.animations.find(replacement.original);
    if (original == nullptr || original->tracks.size() != RIDER_BONE_NAMES.size()) {
        LOG_ERROR("mods", "{}: the game has no animation of a rider or of people that is called {}", replacement.name, replacement.original.text());
        return std::nullopt;
    }
    const ModelNumber body = name.starts_with("anim_pedestrian_") ? MODEL_PEDESTRIAN : name.starts_with("anim_rider_cruiser_") ? MODEL_RIDER_CRUISER_MAN : MODEL_RIDER_SPORT_MAN;
    const Model* const person = assets.models.find(baseId(body));
    std::string problem = "the ROM has nobody for it";
    std::optional<Animation> animation;
    if (person != nullptr) {
        animation = readGlbAnimation(*replacement.glb, {&person->levels.front(), RIDER_BONE_NAMES}, "", problem);
    }
    if (!animation) {
        LOG_ERROR("mods", "{}: {}", replacement.name, problem);
    }
    return animation;
}

bool isSame(const Replacement& a, const Replacement& b) {
    const auto look = [](const Replacement& replacement) { return writeJson(replacement.object ? replacement.object->look : Json()); };
    return a.original == b.original && a.own == b.own && *a.glb == *b.glb && look(a) == look(b);
}

}  // namespace

std::vector<Replacement> replacementsOf(std::span<const Mod> mods) {
    std::map<TextId, Replacement> all;
    for (const Mod& mod : mods) {
        for (const auto& [original, own] : mod.replaces) {
            const std::optional<TextId> from = TextId::parse(original), to = TextId::parse(own);
            const ModAsset asset = to ? findModAsset(std::span(&mod, 1), *to) : ModAsset{};
            if (!from || asset.mod == nullptr || !asset.path.ends_with(".glb")) {
                LOG_ERROR("mods", "{}: there is no file for {}, which is to replace {}", mod.info.id, own, original);
                continue;
            }
            all[*from] = {*from, *to, mod.info.id + "/" + asset.path, std::make_shared<const std::string>(mod.files.at(asset.path)), objectOf(mod, *to)};
        }
    }
    std::vector<Replacement> replacements;
    std::ranges::transform(all, std::back_inserter(replacements), [](auto& entry) { return std::move(entry.second); });
    return replacements;
}

void Replacements::restore(Assets& assets, UploadedAssets& uploaded) {
    for (auto& [id, original] : m_models) {
        *assets.models.find(id) = std::move(original.model);
        uploaded.models[id] = original.uploaded;
    }
    for (auto& [id, original] : m_animations) {
        *assets.animations.find(id) = std::move(original);
    }
    for (auto& [id, lights] : m_lights) {
        assets.object_lights[id] = std::move(lights);
    }
    for (const TextId& id : m_ignoring) {
        assets.ignore_light.erase(id);
    }
    m_ignoring.clear();
    m_models.clear();
    m_animations.clear();
    m_lights.clear();
    m_own.reset();
}

void Replacements::use(std::span<const Mod> mods, Assets& assets, UploadedAssets& uploaded, Renderer& renderer) {
    std::vector<Replacement> wanted = replacementsOf(mods);
    if (std::ranges::equal(wanted, m_all, isSame)) {
        return;
    }
    restore(assets, uploaded);
    m_all = std::move(wanted);
    replaceModels(assets, uploaded, renderer);
    // Models first: an animation goes by the bones of the game's own people, which others have to have as well.
    for (const Replacement& replacement : m_all) {
        if (!isModel(replacement)) {
            if (std::optional<Animation> animation = readAnimation(assets, replacement)) {
                m_animations[replacement.original] = std::exchange(*assets.animations.find(replacement.original), std::move(*animation));
            }
        }
    }
}

void Replacements::replaceModels(Assets& assets, UploadedAssets& uploaded, Renderer& renderer) {
    std::vector<ModModels::File> files;
    for (const Replacement& replacement : m_all) {
        const Model* const original = isModel(replacement) ? findOriginal(assets, replacement) : nullptr;
        if (original != nullptr) {
            // By the original's name: one file may replace several things.
            files.push_back({replacement.original, replacement.name, *replacement.glb, turnsOf(replacement), bonesOf(replacement.original, *original),
                             [&assets, original, id = replacement.original](GlbModel& model) { fit(model, id, *original, assets); }});
        }
    }
    if (files.empty()) {
        return;
    }
    m_own = std::make_unique<ModModels>(renderer, files);
    for (const Replacement& replacement : m_all) {
        const TextId& id = replacement.original;
        const auto model = m_own->models().models.find(id);
        if (model == m_own->models().models.end()) {
            continue;
        }
        m_models[id] = {std::exchange(*assets.models.find(id), model->second), std::exchange(uploaded.models[id], m_own->models().uploaded.at(id))};
        if (!replacement.object) {
            continue;
        }
        const TextId name = lightsName(assets, id);
        if (replacement.object->look.find("lights") != nullptr) {
            m_lights[name] = std::exchange(assets.object_lights[name], movedWith(model->second, lightsIn(replacement.object->look, replacement.name, isBikeModel(id))));
        }
        if (ignoresLight(replacement.object->look) && assets.ignore_light.insert(name).second) {
            m_ignoring.push_back(name);
        }
    }
}

void replaceForMenus(std::span<const Mod> mods, Assets& assets) {
    int number = 0;
    for (const Replacement& replacement : replacementsOf(mods)) {
        const std::string_view name = nameOf(replacement.original);
        const bool is_shown = isBikeModel(replacement.original) || name.ends_with("_menu") || replacement.original == baseId(MODEL_TROPHY) || replacement.original == baseId(MODEL_MONEY);
        const Model* const original = is_shown && name.starts_with("model_") ? findOriginal(assets, replacement) : nullptr;
        if (original == nullptr) {
            continue;
        }
        std::string problem;
        std::optional<GlbModel> read = readGlb(*replacement.glb, readModPng, problem, bonesOf(replacement.original, *original));
        if (!read) {
            continue;  // the log tells it when the race begins
        }
        fit(*read, replacement.original, *original, assets);
        const auto pictureName = [&](std::size_t picture) { return TextId::parse(std::format("glb_{}:{}", number, picture)).value_or(TextId()); };
        for (ModelPart& part : read->model.levels.front().parts) {
            for (std::size_t i = 0; i < read->textures.size(); i++) {
                if (part.texture == glbTexture(i)) {
                    part.texture = pictureName(i);
                    break;
                }
            }
        }
        for (std::size_t i = 0; i < read->textures.size(); i++) {
            assets.textures.add(pictureName(i), std::move(read->textures[i]));
        }
        *assets.models.find(replacement.original) = std::move(read->model);
        number++;
    }
}
