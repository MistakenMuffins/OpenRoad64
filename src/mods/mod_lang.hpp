// The words that mods bring along, in their lang/<code>.json.
#pragma once

#include <string>
#include <vector>

#include "mods/mod.hpp"

// Gives them to addLangFile() in the order of the mods, so a later mod can change an earlier one's
// words. Call it on the main thread, like everything in lang.hpp. A broken file is left out, with a
// problem.
void addModLanguages(const std::vector<Mod>& mods, std::vector<std::string>& problems);

// Whether this is the thread that called addModLanguages(). Only there can a script use langText().
bool isLanguageThread();
