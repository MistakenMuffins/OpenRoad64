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

#include <atomic>
#include <filesystem>
#include <functional>
#include <future>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <vector>

#include "assets/sound.hpp"
#include "audio/mixer.hpp"
#include "audio/music.hpp"
#include "audio/sound_lists.hpp"
#include "audio/sound_output.hpp"
#include "audio/sound_player.hpp"
#include "mods/mod.hpp"
#include "program/mod_sounds.hpp"
#include "program/own_music.hpp"
#include "race_sound/cue_sounds.hpp"
#include "settings/settings.hpp"

enum class SoundDevice { REAL, NONE };  // NONE: for tests; everything goes on, but nobody hears it

class GameSound : public SoundPlayer {
public:
    explicit GameSound(SoundDevice device);
    ~GameSound() override;
    GameSound(const GameSound&) = delete;
    GameSound& operator=(const GameSound&) = delete;

    // Reads the sounds out of this ROM, unless it has already. That is done in another thread.
    void load(const std::string& rom_path);
    bool isLoaded() const { return m_assets.has_value(); }
    void waitUntilLoaded();  // for tests

    // What these mods bring along can be played from now on, and takes the place of the original's. Nothing happens if they are the
    // same as before. Read in another thread: until that is done it is as before.
    void useMods(std::span<const Mod> mods, int load_number);
    int modsLoadNumber() const { return m_load_number; }  // GameUi's, or NOT_OF_UI
    static constexpr int NOT_OF_UI = -1;

    void update(const Settings& settings, Uint64 now_ns);

    // --- Sounds. NO_SOUND if there is none like that, or nothing has been loaded ---
    SoundId play(const TextId& sound, PlayOptions options = {});
    SoundId play(SoundNumber sound, const PlayOptions& options = {}) override;
    SoundId playNamed(const TextId& sound, const PlayOptions& options, std::uint32_t seed, bool is_for_all) override;
    const AddedSounds* added() const override { return &m_added; }
    // One of a list, picked as the player wants it: with variety, or as the original does it.
    SoundId play(SoundList list, PlayOptions options = {});
    void stopEffects(double delay = 0) override;
    bool isPlaying(SoundId id) const override { return m_mixer.isPlaying(id); }
    void stop(SoundId id) override { m_mixer.stop(id); }
    void setVolume(SoundId id, float volume) override { m_mixer.setVolume(id, volume); }
    void setPitch(SoundId id, float semitones) override { m_mixer.setPitch(id, semitones); }
    void setPlace(SoundId id, const std::optional<Vec3f>& place) override { m_mixer.setPlace(id, place); }
    CueSounds& ownCues() { return m_own_cues; }  // those of ui.lua: the same during a race and in the menus
    Mixer& mixer() { return m_mixer; }  // for what changes while it plays, and who listens

    // --- Music ---
    // Where the player is. The first time that this isn't OFF the music begins.
    void setMusicLevel(MusicLevel level);
    // Heard as if he were there, also where it is silent or hasn't begun: for whoever chooses its volume. Until it is called
    // with nothing; then all is as it would have been.
    void tryMusic(std::optional<MusicLevel> level) { m_tried = level; }
    void shuffleMusic();  // only once: as the original, when its main menu is opened for the first time
    void muteMusic() { RR_musicMute(m_music); }  // at once, until fadeInMusic()
    void fadeOutMusic() { RR_musicFadeOut(m_music); }
    void fadeInMusic() { RR_musicFadeIn(m_music); }
    // The player's own songs are in there. It is looked into in another thread: now, and whenever he comes back to the game.
    void useMusicFolder(const std::filesystem::path& folder);
    bool isLookingForSongs() const { return m_looking.valid(); }
    // One song over and over, such as for a mode or a menu. An empty name: all of them in turn, as always.
    void chooseSong(const TextId& song);
    void skipSong(int direction) { ::skipSong(m_music, m_mixer, direction); }  // 1 the next, -1 the one before
    void nextSong() { RR_musicNext(m_music, m_mixer); }
    std::string songTitle() const;  // for the player; empty: none
    MusicPlayer player() { return {[this] { return songTitle(); }, [this](int direction) { skipSong(direction); }}; }
    TextId song() const;  // that plays now; empty: none
    const Music& music() const { return m_music; }

    bool hasDevice() const { return m_output && m_output->isOpen(); }

    // For tests: is told of each of the ROM's sounds that is asked for.
    std::function<void(SoundNumber, const PlayOptions&)> on_play;
    // For tests: gets everything that would have been heard. Only without a device.
    std::vector<float>* recording = nullptr;

private:
    void takeLoaded();
    void readModSounds();
    void takeModSounds();
    void findWantedSong();
    std::vector<Song> songsToPlay() const;
    SongState readSong(const TextId& id, Sound& sound);
    void updateMusic(float seconds);
    void lookForSongs();
    void changeSongs();
    const OwnSong* findOwnSong(const TextId& id) const;

    Mixer m_mixer;
    Music m_music;
    SoundPicker m_picker;
    CueSounds m_own_cues;
    std::unique_ptr<SoundOutput> m_output;
    std::string m_rom_path;
    std::future<std::optional<SoundAssets>> m_loading;
    std::optional<SoundAssets> m_assets;
    // The mods' sounds. While some are read, others may be wanted already.
    std::vector<ModInfo> m_mods;
    int m_load_number = 0;
    std::shared_ptr<const ModSounds> m_mod_sounds = std::make_shared<ModSounds>();
    std::shared_ptr<const ModSounds> m_sounds_read_for;  // by m_reading_mods
    std::shared_ptr<const ModSounds> m_sounds_to_read;   // after that
    std::future<std::map<TextId, Sound>> m_reading_mods;
    std::map<TextId, Sound> m_added_sounds;
    AddedSounds m_added;
    struct SongToRead {
        TextId id;
        std::shared_ptr<const ModSounds> from;  // none: it is one of the player's
        std::shared_ptr<std::atomic<bool>> stop;
        std::future<std::optional<Sound>> sound;
    };
    std::optional<SongToRead> m_reading_song;
    // Of the player.
    std::filesystem::path m_music_folder;
    std::future<std::vector<OwnSong>> m_looking;
    std::vector<OwnSong> m_own_songs;
    std::set<TextId> m_broken_songs;  // of those: they aren't tried again
    SongChoice m_song_choice = SongChoice::GAME;
    bool m_was_in_front = false;
    TextId m_wanted_song;
    bool m_wants_music = false, m_wants_shuffle = false;
    std::optional<MusicLevel> m_tried;
    bool m_varies = true;
    Uint64 m_last_ns = 0;
};
