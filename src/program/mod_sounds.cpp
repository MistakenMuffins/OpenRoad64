#include "mod_sounds.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cstdint>
#include <memory>
#include <string_view>
#include <utility>

#include "assets/asset_names.hpp"
#include "audio/vorbis.hpp"
#include "debug/log.hpp"

namespace {

constexpr double LONGEST_SOUND = 5 * 60, LONGEST_SONG = 30 * 60;  // seconds
constexpr int LOWEST_RATE = 4000, HIGHEST_RATE = 200'000;         // samples a second
constexpr std::size_t MAX_BYTES = 512 * 1024 * 1024;              // of all sounds together, without the songs

bool isSoundFile(std::string_view path) { return path.ends_with(".ogg") || path.ends_with(".wav"); }

std::string_view nameOf(const TextId& id) { return std::string_view(id.text()).substr(id.mod().size() + 1); }

// As the mixer has everything: 16 bits, the original's rate, one or two channels, each on its own.
std::optional<Sound> convert(const SDL_AudioSpec& from, const std::uint8_t* data, std::size_t size, double most_seconds, std::string& problem) {
    const std::size_t frame = SDL_AUDIO_FRAMESIZE(from);
    if (from.channels < 1 || from.channels > 8 || from.freq < LOWEST_RATE || from.freq > HIGHEST_RATE) {
        problem = "it needs 1 to 8 channels, and 4000 to 200000 samples a second";
        return std::nullopt;
    }
    if (static_cast<double>(size / frame) > most_seconds * from.freq || size > INT32_MAX) {
        problem = "it lasts too long";
        return std::nullopt;
    }
    const SDL_AudioSpec to = {SDL_AUDIO_S16, std::min(from.channels, 2), SOUND_RATE};
    std::uint8_t* made = nullptr;
    int made_size = 0;
    if (!SDL_ConvertAudioSamples(&from, data, static_cast<int>(size / frame * frame), &to, &made, &made_size)) {
        problem = SDL_GetError();
        return std::nullopt;
    }
    const auto* const samples = reinterpret_cast<const std::int16_t*>(made);
    const std::size_t channels = static_cast<std::size_t>(to.channels), count = static_cast<std::size_t>(made_size) / 2 / channels;
    auto recording = std::make_shared<Recording>();
    recording->rate = SOUND_RATE;
    recording->samples.resize(count);
    recording->right.resize(channels == 2 ? count : 0);
    for (std::size_t i = 0; i < count; i++) {
        recording->samples[i] = samples[i * channels];
        if (channels == 2) {
            recording->right[i] = samples[i * 2 + 1];
        }
    }
    SDL_free(made);
    if (recording->samples.empty()) {
        problem = "there is nothing in it";
        return std::nullopt;
    }
    return Sound{std::move(recording)};
}

}  // namespace

std::optional<Sound> soundOf(const DecodedSound& decoded, double most_seconds, std::string& problem) {
    return convert({SDL_AUDIO_S16, decoded.channels, decoded.rate}, reinterpret_cast<const std::uint8_t*>(decoded.samples.data()), decoded.samples.size() * 2, most_seconds, problem);
}

std::optional<Sound> readSoundFile(const std::string& path, const std::string& bytes, double most_seconds, std::string& problem, const std::atomic<bool>* stop) {
    if (path.ends_with(".ogg")) {
        const std::optional<DecodedSound> decoded = readVorbis(bytes, most_seconds, problem, stop);
        if (!decoded) {
            return std::nullopt;
        }
        if (decoded->channels > 2) {  // SDL has them in another order
            problem = "an .ogg file needs one channel or two";
            return std::nullopt;
        }
        return soundOf(*decoded, most_seconds, problem);
    }
    SDL_AudioSpec spec;
    std::uint8_t* data = nullptr;
    Uint32 size = 0;
    if (!SDL_LoadWAV_IO(SDL_IOFromConstMem(bytes.data(), bytes.size()), true, &spec, &data, &size)) {
        problem = SDL_GetError();
        return std::nullopt;
    }
    std::optional<Sound> sound = convert(spec, data, size, most_seconds, problem);
    SDL_free(data);
    return sound;
}

