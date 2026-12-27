#include "music.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace {

constexpr float VOLUME_A_SECOND = 0.75f;  // that is how fast it glides
constexpr float FULL_VOLUME = 105;        // for the mixer

}  // namespace

std::vector<Song> originalSongs(const SoundAssets& assets) {
    std::vector<Song> songs;
    for (const SongNumber number : {SONG_1, SONG_2, SONG_4, SONG_3, SONG_5, SONG_6, SONG_7}) {
        const TextId id = baseId(number);
        if (const Sound* const sound = assets.songs.find(id)) {
            songs.push_back({id, *sound});
        }
    }
    return songs;
}

void RR_musicInit(Music& music, std::vector<Song> songs) {
    music = {.songs = std::move(songs), .levels = {0.7f, 1, 1, 0}, .level = music.level, .race_volume = music.race_volume, .menu_volume = music.menu_volume};
    music.current = music.songs.empty() ? 0 : music.songs.size() - 1;
}

void RR_musicPlay(Music& music) {
    if (!music.is_playing) {
        music.volume = 0;
        music.is_playing = true;
        music.target = 1;
    }
}

void RR_musicStop(Music& music, Mixer& mixer) {
    mixer.stop(music.handle);
    music.is_playing = false;
}

void RR_musicShuffle(Music& music, const PickNumber& pick) {
    const int count = static_cast<int>(music.songs.size());
    if (count == 0) {
        return;
    }
    // The one that plays stays the current one.
    std::size_t current = music.current;
    for (std::size_t i = 0; i < music.songs.size(); i++) {
        const auto other = static_cast<std::size_t>(pick(count));
        std::swap(music.songs[i], music.songs[other]);
        current = current == i ? other : current == other ? i : current;
    }
    music.current = current;
}

void RR_musicShuffleOnce(Music& music, const PickNumber& pick) {
    if (!music.is_shuffled && !music.songs.empty()) {
        RR_musicShuffle(music, pick);
        music.is_shuffled = true;
    }
}

void RR_musicNext(Music& music, Mixer& mixer) { mixer.stop(music.handle); }

void RR_musicFadeOut(Music& music) {
    music.target = 0;
    music.muted++;
}

void RR_musicMute(Music& music) {
    music.target = 0;
    music.volume = 0;
    music.muted++;
}

void RR_musicFadeIn(Music& music) {
    RR_musicSetTarget(music);
    music.muted = 0;
}

void RR_musicUnmute(Music& music) {
    RR_musicSetTarget(music);
    music.muted = 0;
    music.volume = music.target;
}

// The original looks the level up in a list of all the places in its game; ours is told.
void RR_musicSetTarget(Music& music) { music.target = music.levels[static_cast<std::size_t>(music.level)]; }

void RR_musicUpdate(Music& music, Mixer& mixer, float seconds) {
    if (!music.is_playing || (music.songs.empty() && !music.wanted)) {
        return;
    }
    if (!mixer.isPlaying(music.handle)) {
        if (!music.wanted) {
            music.current = (music.current + 1) % music.songs.size();
        }
        music.handle = mixer.play(currentSong(music)->sound, {.volume = std::trunc(music.volume * FULL_VOLUME), .importance = IMPORTANCE_MUSIC, .group = SoundGroup::MUSIC});
    }
    const auto levelOf = [&music](MusicLevel level) -> float& { return music.levels[static_cast<std::size_t>(level)]; };
    levelOf(MusicLevel::RACE) = static_cast<float>(music.race_volume) / 10.0f;
    levelOf(MusicLevel::MENU) = levelOf(MusicLevel::INTRO) = static_cast<float>(music.menu_volume) / 10.0f;
    const Music::Known now = {music.level, music.race_volume, music.menu_volume, music.muted};
    if (music.known != now) {
        RR_musicSetTarget(music);
        music.known = now;
    }
    if (music.muted != 0) {
        music.target = 0;
    }
    if (music.volume < music.target) {
        music.volume = std::min(music.volume + seconds * VOLUME_A_SECOND, music.target);
    } else if (music.target < music.volume) {
        music.volume = std::max(music.volume - seconds * VOLUME_A_SECOND, music.target);
    }
    mixer.setVolume(music.handle, music.volume * FULL_VOLUME);
}

void chooseSong(Music& music, Mixer& mixer, std::optional<Song> song) {
    const TextId now = music.wanted ? music.wanted->id : TextId();
    if (now != (song ? song->id : TextId())) {
        music.wanted = std::move(song);
        RR_musicNext(music, mixer);
    }
}

const Song* currentSong(const Music& music) {
    return music.wanted ? &*music.wanted : music.current < music.songs.size() ? &music.songs[music.current] : nullptr;
}
