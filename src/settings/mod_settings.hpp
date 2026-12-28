// What the player has chosen for his mods: which of them are on, their order, their options and their buttons. It is kept beside
// the settings and never in a mod, so that a new version of a mod keeps it. What belongs to a mod that isn't there now stays, too.
#pragma once

#include <array>
#include <map>
#include <span>
#include <string>
#include <vector>

#include "mods/mod.hpp"
#include "settings/controls.hpp"

struct ModButton {
    SDL_Scancode key = SDL_SCANCODE_UNKNOWN;
    PadInput pad;
    bool operator==(const ModButton&) const = default;
};

struct ModSettings {
    std::vector<std::string> order;  // IDs
    std::vector<std::string> off;
    std::map<std::string, std::string> options;  // by "my_mod:laps", as optionToText(). What isn't here is as the mod wants it
    std::array<std::map<std::string, ModButton>, MAX_SCREEN_PLAYERS> buttons;  // by "my_mod:horn"; the same

    bool isOn(const std::string& mod) const;
    void switchMod(const std::string& mod, bool is_on);
    bool operator==(const ModSettings&) const = default;
};

// The file beside the settings; for "x/settings.txt" it is "x/mod_settings.json". What is missing or makes no sense is left out.
std::string modSettingsPath(const std::string& settings_path);
ModSettings loadModSettings(const std::string& path);
bool saveModSettings(const std::string& path, const ModSettings& settings);

// All of them in the player's order, but always after what they need. Those that can't be used, as something they need is
// missing, come last.
std::vector<Mod> arrangeMods(std::vector<Mod> mods, const ModSettings& settings);
// Those that are on and can be used, in the order to load, with their options as the player has set them.
std::vector<Mod> chooseMods(std::vector<Mod> mods, const ModSettings& settings, std::vector<std::string>& problems);

void takeOptions(Mod& mod, const ModSettings& settings, bool only_personal);

// The player's buttons for an input: his own, or what the mod suggests. Only the first player gets a suggested key, as nobody
// shares one.
ModButton buttonOf(const ModSettings& settings, int player, const std::string& mod, const ModInput& input);