ModSounds::ModSounds(std::span<const Mod> mods) {
    const auto take = [&](const TextId& id, const TextId& file) {
        // By its ending, as there may be others with the same name, such as its licence.
        const auto mod = std::ranges::find(mods, file.mod(), [](const Mod& each) { return std::string_view(each.info.id); });
        for (const char* const ending : {".ogg", ".wav"}) {
            const auto found = mod != mods.end() ? mod->files.find(assetPath(file) + ending) : std::map<std::string, std::string>::const_iterator();
            if (mod != mods.end() && found != mod->files.end()) {
                const std::string path = mod->info.id + "/" + found->first;
                m_files.try_emplace(path, found->second);
                (nameOf(file).starts_with("song_") ? m_songs : m_sounds)[id] = path;
                return;
            }
        }
        LOG_ERROR("mods", "there is no .ogg or .wav file for {}", file.text());
    };
    for (const Mod& mod : mods) {
        for (const auto& [path, bytes] : mod.files) {
            const std::size_t slash = path.find('/');
            const std::optional<TextId> id = isSoundFile(path) && slash != std::string::npos ? TextId::parse(mod.info.id + ":" + path.substr(slash + 1, path.rfind('.') - slash - 1)) : std::nullopt;
            if (id && (path.starts_with("sounds/sound_") || path.starts_with("songs/song_"))) {
                take(*id, *id);
            }
        }
    }
    for (const Mod& mod : mods) {  // the last one wins
        for (const auto& [original, own] : mod.replaces) {
            const std::optional<TextId> from = TextId::parse(original), to = TextId::parse(own);
            if (from && to && (nameOf(*from).starts_with("sound_") || nameOf(*from).starts_with("song_"))) {
                take(*from, *to);
            }
        }
        for (const auto& [group, members] : mod.sound_groups) {
            for (const SoundMember& member : members) {
                const std::optional<TextId> id = TextId::parse(group), sound = TextId::parse(member.sound);
                if (id && sound) {
                    m_added.add(*id, *sound, member.weight);
                    if (mod.info.kind == ModKind::GAMEPLAY) {
                        m_added_for_all.add(*id, *sound, member.weight);
                    }
                }
            }
        }
        for (const std::string& song : mod.songs) {
            if (const std::optional<TextId> id = TextId::parse(song); id && m_songs.contains(*id) && std::ranges::find(m_added_songs, *id) == m_added_songs.end()) {
                m_added_songs.push_back(*id);
            }
        }
    }
}

std::map<TextId, Sound> ModSounds::readSounds() const {
    std::map<std::string, Sound> read;  // by path; without a recording: it can't be used
    std::map<TextId, Sound> sounds;
    std::size_t bytes = 0;
    for (const auto& [id, path] : m_sounds) {
        const auto [file, is_new] = read.try_emplace(path);
        if (is_new && !m_is_given_up) {
            std::string problem;
            std::optional<Sound> sound = readSoundFile(path, m_files.at(path), LONGEST_SOUND, problem, &m_is_given_up);
            const std::size_t size = sound ? (sound->recording->samples.size() + sound->recording->right.size()) * 2 : 0;
            if (sound && size > MAX_BYTES - bytes) {
                LOG_ERROR("mods", "{}: the mods' sounds are too large together; it and all after it are left out", path);
                break;
            }
            if (sound) {
                bytes += size;
                file->second = std::move(*sound);
            } else if (!m_is_given_up) {
                LOG_ERROR("mods", "{}: {}", path, problem);
            }
        }
        if (file->second.recording != nullptr) {
            sounds.emplace(id, file->second);
        }
    }
    return sounds;
}

std::optional<Sound> ModSounds::readSong(const TextId& id) const {
    const auto found = m_songs.find(id);
    if (found == m_songs.end() || m_is_given_up) {
        return std::nullopt;
    }
    std::string problem;
    std::optional<Sound> song = readSoundFile(found->second, m_files.at(found->second), LONGEST_SONG, problem, &m_is_given_up);
    if (!song && !m_is_given_up) {
        LOG_ERROR("mods", "{}: {}", found->second, problem);
    }
    return song;
}

bool ModSounds::hasSameSong(const ModSounds& other, const TextId& id) const {
    const auto own = m_songs.find(id), others = other.m_songs.find(id);
    if (own == m_songs.end() || others == other.m_songs.end()) {
        return own == m_songs.end() && others == other.m_songs.end();
    }
    return m_files.at(own->second) == other.m_files.at(others->second);
}
