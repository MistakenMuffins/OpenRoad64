#include "rom.hpp"

#include <SDL3/SDL.h>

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
