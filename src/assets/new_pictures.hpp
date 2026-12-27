// The new graphics that take the place of the original's pictures one by one, from "pictures" in art/new_graphics.json:
//
//     "pictures": { "base:sprite_arena_1": "Menu/arena_1.png", "base:texture_road": "World/road.png" }
//
// Menus and races both ask here, so whatever is added to that file is there in all of them.
#pragma once

#include <filesystem>
#include <map>
#include <optional>
#include <string>

#include "core/json.hpp"
#include "core/text_id.hpp"

// By name: a file in the art folder. Empty if there are none.
using NewPictures = std::map<TextId, std::string>;
NewPictures newPictures(const Json& graphics);
// The whole file. Nothing if it isn't there or is damaged; the log says so.
std::optional<Json> readNewGraphics(const std::filesystem::path& art_folder);
// A file's name in there. Empty unless it stays within the art folder.
std::string artFileName(const Json* json);
