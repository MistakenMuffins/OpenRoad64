// What a mod may consist of. The same rules hold for a folder on this PC and for a mod sent by
// another player.
#pragma once

#include <string>
#include <string_view>

// "main.lua", "lang/en.json": small letters, digits, '_' and '-', with '/' between folders. Nothing
// that means something else to some system, such as "..", "c:" or "con.txt".
bool isSafeModPath(std::string_view path);

// Empty if a mod may have this file, else why not. Only data and script text, never programs.
std::string findFileProblem(std::string_view path, std::string_view contents);

// UTF-8 without control characters, except line ends and tabs.
bool isPlainText(std::string_view text);
