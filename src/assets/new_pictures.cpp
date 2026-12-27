#include "new_pictures.hpp"

#include <fstream>
#include <iterator>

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
