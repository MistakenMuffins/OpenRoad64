// A mod: a folder with mod.json and its files, or the same in one file, my_mod.or64mod. The base game's own bikes, tracks and rules are a
// mod too, "base", so other mods can do everything it can.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "mods/mod_description.hpp"

constexpr const char* PACKED_MOD_ENDING = ".or64mod";
constexpr std::size_t MAX_SENT_MOD_BYTES = 32 * 1024 * 1024;  // only for what we take from another PC

enum class ModKind : std::uint8_t {
    GAMEPLAY,  // changes the race: every player needs the same one
    VISUAL,    // only changes what this player sees and hears
};

using ModHash = std::array<std::uint8_t, 32>;  // SHA-256 of the packed mod

struct ModInfo {
    std::string id;  // a safe name, see isSafeName()
    std::uint32_t version = 0;
    ModKind kind = ModKind::GAMEPLAY;
    std::uint32_t size = 0;  // of the packed mod, in bytes
    ModHash hash{};
    bool operator==(const ModInfo&) const = default;
};

struct SoundMember {
    std::string sound;
    float weight = 1;  // how often it comes; each of the original's has 1
    bool operator==(const SoundMember&) const = default;
};

struct Mod {
    ModInfo info;
    std::string name;
    // "shared": false in the mod.json: it stays on this PC. It isn't used online, can't be packed into one file, and isn't in
    // replays, which take the player's own one instead.
    bool is_shared = true;
    std::vector<std::string> needs;            // IDs of mods that must be loaded before it
    std::vector<std::string> works_with;       // the same, but only if they are there
    std::vector<ModOption> options;
    std::vector<ModInput> inputs;
    // Models and animations of the game that look like its own ones: "base:model_car_taxi" -> "my_mod:model_taxi". Of several
    // mods the last one wins. Only looks: what one crashes into stays as it is.
    std::map<std::string, std::string> replaces;
    // What it adds to groups of sounds, of which one is picked by chance: "base:crash_sounds" -> { "my_mod:sound_crunch", 1 }.
    std::map<std::string, std::vector<SoundMember>> sound_groups;
    std::vector<std::string> songs;            // that play in turn with the game's own
    std::map<std::string, std::string> files;  // "main.lua", "lang/en.json" -> what is in them
    // What the player has set, as optionToText(), by the option's ID; online the host for what changes the race. It isn't part of
    // the packed mod. What isn't here, or makes no sense, is as the mod wants it.
    std::map<std::string, std::string> chosen;
    // Only for mods read from this PC's mods folder:
    std::string place;       // the folder's or the file's name there
    bool is_packed = false;  // it is one file
};

OptionValue valueOf(const Mod& mod, const ModOption& option);
// It only changes what this player sees, so each has his own value. Of a visual mod that is every option.
inline bool isPersonal(const Mod& mod, const ModOption& option) { return option.is_personal || mod.info.kind == ModKind::VISUAL; }

// Every mod in the folder: its own folders, and the files that end in .or64mod. Broken ones are left out, with an entry in
// `problems`. If a folder and a file are the same mod, it is the folder.
std::vector<Mod> readMods(const std::filesystem::path& folder, std::vector<std::string>& problems);

// The whole mod in one file, to give to others. False if it can't be written; the log says why.
bool writePackedMod(const std::filesystem::path& file, const Mod& mod);

// Puts them in the order to load: "base" before all, then always what a mod needs or works with before it, else as in `wanted`,
// a list of IDs, and those that aren't in it at the end by ID. A mod that lacks something it needs is left out, with a problem.
std::vector<Mod> orderMods(std::vector<Mod> mods, std::vector<std::string>& problems, std::span<const std::string> wanted = {});

// Those of the race with the player's own visual ones between them, which are where they are in `own`, his list.
std::vector<Mod> withOwnVisuals(std::span<const Mod> race, std::span<const Mod> own);
std::vector<std::string> idsOf(std::span<const Mod> mods);

// The whole mod as one text, to hash and to send. The same mod gives the same text on every PC.
std::string packMod(const Mod& mod);
// Null unless it is a complete, safe mod. Never trust what is in it before this.
std::optional<Mod> unpackMod(std::string_view packed);

// Saves a mod that came from another PC, so it needn't be sent again. The file is named after the
// hash that we work out ourselves, never after anything received.
bool saveSentMod(const std::filesystem::path& folder, const Mod& mod);
std::optional<Mod> findSentMod(const std::filesystem::path& folder, const ModHash& hash);
