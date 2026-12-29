// Gives all assets to a renderer, and remembers under which IDs.
#pragma once

#include <array>
#include <map>
#include <vector>

#include "assets/assets.hpp"
#include "renderer.hpp"

struct UploadedAssets {
    // Under the same names as in Assets. Nothing for one that couldn't be used; the log says why.
    std::map<TextId, TextureId> textures;
    std::map<TextId, TextureId> sprites;
    std::map<TextId, ModelId> models;
    std::map<TextId, BitmapFont> fonts;
    std::vector<TextureSetId> skins;  // by number, for Instance::textures of people
    std::vector<ModelId> cells;       // the ground, as WorldMap::cells; nothing where there is none
    TextureSetId sky;                 // for Panorama::strips
    TextureId fog_cloud;              // not from the ROM

    TextureId texture(const TextId& id) const { return find(textures, id); }
    TextureId sprite(const TextId& id) const { return find(sprites, id); }
    ModelId model(const TextId& id) const { return find(models, id); }

private:
    template <typename T>
    static T find(const std::map<TextId, T>& list, const TextId& id) {
        const auto found = list.find(id);
        return found == list.end() ? T{} : found->second;
    }
};

// Models that aren't the game's own, but mods brought along for a race. See program/mod_models.hpp.
struct ExtraModels {
    std::map<TextId, Model> models;
    std::map<TextId, ModelId> uploaded;
    // Those for riders, with the bones of each of the game's own that they stand in for: by the kind and that one's name.
    struct RiderBody {
        Model model;
        ModelId uploaded;
    };
    std::map<std::pair<TextId, TextId>, RiderBody> rider_bodies;
    std::vector<std::array<Animation, FIGURE_KIND_COUNT>> gestures;  // GestureAnimations, in the order of Content::gestures
};

// Which of UploadedAssets::skins' pictures goes on such a part: PartPicture::slot.
int slotOf(SkinPicture picture);

// The ground of all cells, as UploadedAssets::cells. Its textures have to be there already.
std::vector<ModelId> uploadGround(Renderer& renderer, const WorldMap& world, const UploadedAssets& uploaded);

// `instead` has pictures that are drawn in place of the assets' own ones with the same names.
UploadedAssets uploadAssets(Renderer& renderer, const Assets& assets, const ContentList<Texture>& instead = {});
