#include "music.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>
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

namespace {

// The wanted one, or the one with that number.
void leaveOut(Music& music, std::size_t number) {
    if (music.wanted) {
        music.wanted.reset();
        return;
    }
    music.songs.erase(music.songs.begin() + static_cast<std::ptrdiff_t>(number));
    if (music.current > number || (music.current > 0 && music.current >= music.songs.size())) {
        music.current--;
    }
}

}  // namespace

void RR_musicUpdate(Music& music, Mixer& mixer, float seconds) {
    if (!music.is_playing || (music.songs.empty() && !music.wanted)) {
        return;
    }
    if (!mixer.isPlaying(music.handle)) {
        const std::size_t next = music.wanted ? music.current : (music.current + 1) % music.songs.size();
        const Song& song = music.wanted ? *music.wanted : music.songs[next];
        Sound sound = song.sound;
        const SongState state = sound.recording != nullptr ? SongState::READY : music.read ? music.read(song.id, sound) : SongState::BROKEN;
        if (state == SongState::BROKEN) {
            leaveOut(music, next);
        }
        if (state != SongState::READY) {
            return;
        }
        music.current = next;
        if (music.wanted) {
            music.wanted->sound = sound;  // it begins again at once when it is over
        }
        music.handle = mixer.play(sound, {.volume = std::trunc(music.volume * FULL_VOLUME), .importance = IMPORTANCE_MUSIC, .group = SoundGroup::MUSIC});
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

void skipSong(Music& music, Mixer& mixer, int direction) {
    if (music.wanted || music.songs.empty()) {
        return;
    }
    const auto count = static_cast<std::ptrdiff_t>(music.songs.size());
    // The one after the current one comes next, and it may still be read.
    const std::ptrdiff_t shown = static_cast<std::ptrdiff_t>(music.current) + (mixer.isPlaying(music.handle) ? 0 : 1);
    music.current = static_cast<std::size_t>(((shown + direction - 1) % count + count) % count);
    RR_musicNext(music, mixer);
}

void chooseSong(Music& music, Mixer& mixer, std::optional<Song> song) {
    const TextId now = music.wanted ? music.wanted->id : TextId();
    if (now != (song ? song->id : TextId())) {
        music.wanted = std::move(song);
        RR_musicNext(music, mixer);
    }
}

void changeSongs(Music& music, Mixer& mixer, std::vector<Song> songs, const PickNumber& pick) {
    const TextId current = music.current < music.songs.size() ? music.songs[music.current].id : TextId();
    std::vector<Song> ordered;
    for (const Song& before : music.songs) {
        const auto found = std::ranges::find(songs, before.id, &Song::id);
        if (found != songs.end()) {
            ordered.push_back(std::move(*found));
            songs.erase(found);
        }
    }
    const bool has_new = !songs.empty();
    ordered.insert(ordered.end(), std::make_move_iterator(songs.begin()), std::make_move_iterator(songs.end()));
    music.songs = std::move(ordered);
    const auto found = std::ranges::find(music.songs, current, &Song::id);
    if (!music.is_playing) {
        music.current = music.songs.empty() ? 0 : music.songs.size() - 1;  // the first one still comes first
    } else if (found != music.songs.end()) {
        music.current = static_cast<std::size_t>(found - music.songs.begin());
    } else {
        music.current = music.songs.empty() ? 0 : music.songs.size() - 1;
        if (!music.wanted) {
            RR_musicNext(music, mixer);
        }
    }
    if (has_new && music.is_shuffled) {
        RR_musicShuffle(music, pick);
    }
}

const Song* currentSong(const Music& music) {
    return music.wanted ? &*music.wanted : music.current < music.songs.size() ? &music.songs[music.current] : nullptr;
}
