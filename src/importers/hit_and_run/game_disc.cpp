#include "game_disc.hpp"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <system_error>
#include <utility>

#include "importers/importer.hpp"

namespace {

constexpr std::uint32_t MAGIC_PLACE = 0x1C, MAGIC = 0xC2339F3D, LIST_PLACE = 0x424, ENTRY_SIZE = 12, LARGEST_LIST = 16 << 20;

std::uint32_t bigU32(const std::vector<std::uint8_t>& bytes, std::size_t at) {
    return static_cast<std::uint32_t>(bytes[at]) << 24 | static_cast<std::uint32_t>(bytes[at + 1]) << 16 | static_cast<std::uint32_t>(bytes[at + 2]) << 8 | bytes[at + 3];
}

}  // namespace

GameDisc::GameDisc(const std::filesystem::path& path, const std::string& game) : m_file(path, std::ios::binary) {
    std::error_code error;
    m_size = std::filesystem::file_size(path, error);
    if (!m_file || error) {
        throw ImportProblem("import.cant_open", "the file can't be opened");
    }
    if (m_size < LIST_PLACE + 8) {
        throw ImportProblem(IMPORT_NOT_THE_GAME, "the file is too small for a disc");
    }
    const std::vector<std::uint8_t> head = readAt(0, LIST_PLACE + 8);
    if (bigU32(head, MAGIC_PLACE) != MAGIC || !std::equal(game.begin(), game.end(), head.begin())) {
        throw ImportProblem(IMPORT_NOT_THE_GAME, "it isn't the GameCube disc of this game");
    }
    readNames();
}

void GameDisc::readNames() {
    const std::vector<std::uint8_t> place = readAt(LIST_PLACE, 8);
    const std::uint32_t size = bigU32(place, 4);
    if (size < ENTRY_SIZE || size > LARGEST_LIST) {
        throw ImportProblem(IMPORT_DAMAGED, "the disc's list of files is damaged");
    }
    const std::vector<std::uint8_t> list = readAt(bigU32(place, 0), size);
    const std::uint32_t count = bigU32(list, 8);
    if (count > size / ENTRY_SIZE) {
        throw ImportProblem(IMPORT_DAMAGED, "the disc's list of files is damaged");
    }
    std::vector<std::pair<std::uint32_t, std::string>> folders = {{count, ""}};  // each with the number of the first entry behind it
    for (std::uint32_t i = 1; i < count; i++) {
        while (folders.size() > 1 && i >= folders.back().first) {
            folders.pop_back();
        }
        const std::uint32_t kind = bigU32(list, i * ENTRY_SIZE), first = bigU32(list, i * ENTRY_SIZE + 4), second = bigU32(list, i * ENTRY_SIZE + 8);
        std::string name = folders.back().second;
        for (std::size_t at = count * ENTRY_SIZE + (kind & 0xFFFFFF); at < list.size() && list[at] != 0; at++) {
            name.push_back(static_cast<char>(std::tolower(list[at])));
        }
        if (kind >> 24 != 0) {
            folders.emplace_back(second, name + "/");
        } else {
            m_places[name] = {first, second};
        }
    }
}

std::vector<std::uint8_t> GameDisc::readAt(std::uint32_t start, std::uint32_t size) {
    if (start > m_size || size > m_size - start) {
        throw ImportProblem(IMPORT_DAMAGED, "the file ends too early");
    }
    std::vector<std::uint8_t> bytes(size);
    m_file.seekg(start);
    m_file.read(reinterpret_cast<char*>(bytes.data()), size);
    if (!m_file) {
        throw ImportProblem(IMPORT_DAMAGED, "the file can't be read");
    }
    return bytes;
}

std::vector<std::string> GameDisc::filesIn(const std::string& beginning) const {
    std::vector<std::string> names;
    for (auto file = m_places.lower_bound(beginning); file != m_places.end() && file->first.starts_with(beginning); ++file) {
        names.push_back(file->first);
    }
    return names;
}

const GameDisc::Place& GameDisc::find(const std::string& name) const {
    const auto found = m_places.find(name);
    if (found == m_places.end()) {
        throw ImportProblem(IMPORT_DAMAGED, "the disc has no " + name);
    }
    return found->second;
}

std::vector<std::uint8_t> GameDisc::read(const std::string& name) {
    const Place& place = find(name);
    return readAt(place.start, place.size);
}

std::vector<std::uint8_t> GameDisc::read(const std::string& name, std::uint32_t from, std::uint32_t size) {
    const Place& place = find(name);
    if (from > place.size || size > place.size - from) {
        throw ImportProblem(IMPORT_DAMAGED, name + " ends too early");
    }
    return readAt(place.start + from, size);
}
