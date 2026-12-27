// The sounds of the pages after a race, by the names that sound.play() has for them in the menus' scripts.
#pragma once

#include <string>

#include "race_sound/sfx.hpp"

// False if there is none with that name.
bool playPageSound(RaceSfx& sfx, const std::string& name);
