// Gives all assets to a renderer, and remembers under which IDs.
#pragma once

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

// `instead` has pictures that are drawn in place of the assets' own ones with the same names.
UploadedAssets uploadAssets(Renderer& renderer, const Assets& assets, const ContentList<Texture>& instead = {});
