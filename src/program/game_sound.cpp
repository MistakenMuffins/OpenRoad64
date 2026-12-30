#include "game_sound.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <iterator>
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
    : m_picker(static_cast<std::uint32_t>(SDL_GetPerformanceCounter())), m_own_cues(*this, false), m_output(device == SoundDevice::REAL ? std::make_unique<SoundOutput>(m_mixer) : nullptr) {
    m_picker.useAdded(&m_added);
    RR_musicInit(m_music, {});
    m_music.read = [this](const TextId& id, Sound& sound) { return readSong(id, sound); };
}

GameSound::~GameSound() {
    // Else it would wait until all of them are read.
    if (m_reading_song) {
        *m_reading_song->stop = true;
    }
    for (const auto& sounds : {m_sounds_read_for, m_mod_sounds, m_reading_song ? m_reading_song->from : nullptr}) {
        if (sounds != nullptr) {
            sounds->giveUp();
        }
    }
}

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
    while (m_reading_mods.valid()) {
        m_reading_mods.wait();
        takeModSounds();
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
    RR_musicInit(m_music, songsToPlay());
    m_music.muted = muted;
    m_music.read = [this](const TextId& id, Sound& sound) { return readSong(id, sound); };
    findWantedSong();
}

// --- Of mods ---

void GameSound::useMods(std::span<const Mod> mods, int load_number) {
    m_load_number = load_number;
    std::vector<ModInfo> infos;
    std::ranges::transform(mods, std::back_inserter(infos), &Mod::info);
    if (infos == m_mods) {
        return;
    }
    m_mods = std::move(infos);
    m_sounds_to_read = std::make_shared<ModSounds>(mods);
    if (!m_reading_mods.valid()) {
        readModSounds();
    } else if (m_sounds_read_for != nullptr) {
        m_sounds_read_for->giveUp();
    }
}

void GameSound::readModSounds() {
    m_sounds_read_for = std::exchange(m_sounds_to_read, nullptr);
    m_reading_mods = std::async(std::launch::async, [sounds = m_sounds_read_for] { return sounds->readSounds(); });
}

void GameSound::takeModSounds() {
    std::map<TextId, Sound> sounds = m_reading_mods.get();
    if (m_sounds_to_read != nullptr) {
        readModSounds();  // these aren't wanted any more
        return;
    }
    m_added_sounds = std::move(sounds);
    const std::shared_ptr<const ModSounds> before = std::exchange(m_mod_sounds, std::exchange(m_sounds_read_for, nullptr));
    before->giveUp();
    m_added = m_mod_sounds->added();
    if (!before->hasSameSong(*m_mod_sounds, m_wanted_song)) {
        ::chooseSong(m_music, m_mixer, std::nullopt);  // the wanted one is another one now, even if its name is the same
    }
    if (m_assets) {
        changeSongs();
        findWantedSong();
    }
}

// --- Of the player ---

void GameSound::useMusicFolder(const std::filesystem::path& folder) {
    m_music_folder = folder;
    lookForSongs();
}

void GameSound::lookForSongs() {
    if (!m_music_folder.empty() && !m_looking.valid()) {
        m_looking = std::async(std::launch::async, songsIn, m_music_folder);
    }
}

const OwnSong* GameSound::findOwnSong(const TextId& id) const {
    const auto found = std::ranges::find(m_own_songs, id, &OwnSong::id);
    return found != m_own_songs.end() ? &*found : nullptr;
}

void GameSound::changeSongs() { ::changeSongs(m_music, m_mixer, songsToPlay(), [this](int count) { return RR_randI(m_picker.random(), count); }); }

std::vector<Song> GameSound::songsToPlay() const {
    std::vector<Song> own;
    if (m_song_choice != SongChoice::GAME) {
        for (const OwnSong& song : m_own_songs) {
            if (!m_broken_songs.contains(song.id)) {
                own.push_back({song.id, {}});
            }
        }
    }
    if (m_song_choice == SongChoice::OWN && !own.empty()) {
        return own;
    }
    std::vector<Song> songs = originalSongs(*m_assets);
    for (Song& song : songs) {
        if (m_mod_sounds->hasSong(song.id)) {
            song.sound = {};
        }
    }
    std::ranges::transform(m_mod_sounds->addedSongs(), std::back_inserter(songs), [](const TextId& id) { return Song{id, {}}; });
    songs.insert(songs.end(), std::make_move_iterator(own.begin()), std::make_move_iterator(own.end()));
    return songs;
}

