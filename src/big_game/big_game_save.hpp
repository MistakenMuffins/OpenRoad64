// Saved games: big_game_1.json and so on, one file for each place. In each everybody has a drawer of their own, the game itself
// "base"; drawers that this program doesn't know are kept. The game saved before stays beside it as big_game_1.backup.json, and is
// taken if the newer one is damaged.
#pragma once

#include <filesystem>
#include <optional>
#include <string>

#include "big_game_rules.hpp"

constexpr int BIG_GAME_SAVE_VERSION = 1;

// What a mod keeps in its drawer: `key` is "my_mod:wins". Null if there is nothing.
const Json* keptValue(const BigGame& game, const TextId& key);
constexpr std::size_t MOST_KEPT = 100;  // values of one mod
// Nothing takes it away. False if the drawer is full.
bool keepValue(BigGame& game, const TextId& key, const std::optional<Json>& value);

Json saveOf(const BigGame& game);
// Files from strangers are safe too: what makes no sense is put right, or it is no saved game. `error` then says why.
std::optional<BigGame> gameOf(const Json& save, const BigGameSettings& settings, std::string& error);

// `place` counts from 1. False if it couldn't be written; what was there is then still there.
bool writeSave(const std::filesystem::path& folder, int place, const BigGame& game);

struct SavedGame {
    std::optional<BigGame> game;  // nothing: the place is empty, or it can't be read
    bool is_damaged = false;      // there is one, but neither it nor the one before can be read
    bool is_backup = false;
};
SavedGame readSave(const std::filesystem::path& folder, int place, const BigGameSettings& settings);
