#include "new_pictures.hpp"

#include <fstream>
#include <iterator>
#include <system_error>

#include "debug/log.hpp"

std::optional<Json> readNewGraphics(const std::filesystem::path& art_folder) {
    std::ifstream file(art_folder / "new_graphics.json", std::ios::binary);
    if (!file) {
        return std::nullopt;
    }
    const std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    std::string error;
    std::optional<Json> json = parseJson(text, error);
    if (!json) {
        LOG_ERROR("art", "art/new_graphics.json: {}", error);
    }
    return json;
}

std::string artFileName(const Json* json) {
    const std::string* const name = json != nullptr ? json->as<std::string>() : nullptr;
    const bool is_inside = name != nullptr && name->find("..") == std::string::npos && name->find(':') == std::string::npos && !name->starts_with('/') && !name->starts_with('\\');
    return is_inside ? *name : "";
}

NewPictures newPictures(const Json& graphics) {
    NewPictures pictures;
    const Json* const part = graphics.find("pictures");
    const Json::Object* const entries = part != nullptr ? part->as<Json::Object>() : nullptr;
    for (std::size_t i = 0; entries != nullptr && i < entries->size(); i++) {
        const auto& [name, value] = (*entries)[i];
        const std::optional<TextId> id = TextId::parse(name);
        const std::string file = artFileName(&value);
        if (id && !file.empty()) {
            pictures[*id] = file;
        } else {
            LOG_WARNING("art", "art/new_graphics.json: '{}' can't be used", name);
        }
    }
    return pictures;
}

NewPictures hudPictures(const std::filesystem::path& art_folder) {
    NewPictures pictures;
    std::error_code error;  // without the folder there are none
    for (const std::filesystem::directory_entry& entry : std::filesystem::directory_iterator(art_folder / "hud", error)) {
        if (entry.path().extension() != ".png") {
            continue;
        }
        const std::u8string stem = entry.path().stem().u8string();
        const std::string name(stem.begin(), stem.end());
        if (const std::optional<TextId> id = TextId::parse("base:sprite_" + name)) {
            pictures[*id] = "hud/" + name + ".png";
        } else {
            LOG_WARNING("art", "art/hud/{}.png can't be used: a name has only lower-case letters, digits and _", name);
        }
    }
    return pictures;
}
