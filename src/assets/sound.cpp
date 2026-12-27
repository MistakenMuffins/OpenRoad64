#include "sound.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <format>
#include <map>
#include <string_view>
#include <utility>

#include "debug/log.hpp"

namespace {

// Four files behind each other: the list of recordings, the recordings themselves, the effects, the songs.
constexpr std::int64_t RECORDING_LIST = 0x1305500;
constexpr std::int64_t RECORDINGS = 0x1312CF0;
constexpr std::int64_t EFFECTS = 0x1E06160;
constexpr std::int64_t SONGS = 0x1E08380;
constexpr std::int64_t SONGS_END = 0x1E08690;
constexpr std::int64_t SONG_SIZE = 0x70;
constexpr int SONG_COUNT = 7;

constexpr int NOTES_PER_OCTAVE = 12;
constexpr int PLAYED_NOTE = 48;        // the only note there is, in effects and songs
// The original's player goes on 60 times a second, by so many ticks: 1.6 and 0.8, cut off to 256ths.
constexpr int STEPS_IN_SECOND = 60;
constexpr double EFFECT_TICKS = 409.0 / 256;
constexpr double SONG_TICKS = 204.0 / 256;
constexpr int ENDLESS = 0x7FFF;        // so many ticks
constexpr int MAX_COUNT = 10'000;      // of anything; more means damaged data

// --- Recordings ---

// Packed in groups of 16 samples: a byte that says how, then 4 bits for each. A sample is guessed from the two before it, and
// the 4 bits say by how much that is wrong.
constexpr std::size_t GROUP_BYTES = 9;
constexpr std::size_t GROUP_SAMPLES = 16;
constexpr std::size_t HALF = GROUP_SAMPLES / 2;
constexpr int WEIGHT_BITS = 11;  // 2048 is a weight of 1

// How the next 8 samples follow from the last two, and from each other.
struct Guess {
    std::array<int, HALF> from_older, from_last;
};

class Unpacker {
public:
    // `book` is the list of the recording's guesses.
    explicit Unpacker(RomReader book) {
        const std::uint32_t looks_back = book.u32();
        const std::uint32_t count = book.u32();
        if (looks_back != 2 || count == 0 || count > 16) {
            throw DamagedData(std::format("a recording with {} guesses from {} samples", count, looks_back));
        }
        m_guesses.resize(count);
        for (Guess& guess : m_guesses) {
            std::ranges::generate(guess.from_older, [&] { return book.s16(); });
            std::ranges::generate(guess.from_last, [&] { return book.s16(); });
        }
    }

    std::vector<std::int16_t> unpack(RomBytes packed) {
        std::vector<std::int16_t> samples(packed.size() / GROUP_BYTES * GROUP_SAMPLES);
        std::int16_t* out = samples.data();
        for (std::size_t group = 0; group + GROUP_BYTES <= packed.size(); group += GROUP_BYTES) {
            const int shift = packed[group] >> 4;
            const std::size_t number = packed[group] & 0xF;
            if (number >= m_guesses.size()) {
                throw DamagedData(std::format("a recording uses its guess {} of {}", number, m_guesses.size()));
            }
            std::array<int, GROUP_SAMPLES> errors;
            for (std::size_t i = 0; i < GROUP_SAMPLES; i++) {
                const std::uint8_t both = packed[group + 1 + i / 2];
                const int four_bits = i % 2 == 0 ? both >> 4 : both & 0xF;
                errors[i] = (four_bits >= 8 ? four_bits - 16 : four_bits) * (1 << shift);
            }
            unpackHalf(m_guesses[number], errors.data(), out);
            unpackHalf(m_guesses[number], errors.data() + HALF, out + HALF);
            out += GROUP_SAMPLES;
        }
        return samples;
    }

private:
    void unpackHalf(const Guess& guess, const int* errors, std::int16_t* out) {
        for (std::size_t i = 0; i < HALF; i++) {
            std::int64_t sum = std::int64_t(guess.from_older[i]) * m_older + std::int64_t(guess.from_last[i]) * m_last + (std::int64_t(errors[i]) << WEIGHT_BITS);
            for (std::size_t before = 0; before < i; before++) {
                sum += std::int64_t(guess.from_last[i - 1 - before]) * errors[before];
            }
            out[i] = static_cast<std::int16_t>(std::clamp<std::int64_t>(sum >> WEIGHT_BITS, -32768, 32767));
        }
        m_older = out[HALF - 2];
        m_last = out[HALF - 1];
    }

