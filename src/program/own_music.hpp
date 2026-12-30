// The player's own songs: whatever is in the folder music/ beside the program, also in folders in there.
//
//     std::vector<OwnSong> songs = songsIn(folder);                        // by their names. Quick, but not for every picture
//     std::optional<Sound> sound = readOwnSong(songs[0], problem, &stop);  // takes its time: in another thread
#pragma once

#include <atomic>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "assets/sound.hpp"
#include "core/text_id.hpp"

struct OwnSong {
    TextId id;          // "music:file_...", made from its place in the folder, so it is the same each time
    std::string title;  // the file's name without its ending
    std::filesystem::path path;
};

std::vector<OwnSong> songsIn(const std::filesystem::path& folder);
std::optional<Sound> readOwnSong(const OwnSong& song, std::string& problem, const std::atomic<bool>* stop = nullptr);
