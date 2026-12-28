// The sounds and songs that mods bring along: which ones there are, and reading them.
//
//     const ModSounds wanted(mods);                      // only copies the files, so the mods can go
//     std::map<TextId, Sound> sounds = wanted.readSounds();   // takes its time: in another thread
//     std::optional<Sound> song = wanted.readSong(id);        // the same, once it is about to play: they are long
#pragma once

#include <map>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "assets/sound.hpp"
#include "audio/sound_lists.hpp"
#include "core/text_id.hpp"
#include "mods/mod.hpp"

// .ogg or .wav, with one or two channels at the end. Nothing if it can't be used: then `problem` says why.
std::optional<Sound> readSoundFile(const std::string& path, const std::string& bytes, double most_seconds, std::string& problem);

class ModSounds {
public:
    ModSounds() = default;
    explicit ModSounds(std::span<const Mod> mods);

    // By the name that they are asked for with: "my_mod:sound_horn", and "base:sound_cow_1" for one that takes the cow's place.
    std::map<TextId, Sound> readSounds() const;
    bool hasSong(const TextId& id) const { return m_songs.contains(id); }
    std::optional<Sound> readSong(const TextId& id) const;
    const std::vector<TextId>& addedSongs() const { return m_added_songs; }  // that play in turn with the game's
    const AddedSounds& added() const { return m_added; }

private:
    struct File {
        std::string path;  // with the mod's name, for the log
        std::string bytes;
    };
    std::map<TextId, File> m_sounds, m_songs;
    std::vector<TextId> m_added_songs;
    AddedSounds m_added;
};
