// The mods in the mods folder that the editors can write into.
#pragma once

#include <filesystem>
#include <string>
#include <vector>

struct ModFolder {
    std::string id;
    std::filesystem::path folder;
    bool is_new = false;  // there is no such folder yet
};
// All gameplay mods that are folders, and as the last one a new mod with a free name: `new_name`, or that with a number.
std::vector<ModFolder> writableMods(const std::filesystem::path& mods, const std::string& new_name);
// Makes the folder of a new one, with its mod.json. False if that can't be done; the log says why.
bool makeMod(const ModFolder& mod);

bool hasPackedMods(const std::filesystem::path& mods);  // that are one file

std::string readModFile(const std::filesystem::path& path);  // empty if it can't be read
bool writeModFile(const std::filesystem::path& path, const std::string& text);
