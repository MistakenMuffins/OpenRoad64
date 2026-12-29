// The models that a race's mods bring along, on the graphics card for as long as this is there: for the mods of this PC
// and for those that a host has sent.
#pragma once

#include <functional>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "assets/assets.hpp"
#include "assets/glb.hpp"
#include "game/attachments.hpp"
#include "game/gestures.hpp"
#include "mods/mod.hpp"
#include "race_view/effects.hpp"
#include "render/asset_upload.hpp"
#include "render/renderer.hpp"
#include "worlds/world_file.hpp"

// For readGlb().
std::optional<GlbPixels> readModPng(std::span<const std::uint8_t> png);

// Whether they have or change any effects.
bool haveEffects(std::span<const Mod> mods);

class ModModels {
public:
    struct File {
        TextId id;
        std::string name;  // for the log: "my_mod/models/model_hat.glb"
        std::string_view glb;
        std::vector<ModelTurn> turns = {};
        std::vector<std::string> parts = {};             // more objects that have to stay apart
        std::function<void(GlbModel&)> change = nullptr;  // before it is given to the renderer
    };
    ModModels(Renderer& renderer, std::span<const File> files);
    // Those that attachments need. What can't be used is left out, and the log says why. The renderer has to stay.
    ModModels(Renderer& renderer, std::span<const Mod> mods, const Attachments& attachments);
    ~ModModels();
    // One more, such as that of a vehicle. Nothing happens for one of the game's, or if it is there already.
    void addModel(std::span<const Mod> mods, const TextId& model);
    // Their models for riders, each for a man and a woman on both kinds of bikes.
    void addRiderModels(std::span<const Mod> mods, const ContentList<RiderModel>& models, const Assets& assets);
    // The movements that they add for riders.
    void addGestures(std::span<const Mod> mods, const Gestures& gestures, const Assets& assets);
    ModModels(const ModModels&) = delete;
    ModModels& operator=(const ModModels&) = delete;

    // Their effects, and what they put in the place of the game's.
    void addEffects(std::span<const Mod> mods);

    // For what scripts draw: a picture or model of these mods, uploaded when it is first asked for. Null if there is none; the log
    // says why.
    struct Picture {
        TextureId texture;
        float width = 0, height = 0;  // pixels
    };
    void drawsFrom(std::vector<Mod> mods) { m_drawn_mods = std::move(mods); }
    const Picture* picture(const TextId& id);
    bool hasModel(const TextId& id);

    const ExtraModels& models() const { return m_models; }
    const EffectKinds& effects() const { return m_effects; }

private:
    void add(const File& file);
    // Null if there is something wrong with it; the log says what.
    std::optional<std::pair<Model, ModelId>> upload(const File& file);
    std::optional<Picture> addPicture(std::span<const Mod> mods, const TextId& id, std::string& problem);

    Renderer& m_renderer;
    ExtraModels m_models;
    EffectKinds m_effects;
    std::vector<TextureId> m_textures;
    std::size_t m_bytes = 0;
    std::vector<Mod> m_drawn_mods;
    std::map<TextId, std::optional<Picture>> m_drawn_pictures;
    std::set<TextId> m_looked_for;  // models
};
