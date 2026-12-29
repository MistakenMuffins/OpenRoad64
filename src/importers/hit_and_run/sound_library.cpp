#include "sound_library.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <span>
#include <string_view>

#include "importers/importer.hpp"

namespace {

using Bytes = std::vector<std::uint8_t>;

constexpr std::string_view LIBRARY_MARK = "RADCORE CEMENT LIBRARY", SONG_MARK = "RSD4RADP", SPEECH_MARK = "RSD4GADP";

std::uint32_t bigU32(const Bytes& bytes, std::size_t at) {
    return std::uint32_t{bytes.at(at)} << 24 | std::uint32_t{bytes.at(at + 1)} << 16 | std::uint32_t{bytes.at(at + 2)} << 8 | bytes.at(at + 3);
}
std::int16_t littleS16(const Bytes& bytes, std::size_t at) { return static_cast<std::int16_t>(bytes.at(at + 1) << 8 | bytes.at(at)); }
std::uint32_t littleU32(const Bytes& bytes, std::size_t at) {
    return std::uint32_t{bytes.at(at + 3)} << 24 | std::uint32_t{bytes.at(at + 2)} << 16 | std::uint32_t{bytes.at(at + 1)} << 8 | bytes.at(at);
}
bool beginsWith(const Bytes& bytes, std::string_view mark) {
    return bytes.size() >= mark.size() && std::ranges::equal(mark, std::span(bytes).first(mark.size()), {}, [](char c) { return static_cast<std::uint8_t>(c); });
}

// --- Songs: 4 bits for each sample say how far it is from the one before ---

constexpr std::array<int, 89> STEP_SIZES = {7,    8,    9,    10,   11,   12,   13,   14,   16,   17,   19,   21,   23,   25,    28,    31,    34,    37,    41,    45,    50,    55,    60,
                                            66,   73,   80,   88,   97,   107,  118,  130,  143,  157,  173,  190,  209,  230,   253,   279,   307,   337,   371,   408,   449,   494,   544,
                                            598,  658,  724,  796,  876,  963,  1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066,  2272,  2499,  2749,  3024,  3327,  3660,  4026,  4428,  4871,
                                            5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767};
constexpr std::array<int, 8> STEP_CHANGES = {-1, -1, -1, -1, 2, 4, 6, 8};

struct Decoder {
    int step = 0;  // a place in STEP_SIZES
    int sample = 0;

    int next(int bits) {
        const int size = STEP_SIZES[static_cast<std::size_t>(step)];
        const int change = (size >> 3) + ((bits & 1) != 0 ? size >> 2 : 0) + ((bits & 2) != 0 ? size >> 1 : 0) + ((bits & 4) != 0 ? size : 0);
        sample = std::clamp((bits & 8) != 0 ? sample - change : sample + change, -32768, 32767);
        step = std::clamp(step + STEP_CHANGES[static_cast<std::size_t>(bits & 7)], 0, static_cast<int>(STEP_SIZES.size()) - 1);
        return sample;
    }
};

void addNumber(std::string& out, std::uint32_t number, int bytes) {
    for (int i = 0; i < bytes; i++) {
        out.push_back(static_cast<char>(number >> (8 * i) & 0xFF));
    }
}

// Blocks of 32 samples. Each begins with where every channel stands; behind that the channels take turns byte by byte.
std::string decode(std::span<const std::uint8_t> packed, std::size_t channels) {
    constexpr std::size_t HEAD = 4, PACKED = 16;
    const std::size_t block = (HEAD + PACKED) * channels;
    std::string samples;
    samples.reserve(packed.size() / block * PACKED * 2 * channels * 2);
    for (std::size_t at = 0; at + block <= packed.size(); at += block) {
        std::array<Decoder, 2> decoders;
        for (std::size_t channel = 0; channel < channels; channel++) {
            const std::uint8_t* const head = &packed[at + HEAD * channel];
            decoders[channel] = {std::min<int>(head[0] | head[1] << 8, static_cast<int>(STEP_SIZES.size()) - 1), static_cast<std::int16_t>(head[2] | head[3] << 8)};
        }
        for (std::size_t i = 0; i < PACKED * 2; i++) {
            for (std::size_t channel = 0; channel < channels; channel++) {
                const std::uint8_t both = packed[at + HEAD * channels + i / 2 * channels + channel];
                addNumber(samples, static_cast<std::uint32_t>(decoders[channel].next(i % 2 == 0 ? both & 15 : both >> 4)), 2);
            }
        }
    }
    return samples;
}

// --- Speech: the console's own packing. Each sample is guessed from the two before, and 4 bits say how far off that is ---

constexpr std::size_t GUESS_COUNT = 8;
using Guesses = std::array<std::array<int, 2>, GUESS_COUNT>;  // how much each of the two before counts, the last one first

// Blocks of 14 samples: a byte that says how to guess and how large the 4 bits are, then 7 bytes.
std::string decodeSpeech(std::span<const std::uint8_t> packed, const Guesses& guesses) {
    constexpr std::size_t BLOCK = 8;
    std::string samples;
    samples.reserve(packed.size() / BLOCK * 14 * 2);
    int last = 0, before = 0;
    for (std::size_t at = 0; at + BLOCK <= packed.size(); at += BLOCK) {
        const auto& [of_last, of_before] = guesses[packed[at] >> 4 & 7];
        const int size = 1 << (packed[at] & 15);
        for (std::size_t i = 0; i < (BLOCK - 1) * 2; i++) {
            const std::uint8_t both = packed[at + 1 + i / 2];
            const int bits = i % 2 == 0 ? both >> 4 : both & 15;
            const std::int64_t sum = std::int64_t{bits > 7 ? bits - 16 : bits} * size * 2048 + 1024 + std::int64_t{of_last} * last + std::int64_t{of_before} * before;
            before = last;
            last = static_cast<int>(std::clamp<std::int64_t>(sum >> 11, -32768, 32767));
            addNumber(samples, static_cast<std::uint32_t>(last), 2);
        }
    }
    return samples;
}

std::string wavOf(const std::string& samples, std::uint32_t channels, std::uint32_t rate) {
    constexpr std::uint32_t FORMAT_SIZE = 16, PLAIN = 1, BITS = 16;
    const auto size = static_cast<std::uint32_t>(samples.size());
    std::string wav = "RIFF";
    addNumber(wav, 4 + 8 + FORMAT_SIZE + 8 + size, 4);
    wav += "WAVEfmt ";
    addNumber(wav, FORMAT_SIZE, 4);
    addNumber(wav, PLAIN, 2);
    addNumber(wav, channels, 2);
    addNumber(wav, rate, 4);
    addNumber(wav, rate * channels * BITS / 8, 4);
    addNumber(wav, channels * BITS / 8, 2);
    addNumber(wav, BITS, 2);
    wav += "data";
    addNumber(wav, size, 4);
    return wav + samples;
}

constexpr std::uint32_t SOUND_AT = 0x800;  // in each of them

}  // namespace

