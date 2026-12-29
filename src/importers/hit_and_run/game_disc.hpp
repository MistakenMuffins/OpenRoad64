// The files on a GameCube disc, from the player's own copy of it: a file .iso or .gcm. It is only read.
#pragma once

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>

class GameDisc {
public:
    // Throws an ImportProblem if it isn't a disc whose number begins with `game`.
    GameDisc(const std::filesystem::path& path, const std::string& game);

    // All names are in small letters: "art/l1_terra.p3d".
    std::vector<std::string> filesIn(const std::string& beginning) const;
    bool has(const std::string& name) const { return m_places.contains(name); }
    std::vector<std::uint8_t> read(const std::string& name);
    // Only a part of a large one.
    std::vector<std::uint8_t> read(const std::string& name, std::uint32_t from, std::uint32_t size);

private:
    struct Place {
        std::uint32_t start = 0, size = 0;
    };
    const Place& find(const std::string& name) const;
    std::vector<std::uint8_t> readAt(std::uint32_t start, std::uint32_t size);
    void readNames();

    std::ifstream m_file;
    std::uint64_t m_size = 0;
    std::map<std::string, Place> m_places;
};
