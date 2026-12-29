// Replays as files. Only the version of the game that wrote one can read it: in another one the race might go another way.
// A file may come from somebody else, so nothing in it is trusted.
#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "replay.hpp"

constexpr const char* REPLAY_ENDING = ".or64replay";

// What a list shows.
struct ReplayInfo {
    std::string name;  // of the file, without its ending
    bool is_readable = false;  // false: damaged, or from another version of the game. Then the rest is empty
    TextId track;
    GameMode mode = GameMode::THRASH;
    float seconds = 0;
    int riders = 0;
    bool has_crashes = false;
};

Bytes packReplay(const Replay& replay);
// Mods that stay on their PC have no files in it: see takeOwnMods().
std::optional<Replay> unpackReplay(std::span<const std::uint8_t> bytes);

// The newest first.
std::vector<ReplayInfo> listReplays(const std::filesystem::path& folder);
// `name` is made longer if there is such a file already. Gives back the name that it has, or nothing if it couldn't be saved.
std::optional<std::string> saveReplay(const std::filesystem::path& folder, const std::string& name, const Replay& replay);
std::optional<Replay> loadReplay(const std::filesystem::path& folder, const std::string& name);
bool removeReplay(const std::filesystem::path& folder, const std::string& name);