SongState GameSound::readSong(const TextId& id, Sound& sound) {
    const OwnSong* const own = findOwnSong(id);
    const std::shared_ptr<const ModSounds> wanted_from = own != nullptr ? nullptr : m_mod_sounds;
    if (m_reading_song && (m_reading_song->id != id || m_reading_song->from != wanted_from)) {
        *m_reading_song->stop = true;
        // Another one is wanted by now. Waiting for the old one would stop the picture.
        if (m_reading_song->sound.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
            return SongState::NOT_YET;
        }
        m_reading_song.reset();
    }
    if (!m_reading_song) {
        const auto stop = std::make_shared<std::atomic<bool>>(false);
        const auto read = [from = wanted_from, id, stop, song = own != nullptr ? *own : OwnSong()] {
            if (from != nullptr) {
                return from->readSong(id);
            }
            std::string problem;
            std::optional<Sound> sound = readOwnSong(song, problem, stop.get());
            if (!sound && !*stop) {
                LOG_WARNING("sound", "a song in the music folder ({}) can't be played: {}", id.text(), problem);
            }
            return sound;
        };
        m_reading_song = {id, wanted_from, stop, std::async(std::launch::async, read)};
    }
    if (m_reading_song->sound.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
        return SongState::NOT_YET;
    }
    std::optional<Sound> read = m_reading_song->sound.get();
    m_reading_song.reset();
    if (!read) {
        if (own != nullptr) {
            m_broken_songs.insert(id);
        }
        return SongState::BROKEN;
    }
    sound = std::move(*read);
    return SongState::READY;
}

void GameSound::update(const Settings& settings, Uint64 now_ns) {
    if (m_loading.valid() && m_loading.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        takeLoaded();
    }
    if (m_reading_mods.valid() && m_reading_mods.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        takeModSounds();
    }
    const bool is_in_front = SDL_GetKeyboardFocus() != nullptr;
    if (is_in_front && !std::exchange(m_was_in_front, is_in_front)) {
        lookForSongs();
    }
    m_was_in_front = is_in_front;
    bool has_other_songs = std::exchange(m_song_choice, static_cast<SongChoice>(settings.songs)) != static_cast<SongChoice>(settings.songs);
    if (m_looking.valid() && m_looking.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        std::vector<OwnSong> found = m_looking.get();
        if (!std::ranges::equal(found, m_own_songs, {}, &OwnSong::id, &OwnSong::id)) {
            LOG_INFO("sound", "{} songs in the music folder", found.size());
            m_own_songs = std::move(found);
            m_broken_songs.clear();
            has_other_songs = true;
        }
    }
    // Without any left all of the player's were broken: then the game's play.
    if (m_assets && (has_other_songs || m_music.songs.empty())) {
        changeSongs();
    }
    const float seconds = m_last_ns == 0 ? 0 : std::min(static_cast<float>(now_ns - m_last_ns) / 1e9f, LONGEST_SECONDS);
    m_varies = settings.vary_sounds;
    const bool is_heard = settings.background_sound || is_in_front;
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
    const Sound* const original = m_assets ? m_assets->sounds.find(sound) : nullptr;
    const auto added = m_added_sounds.find(sound);
    if (added == m_added_sounds.end()) {
        return original != nullptr ? m_mixer.play(*original, options) : NO_SOUND;
    }
    // What takes the place of a sound that goes on, such as an engine, goes on too.
    options.repeats = options.repeats || (original != nullptr && original->recording->hasLoop() && options.loops);
    return m_mixer.play(added->second, options);
}

SoundId GameSound::playNamed(const TextId& sound, const PlayOptions& options, std::uint32_t seed, bool is_for_all) {
    // What everybody hears is picked from what everybody has.
    const AddedSounds& added = is_for_all ? m_mod_sounds->addedForAll() : m_added;
    const std::optional<SoundList> list = findSoundGroup(sound);
    if (!list && !added.groups.contains(sound)) {
        return play(sound, options);
    }
    constexpr std::uint32_t FAR_APART = 2654435761u;  // else numbers next to each other would often pick the same one
    SoundPicker picker(seed * FAR_APART);
    picker.useAdded(&added);
    const std::optional<SoundNumber> picked = list ? picker.pick(*list, false).number : picker.pick(sound);
    const TextId* const own = picked ? added.find(*picked) : nullptr;
    return own != nullptr ? play(*own, options) : picked ? play(*picked, options) : NO_SOUND;
}

SoundId GameSound::play(SoundNumber sound, const PlayOptions& options) {
    if (on_play) {
        on_play(sound, options);
    }
    const TextId* const added = m_added.find(sound);
    return play(added != nullptr ? *added : baseId(sound), options);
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
    if (song != m_wanted_song) {
        m_wanted_song = song;
        findWantedSong();
    }
}

void GameSound::findWantedSong() {
    const Sound* const original = m_assets ? m_assets->songs.find(m_wanted_song) : nullptr;
    std::optional<Song> song;
    if (m_mod_sounds->hasSong(m_wanted_song)) {
        song = {m_wanted_song, {}};
    } else if (original != nullptr) {
        song = {m_wanted_song, *original};
    }
    ::chooseSong(m_music, m_mixer, std::move(song));
}

TextId GameSound::song() const {
    const Song* const song = m_mixer.isPlaying(m_music.handle) ? currentSong(m_music) : nullptr;
    return song != nullptr ? song->id : TextId();
}

std::string GameSound::songTitle() const {
    const TextId now = song();
    if (now.empty()) {
        return "";
    }
    if (const OwnSong* const own = findOwnSong(now)) {
        return own->title;
    }
    // "base:song_some_name"
    std::string title = now.text().substr(now.mod().size() + 1);
    title = title.starts_with("song_") ? title.substr(5) : title;
    std::ranges::replace(title, '_', ' ');
    title[0] = title[0] >= 'a' && title[0] <= 'z' ? static_cast<char>(title[0] - 'a' + 'A') : title[0];
    return title;
}
