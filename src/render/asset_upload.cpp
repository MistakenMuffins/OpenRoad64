#include "asset_upload.hpp"

#include <algorithm>
#include <array>

namespace {

// From where on the original shows the second and third level of a model, in metres.
const std::vector<float> LEVEL_DISTANCES = {15, 40};
const std::vector<float> PEOPLE_DISTANCES = {13.7f, 37};

// Where each picture of a skin is in its texture set.
constexpr std::array SKIN_SLOTS = {SkinPicture::HEAD, SkinPicture::TORSO, SkinPicture::FAR_AWAY};

int slotOf(SkinPicture picture) {
    for (std::size_t slot = 0; slot < SKIN_SLOTS.size(); slot++) {
        if (SKIN_SLOTS[slot] == picture) {
            return static_cast<int>(slot);
        }
    }
    return PartPicture::OWN;
}

Mesh meshOf(const GroundMesh& ground, const UploadedAssets& uploaded) {
    Mesh mesh = {ground.vertices, ground.colors, ground.indices, {}};
    for (const GroundPart& part : ground.parts) {
        mesh.parts.push_back({part.first_index, part.index_count, {uploaded.texture(part.texture)}});
    }
    return mesh;
}

BitmapFont bitmapFont(const Font& font, const Assets& assets, const UploadedAssets& uploaded) {
    BitmapFont out;
    out.line_height = static_cast<float>(font.height);
    const auto add = [&](char32_t character, const Glyph& glyph) {
        BitmapFont::Letter letter;
        letter.advance = static_cast<float>(glyph.advance);
        if (const Texture* const texture = assets.textures.find(glyph.texture)) {
            const auto width = static_cast<float>(texture->width);
            const auto height = static_cast<float>(texture->height);
            letter.texture = uploaded.texture(glyph.texture);
            letter.left = static_cast<float>(glyph.left) / width;
            letter.top = static_cast<float>(glyph.top) / height;
            letter.right = static_cast<float>(glyph.left + glyph.width) / width;
            letter.bottom = static_cast<float>(glyph.top + glyph.height) / height;
            letter.width = static_cast<float>(glyph.width);
            letter.height = static_cast<float>(glyph.height);
            letter.x = static_cast<float>(glyph.x_offset);
            letter.y = static_cast<float>(glyph.y_offset);
        }
        out.letters.emplace(character, letter);
    };
    for (const auto& [character, glyph] : font.glyphs) {
        add(character, glyph);
    }
    // A font without small letters shows capitals.
    for (char32_t character = U'a'; character <= U'z'; character++) {
        if (const Glyph* const glyph = font.find(character)) {
            add(character, *glyph);  // changes nothing if it has one
        }
    }
    return out;
}

}  // namespace

UploadedAssets uploadAssets(Renderer& renderer, const Assets& assets, const ContentList<Texture>& instead) {
    UploadedAssets uploaded;
    const auto chosen = [&instead](const TextId& id, const Texture& texture) -> const Texture& {
        const Texture* const other = instead.find(id);
        return other != nullptr ? *other : texture;
    };
    for (const auto& [id, texture] : assets.textures) {
        uploaded.textures.emplace(id, renderer.addTexture(chosen(id, texture), id.text()));
    }
    for (const auto& [id, sprite] : assets.sprites) {
        uploaded.sprites.emplace(id, renderer.addTexture(chosen(id, sprite), id.text()));
    }

    for (const auto& [id, font] : assets.fonts) {
        uploaded.fonts.emplace(id, bitmapFont(font, assets, uploaded));
    }

    ModelOptions options = {
        [&](const ModelPart& part) { return PartPicture{uploaded.texture(part.texture), slotOf(part.skin)}; },
        {},
    };
    for (const auto& [id, model] : assets.models) {
        const bool is_person = std::ranges::any_of(model.levels, [](const DetailLevel& level) {
            return std::ranges::any_of(level.parts, [](const ModelPart& part) { return part.skin != SkinPicture::NONE; });
        });
        options.level_distances = is_person ? PEOPLE_DISTANCES : LEVEL_DISTANCES;
        uploaded.models.emplace(id, renderer.addModel(model, options, id.text()));
    }
    for (int skin = 0; skin < SKIN_COUNT; skin++) {
        std::array<TextureId, SKIN_SLOTS.size()> pictures;
        for (std::size_t slot = 0; slot < SKIN_SLOTS.size(); slot++) {
            pictures[slot] = uploaded.texture(skinTexture(skin, SKIN_SLOTS[slot]));
        }
        uploaded.skins.push_back(renderer.addTextureSet(pictures));
    }

    for (const WorldCell& cell : assets.world.cells) {
        const bool has_ground = cell.exists && !cell.mesh.indices.empty();
        uploaded.cells.push_back(has_ground ? renderer.addMesh(meshOf(cell.mesh, uploaded), "ground") : ModelId{});
    }
    std::vector<TextureId> sky;
    for (int number = SPRITE_SKY_01; number <= SPRITE_SKY_16; number++) {
        sky.push_back(uploaded.sprite(baseId(AssetKind::SPRITE, number)));
    }
    uploaded.sky = renderer.addTextureSet(sky);
    return uploaded;
}
