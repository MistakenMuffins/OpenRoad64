// What the game's characters say in our races: which of their lines fits what happens there.
#pragma once

#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "sound_library.hpp"

struct SpokenLine {
    std::string sound;  // in our mod: "sound_homer_d_air_hom_01"
    std::string name;   // in the game's list
    float seconds = 0;
};
// By what happens: "light", "hard" and "knocked_out" for blows, and what the script asks for.
using Speech = std::map<std::string, std::vector<SpokenLine>>;

// `character`: as his files are called. Empty if he never says a word.
Speech speechOf(const SoundLibrary& library, std::string_view character);
