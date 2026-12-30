#include "own_music.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <format>
#include <fstream>
#include <iterator>
#include <string_view>
#include <system_error>

#include "audio/system_decoder.hpp"
#include "program/mod_sounds.hpp"

namespace {

namespace fs = std::filesystem;

constexpr std::array<std::string_view, 7> ENDINGS = {".ogg", ".wav", ".mp3", ".flac", ".m4a", ".aac", ".wma"};
constexpr std::size_t MOST_SONGS = 10'000;
constexpr double LONGEST = 30 * 60;  // seconds. All of a song is in memory while it plays

std::string textOf(const fs::path& path) {
    const std::u8string text = path.generic_u8string();
    return std::string(text.begin(), text.end());
}

// In small letters, or nothing if it has others than a song's could have.
std::string endingOf(const fs::path& path) {
    std::string ending = textOf(path.extension());
    std::ranges::transform(ending, ending.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; });
    return ending;
}

TextId idOf(const std::string& place) {
    std::uint64_t mixed = 14695981039346656037u;  // FNV-1a
    for (const char c : place) {
        mixed = (mixed ^ static_cast<std::uint8_t>(c)) * 1099511628211u;
    }
    return *TextId::parse(std::format("music:file_{:016x}", mixed));
}

}  // namespace

std::vector<OwnSong> songsIn(const fs::path& folder) {
    std::vector<OwnSong> songs;
    std::error_code error;
    fs::recursive_directory_iterator file(folder, fs::directory_options::skip_permission_denied, error);
    for (; !error && file != fs::recursive_directory_iterator() && songs.size() < MOST_SONGS; file.increment(error)) {
        std::error_code no_file;
        if (file->is_regular_file(no_file) && std::ranges::find(ENDINGS, endingOf(file->path())) != ENDINGS.end()) {
            songs.push_back({idOf(textOf(file->path().lexically_relative(folder))), textOf(file->path().stem()), file->path()});
        }
    }
    std::ranges::sort(songs, {}, &OwnSong::path);
    return songs;
}

std::optional<Sound> readOwnSong(const OwnSong& song, std::string& problem, const std::atomic<bool>* stop) {
    const std::string ending = endingOf(song.path);
    if (ending != ".ogg" && ending != ".wav") {
        const std::optional<DecodedSound> decoded = readWithSystem(song.path, LONGEST, problem, stop);
        return decoded ? soundOf(*decoded, LONGEST, problem) : std::nullopt;
    }
    std::ifstream file(song.path, std::ios::binary);
    const std::string bytes(std::istreambuf_iterator<char>(file), {});
    if (!file.good() && !file.eof()) {
        problem = "it can't be opened";
        return std::nullopt;
    }
    return readSoundFile(ending, bytes, LONGEST, problem, stop);
}
