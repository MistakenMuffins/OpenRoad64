// Pictures for the importers: other games' formats become PNG files.
#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

struct Picture {
    int width = 0, height = 0;
    std::vector<std::uint8_t> rgba;  // row by row from the top
};

std::optional<Picture> readPng(std::span<const std::uint8_t> file);
// A DDS file with DXT1, DXT3 or DXT5. Only its largest size.
std::optional<Picture> readDds(std::span<const std::uint8_t> file);
// Empty if it doesn't work.
std::string writePng(const Picture& picture);
