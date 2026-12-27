#include "asset_names.hpp"

#include <algorithm>
#include <format>
#include <map>
#include <utility>

namespace {

constexpr AssetName ASSET_NAMES[] = {
#define MODEL(number, name, original_name) {AssetKind::MODEL, number, #name, original_name},
#define TEXTURE(number, name, original_name) {AssetKind::TEXTURE, number, #name, original_name},
#define SPRITE(number, name, original_name) {AssetKind::SPRITE, number, #name, original_name},
#define FONT(number, name, original_name) {AssetKind::FONT, number, #name, original_name},
#define TRACK(number, name, original_name) {AssetKind::TRACK, number, #name, original_name},
#define ANIM(number, name, original_name) {AssetKind::ANIM, number, #name, original_name},
#include "asset_names.inc"
#undef MODEL
#undef TEXTURE
#undef SPRITE
#undef FONT
#undef TRACK
#undef ANIM
};

// "base:model_blimp" from "MODEL_BLIMP".
TextId idFromConstant(std::string_view name) {
    std::string text = "base:";
    for (const char c : name) {
        text += c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
    }
    return TextId::parse(text).value_or(TextId());
}

std::string_view firstWord(AssetKind kind) {
    switch (kind) {
        case AssetKind::MODEL: return "MODEL";
        case AssetKind::TEXTURE: return "TEXTURE";
        case AssetKind::SPRITE: return "SPRITE";
        case AssetKind::FONT: return "FONT";
        case AssetKind::TRACK: return "TRACK";
        case AssetKind::ANIM: return "ANIM";
    }
    return "";
}

using IdsByNumber = std::map<std::pair<AssetKind, int>, TextId>;

IdsByNumber makeIds() {
    IdsByNumber ids;
    for (const AssetName& asset : assetNames()) {
        ids.emplace(std::pair(asset.kind, asset.number), idFromConstant(asset.name));
    }
    return ids;
}

}  // namespace

std::span<const AssetName> assetNames() {
    return ASSET_NAMES;
}

bool isGameModel(const TextId& id) {
    return std::ranges::any_of(assetNames(), [&](const AssetName& asset) { return asset.kind == AssetKind::MODEL && baseId(asset.kind, asset.number) == id; });
}

TextId baseId(AssetKind kind, int number) {
    static const IdsByNumber s_ids = makeIds();
    const auto found = s_ids.find({kind, number});
    return found != s_ids.end() ? found->second : idFromConstant(std::format("{}_{}", firstWord(kind), number));
}

std::string assetPath(const TextId& id) {
    const std::string_view name = std::string_view(id.text()).substr(id.text().find(':') + 1);
    const std::string_view folder = name.substr(0, name.find('_'));
    return std::format("{}s/{}", folder, name);
}
