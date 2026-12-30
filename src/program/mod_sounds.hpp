// The sounds and songs that mods bring along: which ones there are, and reading them.
//
//     const ModSounds wanted(mods);                      // only copies the files, so the mods can go
//     std::map<TextId, Sound> sounds = wanted.readSounds();   // takes its time: in another thread
//     std::optional<Sound> song = wanted.readSong(id);        // the same, once it is about to play: they are long
#pragma once

#include <atomic>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "assets/sound.hpp"
#include "audio/sound_lists.hpp"
#include "audio/vorbis.hpp"
#include "core/text_id.hpp"
#include "mods/mod.hpp"

// .ogg or .wav, with one or two channels at the end. Nothing if it can't be used: then `problem` says why.
std::optional<Sound> readSoundFile(const std::string& path, const std::string& bytes, double most_seconds, std::string& problem, const std::atomic<bool>* stop = nullptr);

// The same for what has been decoded already.
std::optional<Sound> soundOf(const DecodedSound& decoded, double most_seconds, std::string& problem);

class ModSounds {
public:
    ModSounds() = default;
    explicit ModSounds(std::span<const Mod> mods);

    // By the name that they are asked for with: "my_mod:sound_horn", and "base:sound_cow_1" for one that takes the cow's place.
    std::map<TextId, Sound> readSounds() const;
    bool hasSong(const TextId& id) const { return m_songs.contains(id); }
    std::optional<Sound> readSong(const TextId& id) const;
    const std::vector<TextId>& addedSongs() const { return m_added_songs; }  // that play in turn with the game's
    // What they add to groups, and only what those mods do that everybody in a race has.
    const AddedSounds& added() const { return m_added; }
    const AddedSounds& addedForAll() const { return m_added_for_all; }
    // Whether that song is the same in both, or in neither.
    bool hasSameSong(const ModSounds& other, const TextId& id) const;
    // Whoever reads in another thread ends soon, and gets less.
    void giveUp() const { m_is_given_up = true; }

private:
    std::map<std::string, std::string> m_files;  // each once, however many names it is played by. The path has the mod's name
    std::map<TextId, std::string> m_sounds, m_songs;  // the path of each
    std::vector<TextId> m_added_songs;
    AddedSounds m_added, m_added_for_all;
    mutable std::atomic<bool> m_is_given_up = false;
};
