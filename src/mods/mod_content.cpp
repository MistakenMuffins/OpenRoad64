#include "mods/mod_content.hpp"

#include <algorithm>
#include <iterator>
#include <utility>

#include "debug/log.hpp"
#include "mods/race_scripts.hpp"

std::string addModContent(std::span<const Mod> mods, Content& content) {
    std::vector<Mod> gameplay;
    std::ranges::copy_if(mods, std::back_inserter(gameplay), [](const Mod& mod) { return mod.info.kind == ModKind::GAMEPLAY; });
    World world;
    world.content = std::move(content);
    std::string error;
    if (!makeLuaScripts()->load(gameplay, world, error)) {
        LOG_WARNING("mods", "{}", error);
    }
    content = std::move(world.content);
    return error;
}