void SoundLibrary::failDamaged(const std::string& what) const { throw ImportProblem(IMPORT_DAMAGED, m_file + ": " + what); }

// The names are in another list, in the order in which the sounds lie there.
SoundLibrary::SoundLibrary(GameDisc& disc, std::string file) : m_disc(disc), m_file(std::move(file)) {
    constexpr std::uint32_t HEAD = 0x800, HEAD_SIZE = 16, ENTRY_SIZE = 12, MOST_FILES = 10000, LONGEST_LIST = 1 << 20;
    if (!beginsWith(disc.read(m_file, 0, 32), LIBRARY_MARK)) {
        failDamaged("it is no library of sounds");
    }
    const Bytes head = disc.read(m_file, HEAD, HEAD_SIZE);
    const std::uint32_t count = bigU32(head, 0), names_at = bigU32(head, 4);
    if (count == 0 || count > MOST_FILES) {
        failDamaged("its list is damaged");
    }
    const Bytes entries = disc.read(m_file, HEAD + HEAD_SIZE, count * ENTRY_SIZE);
    std::vector<Place> places;
    for (std::size_t i = 0; i < count; i++) {
        places.push_back({bigU32(entries, i * ENTRY_SIZE + 4), bigU32(entries, i * ENTRY_SIZE + 8)});
    }
    std::ranges::sort(places, {}, &Place::start);
    if (places.front().start <= names_at || places.front().start - names_at > LONGEST_LIST) {
        failDamaged("its names are missing");
    }
    const Bytes names = disc.read(m_file, names_at, places.front().start - names_at);
    std::size_t at = 8;  // behind how many there are
    for (const Place& place : places) {
        if (names.size() < at + 4) {
            failDamaged("its names are damaged");
        }
        const std::uint32_t length = littleU32(names, at);
        at += 4;
        if (length > names.size() - at) {
            failDamaged("its names are damaged");
        }
        std::string name;
        for (std::uint32_t i = 0; i < length && names[at + i] != 0; i++) {
            name.push_back(static_cast<char>(std::tolower(names[at + i])));
        }
        m_places.emplace(std::move(name), place);
        at += length + 4;
    }
}

std::vector<std::string> SoundLibrary::namesWith(const std::string& beginning) const {
    std::vector<std::string> names;
    for (auto found = m_places.lower_bound(beginning); found != m_places.end() && found->first.starts_with(beginning); ++found) {
        names.push_back(found->first);
    }
    return names;
}

float SoundLibrary::secondsOf(const std::string& name) const {
    constexpr float BYTES_PER_SECOND = 24000.0f * 8 / 14;  // of speech, always
    const auto found = m_places.find(name);
    return found != m_places.end() && found->second.size > SOUND_AT ? static_cast<float>(found->second.size - SOUND_AT) / BYTES_PER_SECOND : 0;
}

std::string SoundLibrary::read(const std::string& name) const {
    constexpr std::uint32_t LARGEST = 64 << 20;
    const auto found = m_places.find(name);
    if (found == m_places.end()) {
        failDamaged("there is no " + name);
    }
    if (found->second.size <= SOUND_AT || found->second.size > LARGEST) {
        failDamaged(name + " has no sound");
    }
    const Bytes sound = m_disc.read(m_file, found->second.start, found->second.size);
    const std::uint32_t channels = littleU32(sound, 8), rate = littleU32(sound, 16);
    const bool is_speech = beginsWith(sound, SPEECH_MARK);
    if ((!is_speech && !beginsWith(sound, SONG_MARK)) || channels < 1 || channels > (is_speech ? 1u : 2u) || rate < 8000 || rate > 48000) {
        failDamaged(name + " has an unknown kind of sound");
    }
    const std::span<const std::uint8_t> packed = std::span(sound).subspan(SOUND_AT);
    if (!is_speech) {
        return wavOf(decode(packed, channels), channels, rate);
    }
    Guesses guesses;
    for (std::size_t i = 0; i < GUESS_COUNT * 2; i++) {
        guesses[i / 2][i % 2] = littleS16(sound, 20 + i * 2);
    }
    return wavOf(decodeSpeech(packed, guesses), channels, rate);
}
