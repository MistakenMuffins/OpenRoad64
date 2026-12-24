#include "mod_assets.hpp"

#include "asset_names.hpp"

ModAsset findModAsset(std::span<const Mod> mods, const TextId& id) {
    if (id.empty()) {
        return {};
    }
    const std::string start = assetPath(id) + ".";
    for (auto mod = mods.rbegin(); mod != mods.rend(); ++mod) {
        if (id.mod() != "base" && id.mod() != mod->info.id) {
            continue;
        }
        const auto file = mod->files.lower_bound(start);
        if (file != mod->files.end() && file->first.starts_with(start)) {
            return {&*mod, file->first};
        }
    }
    return {};
}
