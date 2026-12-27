// Everything that can be heard, from the program's start to its end: the ROM's sounds, the mixer, the music, the device, and
// what the player chose in the settings.
//
//     GameSound sound(SoundDevice::REAL);
//     sound.load(settings.rom_path);              // in the background; until then it is silent
//     sound.setMusicLevel(MusicLevel::MENU);
//     sound.update(settings, SDL_GetTicksNS());   // in every picture
//
//     sound.play(SOUND_NOTICE);
//     SoundId engine = sound.play(SOUND_CAR_ENGINE_1, {.volume = 100, .place = car.position});
//     sound.play(SoundList::BLOW, {.place = rider.position});   // one of several
//
// Nothing in here changes a race.
#pragma once

#include <SDL3/SDL.h>

#include <future>
#include <memory>
#include <optional>
#include <string>

#include "assets/sound.hpp"
#include "audio/mixer.hpp"
#include "audio/music.hpp"
#include "audio/sound_lists.hpp"
#include "audio/sound_output.hpp"
#include "settings/settings.hpp"

enum class SoundDevice { REAL, NONE };  // NONE: for tests; everything goes on, but nobody hears it

class GameSound {
public:
    explicit GameSound(SoundDevice device);
    ~GameSound();
    GameSound(const GameSound&) = delete;
    GameSound& operator=(const GameSound&) = delete;

    // Reads the sounds out of this ROM, unless it has already. That is done in another thread.
    void load(const std::string& rom_path);
    bool isLoaded() const { return m_assets.has_value(); }
    void waitUntilLoaded();  // for tests

    void update(const Settings& settings, Uint64 now_ns);

    // --- Sounds. NO_SOUND if there is none like that, or nothing has been loaded ---
    SoundId play(const TextId& sound, PlayOptions options = {});
    SoundId play(SoundNumber sound, const PlayOptions& options = {}) { return play(baseId(sound), options); }
    // One of a list, picked as the player wants it: with variety, or as the original does it.
    SoundId play(SoundList list, PlayOptions options = {});
    void stopEffects() { m_mixer.stopAll(SoundGroup::EFFECTS); }
    Mixer& mixer() { return m_mixer; }  // for what changes while it plays, and who listens

    // --- Music ---
    // Where the player is. The first time that this isn't OFF the music begins.
    void setMusicLevel(MusicLevel level);
    void shuffleMusic();  // only once: as the original, when its main menu is opened for the first time
    void muteMusic() { RR_musicMute(m_music); }  // at once, until fadeInMusic()
    void fadeOutMusic() { RR_musicFadeOut(m_music); }
    void fadeInMusic() { RR_musicFadeIn(m_music); }
    // One song over and over, such as for a mode or a menu. An empty name: all of them in turn, as always.
    void chooseSong(const TextId& song);
    const Music& music() const { return m_music; }

    bool hasDevice() const { return m_output && m_output->isOpen(); }

private:
    void takeLoaded();

    Mixer m_mixer;
    Music m_music;
    SoundPicker m_picker;
    std::unique_ptr<SoundOutput> m_output;
    std::string m_rom_path;
    std::future<std::optional<SoundAssets>> m_loading;
    std::optional<SoundAssets> m_assets;
    TextId m_wanted_song;
    bool m_wants_music = false, m_wants_shuffle = false;
    bool m_varies = true;
    Uint64 m_last_ns = 0;
};
