#include "game_sound.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <utility>
#include <vector>

#include "debug/log.hpp"

namespace {

static_assert(MUSIC_VOLUME_MAX == VOLUME_MAX);
constexpr float LONGEST_SECONDS = 0.1f;  // between two pictures, for the music's volume

std::optional<SoundAssets> readSounds(const std::string& rom_path) {
    std::size_t size = 0;
    auto* const loaded = static_cast<std::uint8_t*>(SDL_LoadFile(rom_path.c_str(), &size));
    if (loaded == nullptr) {
        LOG_ERROR("sound", "the ROM can't be read");
        return std::nullopt;
    }
    std::vector<std::uint8_t> rom(loaded, loaded + size);
    SDL_free(loaded);
    return loadSounds(std::move(rom));
}

}  // namespace

GameSound::GameSound(SoundDevice device)
    : m_picker(static_cast<std::uint32_t>(SDL_GetPerformanceCounter())), m_output(device == SoundDevice::REAL ? std::make_unique<SoundOutput>(m_mixer) : nullptr) {
    RR_musicInit(m_music, {});
}

GameSound::~GameSound() = default;

void GameSound::load(const std::string& rom_path) {
    if (rom_path == m_rom_path || m_loading.valid()) {
        return;
    }
    m_rom_path = rom_path;
    m_loading = std::async(std::launch::async, readSounds, rom_path);
}

void GameSound::waitUntilLoaded() {
    if (m_loading.valid()) {
        m_loading.wait();
        takeLoaded();
    }
}

void GameSound::takeLoaded() {
    std::optional<SoundAssets> loaded = m_loading.get();
    if (!loaded) {
        return;
    }
    m_mixer.stopAll(SoundGroup::EFFECTS);
    m_mixer.stopAll(SoundGroup::MUSIC);
    m_assets = std::move(loaded);
    const int muted = m_music.muted;
    RR_musicInit(m_music, originalSongs(*m_assets));
    m_music.muted = muted;
    chooseSong(m_wanted_song);
}

void GameSound::update(const Settings& settings, Uint64 now_ns) {
    if (m_loading.valid() && m_loading.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        takeLoaded();
    }
    const float seconds = m_last_ns == 0 ? 0 : std::min(static_cast<float>(now_ns - m_last_ns) / 1e9f, LONGEST_SECONDS);
    m_varies = settings.vary_sounds;
    const bool is_heard = settings.background_sound || SDL_GetKeyboardFocus() != nullptr;
    // The same curve as everywhere else: half of it sounds about half as loud.
    const float volume = is_heard ? static_cast<float>(settings.volume) / VOLUME_MAX : 0;
    m_mixer.setLoudness(volume * volume);

    m_music.race_volume = settings.music_volume_race;
    m_music.menu_volume = settings.music_volume_menu;
    updateMusic(seconds);

    if (m_output) {
        m_output->update({settings.speakers, static_cast<SpeakerSetup>(settings.speaker_setup)}, now_ns);
    } else if (m_last_ns != 0) {
        const int frames = static_cast<int>(std::min<Uint64>(now_ns - m_last_ns, SDL_NS_PER_SECOND) * Mixer::RATE / SDL_NS_PER_SECOND);
        if (recording != nullptr) {
            const std::size_t before = recording->size();
            recording->resize(before + static_cast<std::size_t>(frames) * m_mixer.channels());
            m_mixer.render(recording->data() + before, frames);
        } else {
            m_mixer.skip(frames);
        }
    }
    m_last_ns = now_ns;
}

void GameSound::updateMusic(float seconds) {
    if ((m_wants_music || m_tried) && m_assets) {
        RR_musicPlay(m_music);
    }
    const SoundId song = m_music.handle;
    const MusicLevel level = m_music.level;
    const int muted = m_music.muted;
    if (m_tried) {
        m_music.level = *m_tried;
        m_music.muted = 0;
    }
    RR_musicUpdate(m_music, m_mixer, seconds);
    m_music.level = level;
    m_music.muted = muted;
    if (m_music.handle != song) {
        LOG_INFO("sound", "the music plays {}", currentSong(m_music)->id.text());
    }
    if (m_music.is_playing && !m_wants_music && !m_tried && m_music.volume == 0) {
        // It was only tried, and has faded out. The game's own menus still begin with the first song.
        RR_musicStop(m_music, m_mixer);
        m_music.current = m_music.songs.empty() ? 0 : m_music.songs.size() - 1;
    }
    if (m_wants_shuffle && m_music.is_playing) {  // after the first song has begun, as in the original: that is always the same
        RR_musicShuffleOnce(m_music, [this](int count) { return RR_randI(m_picker.random(), count); });
    }
}

SoundId GameSound::play(const TextId& sound, PlayOptions options) {
    const Sound* const found = m_assets ? m_assets->sounds.find(sound) : nullptr;
    return found != nullptr ? m_mixer.play(*found, options) : NO_SOUND;
}

SoundId GameSound::play(SoundNumber sound, const PlayOptions& options) {
    if (on_play) {
        on_play(sound, options);
    }
    return play(baseId(sound), options);
}

void GameSound::stopEffects(double delay) {
    delay > 0 ? m_mixer.stopAllLater(SoundGroup::EFFECTS, delay) : m_mixer.stopAll(SoundGroup::EFFECTS);
}

SoundId GameSound::play(SoundList list, PlayOptions options) {
    const PickedSound picked = m_picker.pick(list, m_varies);
    options.pitch += picked.pitch;
    return play(picked.number, options);
}

void GameSound::setMusicLevel(MusicLevel level) {
    m_music.level = level;
    m_wants_music |= level != MusicLevel::OFF;
}

void GameSound::shuffleMusic() { m_wants_shuffle = true; }

void GameSound::chooseSong(const TextId& song) {
    m_wanted_song = song;
    const Sound* const found = m_assets && !song.empty() ? m_assets->songs.find(song) : nullptr;
    ::chooseSong(m_music, m_mixer, found != nullptr ? std::optional(Song{song, *found}) : std::nullopt);
}
