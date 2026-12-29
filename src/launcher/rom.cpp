#include "rom.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cstdint>
#include <utility>
#include <vector>

#include "assets/rom_data.hpp"

RomStatus checkRom(const std::string& path) {
    SDL_PathInfo info;
    if (path.empty() || !SDL_GetPathInfo(path.c_str(), &info) || info.type != SDL_PATHTYPE_FILE) {
        return RomStatus::MISSING;
    }
    if (info.size != ROM_SIZE) {
        return RomStatus::NOT_THE_GAME;
    }
    std::size_t size = 0;
    auto* const loaded = static_cast<std::uint8_t*>(SDL_LoadFile(path.c_str(), &size));
    if (loaded == nullptr) {
        return RomStatus::MISSING;
    }
    std::vector<std::uint8_t> file(loaded, loaded + size);
    SDL_free(loaded);
    return Rom::check(std::move(file)) ? RomStatus::READY : RomStatus::NOT_THE_GAME;
}

std::string findRomIn(const std::string& folder) {
    std::vector<std::string> names;
    const auto add = [](void* list, const char*, const char* name) {
        const char* const ending = SDL_strrchr(name, '.');
        if (ending != nullptr && (SDL_strcasecmp(ending, ".z64") == 0 || SDL_strcasecmp(ending, ".v64") == 0 || SDL_strcasecmp(ending, ".n64") == 0)) {
            static_cast<std::vector<std::string>*>(list)->push_back(name);
        }
        return SDL_ENUM_CONTINUE;
    };
    SDL_EnumerateDirectory(folder.c_str(), add, &names);
    std::ranges::sort(names);  // so that of several it is always the same one
    const auto found = std::ranges::find_if(names, [&](const std::string& name) { return checkRom(folder + name) == RomStatus::READY; });
    return found == names.end() ? "" : folder + *found;
}
