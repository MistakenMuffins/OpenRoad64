// The sounds and songs of the player's ROM as plain recordings. How they lie in the ROM is in docs/sound.md.
//
//     const Sound* moo = assets.sounds.find(baseId(SOUND_COW_1));
//
// They aren't part of the Assets: music already plays in the menus, before a race has loaded those, and goes on after they
// are gone. Mods add theirs to the same lists.
#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

#include "asset_names.hpp"
#include "core/text_id.hpp"
#include "rom_data.hpp"

constexpr int SOUND_RATE = 44100;  // samples a second: of what the original sends to the speakers
constexpr int SOUND_FRAME = 736;   // so many of them it makes at a time, 60 times a second

struct Recording {
    std::vector<std::int16_t> samples;  // one channel, or the left one
    std::vector<std::int16_t> right;    // of a mod's stereo recording as many again; else none
    int rate = 0;                       // so many of them in a second, at the pitch that it has without any change
    // From `loop_end` it goes on at `loop_start`, for ever. No loop: both are 0.
    std::uint32_t loop_start = 0;
    std::uint32_t loop_end = 0;

    bool hasLoop() const { return loop_end > loop_start; }
};

struct Sound {
    std::shared_ptr<const Recording> recording;  // stays as long as somebody plays it
    // The original stops each sound after this time, even if its recording goes on because it plays more slowly. 0: never.
    double seconds = 0;
};

struct SoundAssets {
    ContentList<Sound> sounds;  // by SOUND_
    ContentList<Sound> songs;   // by SONG_
    int left_out = 0;  // damaged ones; the log says which
};

// Checks the ROM and reads all of them, which takes a moment. Nothing if it isn't Road Rash 64.
std::optional<SoundAssets> loadSounds(std::vector<std::uint8_t> rom_file);

// Only the reading. Never fails: what is damaged is left out.
SoundAssets convertSounds(RomBytes rom);