    std::vector<Guess> m_guesses;
    int m_older = 0, m_last = 0;
};

class RecordingList {
public:
    explicit RecordingList(RomBytes rom)
        : m_list(romPart(rom, RECORDING_LIST, RECORDINGS - RECORDING_LIST)), m_recordings(romPart(rom, RECORDINGS, EFFECTS - RECORDINGS)) {
        RomReader header(m_list);
        if (header.text(16) != "N64 PtrTablesV2") {
            throw DamagedData("it doesn't start as it should");
        }
        header.skip(16);
        m_count = header.u32();
        m_base_notes = header.u32();
        header.skip(4);  // a list of finer notes, which are all 0
        m_entries = header.u32();
        if (m_count > MAX_COUNT) {
            throw DamagedData(std::format("{} recordings", m_count));
        }
    }

    // Songs are among the effects, too; both then have the same recording.
    std::shared_ptr<const Recording> read(int number) {
        std::shared_ptr<const Recording>& known = m_known[number];
        if (known == nullptr) {
            known = std::make_shared<const Recording>(unpack(number));
        }
        return known;
    }

private:
    Recording unpack(int number) const {
        if (number < 0 || std::uint32_t(number) >= m_count) {
            throw DamagedData(std::format("there is no recording {}", number));
        }
        RomReader entry(m_list, RomReader(m_list, m_entries + std::int64_t(number) * 4).u32());
        const std::uint32_t start = entry.u32();
        const std::uint32_t size = entry.u32();
        entry.skip(4);
        const std::uint32_t loop = entry.u32();
        const std::uint32_t book = entry.u32();

        Recording recording;
        const int base_note = RomReader(m_list, std::int64_t(m_base_notes) + number).s8();
        recording.rate = static_cast<int>(std::lround(SOUND_RATE * std::exp2(static_cast<double>(base_note) / NOTES_PER_OCTAVE)));
        recording.samples = Unpacker(RomReader(m_list, book)).unpack(romPart(m_recordings, start, size));
        if (recording.samples.empty() || recording.rate <= 0) {
            throw DamagedData("a recording without anything in it");
        }
        if (loop != 0) {
            // Behind these comes what the N64's sound chip has to remember to go on at the start. We have all samples anyway.
            RomReader reader(m_list, loop);
            recording.loop_start = reader.u32();
            recording.loop_end = reader.u32();
            if (recording.loop_start >= recording.loop_end || recording.loop_end > recording.samples.size()) {
                throw DamagedData(std::format("a loop from {} to {} in {} samples", recording.loop_start, recording.loop_end, recording.samples.size()));
            }
        }
        return recording;
    }

