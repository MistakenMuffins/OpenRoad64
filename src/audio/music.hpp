// The music player, from the decomp's src/audio/music.c: one song after the other, shuffled once, with a volume that glides
// to what the place in the game wants. It plays through the mixer, as one voice.
//
// What our program adds: which songs there are is a list that anybody can change (a mod, a menu, a race), and one song can be
// asked for.
#pragma once

#include <array>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "audio/mixer.hpp"
#include "core/text_id.hpp"

constexpr int MUSIC_VOLUME_MAX = 10;
constexpr int MUSIC_VOLUME_RACE = 7;   // what the original starts with
constexpr int MUSIC_VOLUME_MENU = 10;

// Where the player is: each has its own volume.
enum class MusicLevel { RACE, MENU, INTRO, OFF };
constexpr int MUSIC_LEVEL_COUNT = 4;

struct Song {
    TextId id;
    Sound sound;  // without a recording: a mod's, which Music::read gives when it is about to play
};
enum class SongState { READY, NOT_YET, BROKEN };

// Gives a number from 0 to count - 1. Never the race's own: music must not change who wins.
using PickNumber = std::function<int(int count)>;

struct Music {
    std::vector<Song> songs;    // in the order in which they play
    std::size_t current = 0;
    std::optional<Song> wanted = {}; // plays over and over instead of them
    SoundId handle = NO_SOUND;
    bool is_playing = false;
    int muted = 0;              // how often; one RR_musicFadeIn() ends all of it
    bool is_shuffled = false;
    float volume = 0;           // 0 to 1, on its way to `target`
    float target = 0;
    std::array<float, MUSIC_LEVEL_COUNT> levels = {};
    MusicLevel level = MusicLevel::OFF;
    // For a song without a recording. Is asked again in each picture until it is READY; a BROKEN one is left out from then on.
    std::function<SongState(const TextId& id, Sound& sound)> read = {};
    int race_volume = MUSIC_VOLUME_RACE;  // the player's two settings, 0 to MUSIC_VOLUME_MAX
    int menu_volume = MUSIC_VOLUME_MENU;

    // What `target` was last worked out for.
    struct Known {
        MusicLevel level = MusicLevel::OFF;
        int race_volume = -1, menu_volume = -1, muted = -1;
        bool operator==(const Known&) const = default;
    };
    Known known = {};
};

// What a menu needs of whoever plays the music.
struct MusicPlayer {
    std::function<std::string()> title;  // of the song that plays; empty: none
    std::function<void(int direction)> skip;
};

// The game's songs in the order that they have before they are shuffled. The last one counts as the current one, so that the
// first comes first. Doesn't play yet.
void RR_musicInit(Music& music, std::vector<Song> songs);
std::vector<Song> originalSongs(const SoundAssets& assets);

void RR_musicPlay(Music& music);  // fades in; nothing happens if it plays already
void RR_musicStop(Music& music, Mixer& mixer);
void RR_musicShuffle(Music& music, const PickNumber& pick);
void RR_musicShuffleOnce(Music& music, const PickNumber& pick);
void RR_musicNext(Music& music, Mixer& mixer);

void RR_musicFadeOut(Music& music);  // silent until RR_musicFadeIn(), however often it was called
void RR_musicMute(Music& music);     // the same at once
void RR_musicFadeIn(Music& music);
void RR_musicUnmute(Music& music);   // at once
void RR_musicSetTarget(Music& music);

// Once in each picture: starts the next song when one is over, and moves the volume.
void RR_musicUpdate(Music& music, Mixer& mixer, float seconds);

// The next one in the list, or with -1 the one before. Nothing happens while one was asked for with chooseSong().
void skipSong(Music& music, Mixer& mixer, int direction);
// This one over and over, from its beginning. Nothing: back to the list.
void chooseSong(Music& music, Mixer& mixer, std::optional<Song> song);
const Song* currentSong(const Music& music);
// Others from now on. Those that stay keep their order, and the one that plays goes on if it is one of them; the new ones come at the
// end, or if they have been shuffled already, anywhere.
void changeSongs(Music& music, Mixer& mixer, std::vector<Song> songs, const PickNumber& pick);
