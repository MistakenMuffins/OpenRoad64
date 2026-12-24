// Reads a whole file, for the tests that get a ROM.
#pragma once

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <vector>

inline std::vector<std::uint8_t> readWholeFile(const std::filesystem::path& path) {
    std::error_code error;
    const std::uintmax_t size = std::filesystem::file_size(path, error);
    std::vector<std::uint8_t> bytes(error ? 0 : static_cast<std::size_t>(size));
    std::ifstream file(path, std::ios::binary);
    file.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    return file ? bytes : std::vector<std::uint8_t>();
}