    RomBytes m_list, m_recordings;
    std::uint32_t m_count = 0, m_base_notes = 0, m_entries = 0;
    std::map<int, std::shared_ptr<const Recording>> m_known;
};

// --- Effects and songs ---

void expectBytes(RomReader& reader, std::initializer_list<int> expected) {
    for (const int byte : expected) {
        if (const int found = reader.u8(); found != byte) {
            throw DamagedData(std::format("{:#04x} instead of {:#04x}", found, byte));
        }
    }
}

// One byte below 0x80, or two.
int readNumber(RomReader& reader) {
    const int first = reader.u8();
    return first < 0x80 ? first : (first & 0x7F) << 8 | reader.u8();
}

double secondsOf(int ticks, double ticks_in_step) { return ticks == ENDLESS ? 0 : std::floor(ticks / ticks_in_step) / STEPS_IN_SECOND; }

// Each effect is one recording, played as one note. The rest is the same in all of them and changes nothing: full volume, the
// middle, no attack and no release.
Sound readEffect(RomBytes effects, RecordingList& recordings, int number) {
    constexpr std::int64_t LIST = 0x18;
    constexpr std::int64_t ENTRY_SIZE = 8;  // where it is, and its importance, which is always 100
    RomReader reader(effects, RomReader(effects, LIST + number * ENTRY_SIZE).u32());
    expectBytes(reader, {0x81});
    const int recording = readNumber(reader);
    expectBytes(reader, {0x84, 0x01, 0x7F, 0x01, 0x7F, 0x01, 0x7F, 0x10, 0x9C, 0x7F, 0xA6, 0x7F, PLAYED_NOTE});
    const int ticks = readNumber(reader);
    expectBytes(reader, {0x80});
    return {recordings.read(recording), secondsOf(ticks, EFFECT_TICKS)};
}

// Of a song there is one long recording too, and no notes in it but that one.
Sound readSong(RomBytes songs, RecordingList& recordings, int number) {
    constexpr std::int64_t RECORDING = 0x44;  // where its number stands
    constexpr std::int64_t NOTES = 0x56;
    const RomBytes song = romPart(songs, (number - 1) * SONG_SIZE, SONG_SIZE);
    const int recording = RomReader(song, RECORDING).u16();
    RomReader reader(song, NOTES);
    expectBytes(reader, {0x81, 0x00, 0x82, 0x00, 0x87, 0x01, 0x90, 0x00, 0xA2, 0x00, PLAYED_NOTE, 0x7F});
    const int ticks = readNumber(reader);
    expectBytes(reader, {0x80});
    return {recordings.read(recording), secondsOf(ticks, SONG_TICKS)};
}

template <typename Function>
void attempt(SoundAssets& assets, std::string_view what, Function read) {
    try {
        read();
    } catch (const DamagedData& error) {
        assets.left_out++;
        LOG_ERROR("assets", "{} in the ROM is damaged and left out: {}", what, error.what());
    }
}

}  // namespace

SoundAssets convertSounds(RomBytes rom) {
    SoundAssets assets;
    attempt(assets, "the list of sounds", [&] {
        RecordingList recordings(rom);
        const RomBytes effects = romPart(rom, EFFECTS, SONGS - EFFECTS);
        const std::uint32_t count = RomReader(effects).u32();
        if (count > MAX_COUNT) {
            throw DamagedData(std::format("{} sounds", count));
        }
        const auto add = [&](auto& list, const TextId& id, auto read) {
            attempt(assets, id.text(), [&] { list.add(id, read()); });
        };
        for (int number = 0; number < static_cast<int>(count); number++) {
            add(assets.sounds, baseId(AssetKind::SOUND, number), [&] { return readEffect(effects, recordings, number); });
        }
        const RomBytes songs = romPart(rom, SONGS, SONGS_END - SONGS);
        for (int number = 1; number <= SONG_COUNT; number++) {
            add(assets.songs, baseId(AssetKind::SONG, number), [&] { return readSong(songs, recordings, number); });
        }
    });
    return assets;
}

std::optional<SoundAssets> loadSounds(std::vector<std::uint8_t> rom_file) {
    using Clock = std::chrono::steady_clock;
    const Clock::time_point start = Clock::now();
    const std::optional<Rom> rom = Rom::check(std::move(rom_file));
    if (!rom) {
        LOG_ERROR("assets", "no sounds: this isn't the ROM of Road Rash 64 (USA)");
        return std::nullopt;
    }
    SoundAssets assets = convertSounds(rom->bytes());
    LOG_INFO("assets", "{} sounds and {} songs from the ROM in {} ms", assets.sounds.size(), assets.songs.size(),
             std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start).count());
    return assets;
}
