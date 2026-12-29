#pragma once
#include <string>

enum class RomStatus {
    MISSING,     // no file there, or it can't be read
    NOT_THE_GAME,  // some other file, or another version of the game
    READY,
};

// Checks that the file is Road Rash 64, USA v1.0. Accepts all three byte orders
// N64 ROM files come in (.z64, .v64, .n64). `path` is UTF-8.
RomStatus checkRom(const std::string& path);

// The path of the game's ROM in this folder, whatever its name is, or "" if there is none. Not in the folders inside it.
// `folder` ends in a slash.
std::string findRomIn(const std::string& folder);
