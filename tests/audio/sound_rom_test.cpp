// All sounds and songs of the player's ROM, as numbers: sound_rom_test [ROM [folder]]. With a folder it writes some of them there
// as WAV files, to listen to. Those are the ROM's: never into git.
#include <algorithm>
#include <cmath>
#include <complex>
#include <fstream>
#include <map>
#include <numbers>
#include <random>
#include <set>
#include <string>
#include <vector>

#include "../assets/read_file.hpp"
#include "../check_test.hpp"
#include "assets/sound.hpp"
#include "audio/mixer.hpp"
#include "audio/sound_lists.hpp"
#include "debug/log.hpp"

namespace {

using Bytes = std::vector<std::uint8_t>;

bool isUsable(const SoundAssets& assets) {
    const auto are_usable = [](const ContentList<Sound>& list) {
        return std::ranges::all_of(list, [](const auto& entry) {
            const Sound& sound = entry.value;
            return sound.recording != nullptr && !sound.recording->samples.empty() && sound.recording->rate > 0 && std::isfinite(sound.seconds) && sound.seconds >= 0 &&
                   (!sound.recording->hasLoop() || sound.recording->loop_end <= sound.recording->samples.size());
        });
    };
    return are_usable(assets.sounds) && are_usable(assets.songs);
}

double strengthOf(const std::vector<std::int16_t>& samples) {
    double sum = 0;
    for (const std::int16_t sample : samples) {
        sum += double(sample) * sample;
    }
    return std::sqrt(sum / static_cast<double>(samples.size())) / 32768;
}

// How strong each of 512 equal steps up to half the rate is, on average.
std::vector<double> spectrumOf(const std::vector<std::int16_t>& samples) {
    constexpr std::size_t SIZE = 1024;
    std::vector<double> sums(SIZE / 2);
    for (std::size_t start = 0; start + SIZE <= samples.size(); start += std::max(SIZE, samples.size() / 64)) {
        std::vector<std::complex<double>> values(SIZE);
        for (std::size_t i = 0; i < SIZE; i++) {
            std::size_t swapped = 0;
            for (std::size_t bit = 1, other = SIZE / 2; bit < SIZE; bit *= 2, other /= 2) {
                swapped |= (i & bit) != 0 ? other : 0;
            }
            values[swapped] = samples[start + i] / 32768.0 * (0.5 - 0.5 * std::cos(2 * std::numbers::pi * static_cast<double>(i) / SIZE));
        }
        for (std::size_t half = 1; half < SIZE; half *= 2) {
            for (std::size_t first = 0; first < SIZE; first += 2 * half) {
                for (std::size_t i = 0; i < half; i++) {
                    const auto turned = values[first + half + i] * std::polar(1.0, -std::numbers::pi * static_cast<double>(i) / static_cast<double>(half));
                    values[first + half + i] = values[first + i] - turned;
                    values[first + i] += turned;
                }
            }
        }
        for (std::size_t i = 0; i < sums.size(); i++) {
            sums[i] += std::norm(values[i]);
        }
    }
    return sums;
}

void testContents(const SoundAssets& assets) {
    expect(assets.left_out == 0 && assets.sounds.size() == 312 && assets.songs.size() == 7 && isUsable(assets), "312 sounds and 7 songs, none left out");
    int missing = 0, names = 0;
    for (const AssetName& asset : assetNames()) {
        if (asset.kind == AssetKind::SOUND || asset.kind == AssetKind::SONG) {
            names++;
            missing += (asset.kind == AssetKind::SOUND ? assets.sounds : assets.songs).find(baseId(asset.kind, asset.number)) == nullptr;
        }
    }
    expect(names == 319 && missing == 0, "every one has its line in the list of names, and every line its sound");
    std::map<int, int> rates;
    int loops = 0, silent = 0;
    double seconds = 0, quietest = 1, loudest = 0, lopsided = 0;
    std::set<const Recording*> recordings;
    for (const auto& entry : assets.sounds) {
        const Recording& recording = *entry.value.recording;
        recordings.insert(&recording);
        rates[recording.rate]++;
        loops += recording.hasLoop();
        seconds += static_cast<double>(recording.samples.size()) / recording.rate;
        const double strength = strengthOf(recording.samples);
        quietest = std::min(quietest, strength);
        loudest = std::max(loudest, strength);
        silent += strength < 0.001;
        double middle = 0;
        for (const std::int16_t sample : recording.samples) {
            middle += sample;
        }
        lopsided = std::max(lopsided, std::abs(middle / static_cast<double>(recording.samples.size())) / 32768 / strength);
    }
    std::printf("      %d at 22050 Hz, %d at 44100 Hz, %d with a loop, %.0f seconds; strength from %.3f to %.3f, lopsided by %.2f of it\n", rates[22050], rates[44100], loops, seconds, quietest, loudest, lopsided);
    expect(rates[22050] == 282 && rates[44100] == 30 && loops == 52 && recordings.size() == 312, "their rates and loops");
    // Wrong decoding makes noise: loud, lopsided, and as strong high up as low down.
    expect(silent == 0 && lopsided < 0.5 && loudest < 0.6, "none is silent, and none is all noise");
    double minutes = 0;
    bool falls = true;
    for (const auto& entry : assets.songs) {
        minutes += entry.value.seconds / 60;
        const std::vector<double> spectrum = spectrumOf(entry.value.recording->samples);
        double low = 0, high = 0;
        const std::size_t quarter = spectrum.size() / 4;
        for (std::size_t i = 0; i < quarter; i++) {
            low += spectrum[i];
            high += spectrum[3 * quarter + i];
        }
        falls &= low > 20 * high;
    }
    std::printf("      %.1f minutes of music\n", minutes);
    expect(minutes > 10 && minutes < 13 && falls, "songs are music: far more low notes than high ones");
}

// At the place where a loop starts over, ours must not jump more than the recording itself does there.
void testLoops(const SoundAssets& assets) {
    int looped = 0, wrong = 0;
    for (const auto& entry : assets.sounds) {
        const Recording& recording = *entry.value.recording;
        if (!recording.hasLoop()) {
            continue;
        }
        looped++;
        // Three times round, and the same samples written out three times without a loop.
        auto flat = std::make_shared<Recording>();
        flat->rate = recording.rate;
        flat->samples.assign(recording.samples.begin(), recording.samples.begin() + recording.loop_end);
        for (int i = 0; i < 3; i++) {
            flat->samples.insert(flat->samples.end(), recording.samples.begin() + recording.loop_start, recording.samples.begin() + recording.loop_end);
        }
        Mixer a, b;
        a.play({entry.value.recording, 0}, {.pitch = -1.7f});
        b.play({flat, 0}, {.pitch = -1.7f});
        const int count = std::min(static_cast<int>(static_cast<double>(flat->samples.size()) * Mixer::RATE / recording.rate), 20 * Mixer::RATE);
        std::vector<float> from_a(static_cast<std::size_t>(count) * 2), from_b(from_a.size());
        a.render(from_a.data(), count);
        b.render(from_b.data(), count);
        float worst = 0;
        for (std::size_t i = 0; i < from_a.size(); i++) {
            worst = std::max(worst, std::abs(from_a[i] - from_b[i]));
        }
        if (worst > 1e-4f) {
            wrong++;
            std::printf("      %s: %.4f\n", entry.id.text().c_str(), worst);
        }
    }
    expect(looped == 52 && wrong == 0, "loops go round exactly as if they were written out");
}

void testDamage(const Bytes& rom) {
    constexpr std::size_t FIRST = 0x1305500, RECORDINGS = 0x1312CF0, EFFECTS = 0x1E06160, END = 0x1E08690;
    setLogLevel(static_cast<LogLevel>(LOG_LEVEL_ERROR + 1));
    std::mt19937 random(5);
    Bytes damaged = rom;
    int unusable = 0;
    long long left_out = 0;
    constexpr int TRIES = 60;
    for (int i = 0; i < TRIES; i++) {
        std::vector<std::size_t> places(1 + random() % 60);
        for (std::size_t& place : places) {
            place = random() % 2 == 0 ? FIRST + random() % (RECORDINGS - FIRST) : EFFECTS + random() % (END - EFFECTS);
            place = i % 6 == 0 ? FIRST + random() % 0x600 : place;
            damaged[place] = static_cast<std::uint8_t>(random() % 3 == 0 ? 0xFF : random());
        }
        const SoundAssets assets = convertSounds(damaged);
        left_out += assets.left_out;
        unusable += !isUsable(assets);
        Mixer mixer;
        std::vector<float> out(2 * 512);
        for (const auto& entry : assets.sounds) {
            mixer.play(entry.value);
        }
        for (int block = 0; block < 5; block++) {
            mixer.render(out.data(), 512);
        }
        for (const std::size_t place : places) {
            damaged[place] = rom[place];
        }
    }
    unusable += convertSounds(RomBytes(rom).first(0x1310000)).sounds.size() != 0;
    unusable += convertSounds({}).sounds.size() != 0;
    std::printf("      %d damaged ROMs, %lld sounds left out\n", TRIES, left_out);
    expect(unusable == 0 && left_out > 0, "damaged ROMs never crash it, and what comes out is usable");
    setLogLevel(LOG_LEVEL_DEBUG);
}

// --- To listen to ---

void writeWav(const std::filesystem::path& path, const std::vector<float>& samples, int channels) {
    std::ofstream file(path, std::ios::binary);
    const auto number = [&](std::uint32_t value, int bytes) {
        for (int i = 0; i < bytes; i++) {
            file.put(static_cast<char>(value >> (8 * i)));
        }
    };
    const auto size = static_cast<std::uint32_t>(samples.size() * 2);
    file << "RIFF";
    number(size + 36, 4);
    file << "WAVEfmt ";
    number(16, 4);
    number(1, 2);
    number(static_cast<std::uint32_t>(channels), 2);
    number(Mixer::RATE, 4);
    number(static_cast<std::uint32_t>(Mixer::RATE * channels * 2), 4);
    number(static_cast<std::uint32_t>(channels * 2), 2);
    number(16, 2);
    file << "data";
    number(size, 4);
    for (const float sample : samples) {
        number(static_cast<std::uint16_t>(static_cast<std::int16_t>(std::lround(std::clamp(sample, -1.0f, 1.0f) * 32767))), 2);
    }
}

void writeExamples(const SoundAssets& assets, const std::filesystem::path& folder) {
    std::filesystem::create_directories(folder);
    const auto sound = [&](SoundNumber number) -> const Sound& { return *assets.sounds.find(baseId(number)); };
    const auto render = [](Mixer& mixer, std::vector<float>& out, double seconds) {
        const std::size_t before = out.size();
        const int frames = static_cast<int>(seconds * Mixer::RATE);
        out.resize(before + static_cast<std::size_t>(frames) * mixer.channels());
        mixer.render(out.data() + before, frames);
    };
    for (int i = 1; i <= 7; i++) {
        const Sound& song = *assets.songs.find(baseId(AssetKind::SONG, i));
        Mixer mixer;
        std::vector<float> out;
        mixer.play(song, {.volume = 105});
        render(mixer, out, i <= 2 ? song.seconds + 0.5 : 20);
        writeWav(folder / ("song_" + std::to_string(i) + (i <= 2 ? "_whole.wav" : "_first_20_seconds.wav")), out, 2);
    }
    constexpr std::pair<SoundNumber, const char*> EFFECTS[] = {{SOUND_NOTICE, "notice"}, {SOUND_CRASH_1, "crash_1"}, {SOUND_COW_1, "cow"}, {SOUND_ENGINE_0_RUN, "engine_0"}, {SOUND_POLICE_BIKE_SIREN, "siren"}};
    for (const auto& [number, name] : EFFECTS) {
        Mixer mixer;
        std::vector<float> out;
        mixer.play(sound(number));
        render(mixer, out, sound(number).recording->hasLoop() ? 4 : 2);
        writeWav(folder / ("effect_" + std::string(name) + ".wav"), out, 2);
    }
    for (const bool varies : {false, true}) {
        Mixer mixer;
        std::vector<float> out;
        SoundPicker picker(3);
        for (int i = 0; i < 10; i++) {
            const PickedSound blow = picker.pick(SoundList::BLOW, varies), cry = picker.pick(cryList(Voice::SPORT_MALE, Cry::LIGHT), varies);
            mixer.play(sound(blow.number), {.pitch = blow.pitch});
            mixer.play(sound(cry.number), {.pitch = cry.pitch, .delay = 0.04});
            render(mixer, out, 0.7);
        }
        writeWav(folder / (varies ? "ten_blows_with_variety.wav" : "ten_blows_as_in_the_original.wav"), out, 2);
    }
    for (const auto& [setup, name] : {std::pair(SpeakerSetup::STEREO, "stereo"), std::pair(SpeakerSetup::HEADPHONES, "headphones_3d")}) {
        Mixer mixer;
        mixer.setSpeakers(setup);
        mixer.setListeners(std::vector<Listener>{{{0, 0, 0}, {0, 1, 0}}});
        std::vector<float> out;
        const SoundId siren = mixer.play(sound(SOUND_POLICE_BIKE_SIREN), {.place = Vec3f{0, 20, 0}});
        for (int i = 0; i < 12 * 60; i++) {
            const float angle = static_cast<float>(i) / 60 * std::numbers::pi_v<float> / 3;
            mixer.setPlace(siren, Vec3f{20 * std::sin(angle), 20 * std::cos(angle), 0});
            render(mixer, out, 1.0 / 60);
        }
        writeWav(folder / ("siren_twice_around_you_" + std::string(name) + ".wav"), out, 2);
    }
    std::printf("      written to %s\n", folder.string().c_str());
}

}  // namespace

int main(int argc, char** argv) {
    const Bytes file = readWholeFile(argc > 1 ? argv[1] : TEST_ROM);
    if (file.empty()) {
        std::printf("skipped: no ROM\n");
        return 0;
    }
    const std::optional<SoundAssets> assets = loadSounds(file);
    if (!assets) {
        std::printf("this isn't the right ROM\n");
        return 1;
    }
    testContents(*assets);
    testLoops(*assets);
    testDamage(file);
    if (argc > 2) {
        writeExamples(*assets, argv[2]);
    }
    return finishTest("sound_rom_test");
}
