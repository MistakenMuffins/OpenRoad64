// What mods keep on this PC for the next time the program starts: save.get and save.set. Each mod has one file, mod_<id>.json, and never
// says where it is. The scripts of a race and the mods' ui.lua share it, also if they run in different threads.
#pragma once

#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "core/json.hpp"

constexpr std::size_t MAX_MOD_SAVE = 256 * 1024;  // bytes of one mod's file, about
constexpr std::size_t MAX_SAVE_KEY = 100;         // bytes

// Where the files are. What was read or kept before is forgotten. Without a folder everything is only kept until the program ends.
void useModSaveFolder(const std::filesystem::path& folder);

std::optional<Json> savedValue(const std::string& mod, const std::string& key);
std::vector<std::string> savedKeys(const std::string& mod);  // in the order of the alphabet
// Nothing instead of a value takes it away. False if there is no more room for it: then the one before stays.
bool saveValue(const std::string& mod, const std::string& key, const std::optional<Json>& value);

// Writes what has changed, each file every few seconds at most. `now`: at once, as when a race or the program ends.
void writeModSaves(bool now);
