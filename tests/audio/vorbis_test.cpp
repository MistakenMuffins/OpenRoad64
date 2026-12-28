// The reader of .ogg files, with a file made here bit by bit: one note, in short and long blocks. And with broken ones.
//
//   vorbis_test [<a.ogg> <the same sound.wav> ...]
//
// Pairs of files are read and compared too: .wav with 16 bits, as many channels and the same rate. "-" for none.
#include "audio/vorbis.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <numbers>
#include <string>
#include <vector>

#include "../check_test.hpp"

namespace {

struct BitWriter {
    std::string bytes;
    int used = 8;  // bits of the last byte
    BitWriter& put(std::uint32_t value, int bits) {
        for (int i = 0; i < bits; i++) {
            if (used == 8) {
                bytes += '\0';
                used = 0;
            }
            bytes.back() = static_cast<char>(static_cast<unsigned char>(bytes.back()) | (value >> i & 1) << used++);
        }
        return *this;
    }
};

std::string header(char kind, const BitWriter& bits) { return std::string(1, kind) + "vorbis" + bits.bytes; }

constexpr int RATE = 44100, SMALL = 8, LARGE = 11;  // blocks of 256 and 2048
constexpr int TONE_LINE = 40;                       // the only one of a long block's 1024 that isn't 0

std::string start(int channels) {
    BitWriter bits;
    bits.put(0, 32).put(static_cast<std::uint32_t>(channels), 8).put(RATE, 32).put(0, 32).put(0, 32).put(0, 32).put(SMALL, 4).put(LARGE, 4).put(1, 1);
    return header(1, bits);
}

std::string setup() {
    BitWriter bits;
    bits.put(1, 8);  // two code books
    // One that chooses the class: a single code of one bit.
    bits.put(0x564342, 24).put(1, 16).put(1, 24).put(0, 1).put(0, 1).put(0, 5).put(0, 4);
    // One with the values 0 and 200, one bit each: least 0, step 200.
    const auto putFloat = [&](std::uint32_t digits) { bits.put(digits | 788u << 21, 32); };
    bits.put(0x564342, 24).put(1, 16).put(2, 24).put(0, 1).put(0, 1).put(0, 5).put(0, 5).put(1, 4);
    putFloat(0);
    putFloat(200);
    bits.put(0, 4).put(0, 1).put(0, 1).put(1, 1);
    bits.put(0, 6).put(0, 16);                                         // a thing that is never used
    bits.put(0, 6).put(1, 16).put(0, 5).put(0, 2).put(10, 4);          // a floor that is only a line
    bits.put(0, 6).put(1, 16).put(0, 24).put(1024, 24).put(31, 24).put(0, 6).put(0, 8).put(1, 3).put(0, 1).put(1, 8);  // a residue of 32 lines a part
    bits.put(0, 6).put(0, 16).put(0, 1).put(0, 1).put(0, 2).put(0, 8).put(0, 8).put(0, 8);
    bits.put(1, 6).put(0, 1).put(0, 32).put(0, 8).put(1, 1).put(0, 32).put(0, 8);  // two modes: short and long
    bits.put(1, 1);
    return header(5, bits);
}

std::string block(bool is_long, bool was_long, bool gets_long, int channels) {
    BitWriter bits;
    bits.put(0, 1).put(is_long ? 1 : 0, 1);
    if (is_long) {
        bits.put(was_long ? 1 : 0, 1).put(gets_long ? 1 : 0, 1);
    }
    for (int i = 0; i < channels; i++) {
        bits.put(1, 1).put(190, 8).put(190, 8);  // the floor's two ends
    }
    const int lines = is_long ? 1024 : 128, tone = is_long ? TONE_LINE : TONE_LINE / 8;
    for (int first = 0; first < lines; first += 32) {
        for (int i = 0; i < channels; i++) {
            bits.put(0, 1);
        }
        for (int i = 0; i < channels; i++) {
            for (int line = first; line < first + 32; line++) {
                bits.put(line == tone ? 1 : 0, 1);
            }
        }
    }
    return bits.bytes;
}

std::string ogg(const std::vector<std::string>& packets, std::uint64_t frames) {
    std::string file;
    std::uint32_t number = 0;
    for (const std::string& packet : packets) {
        std::string page("OggS\0\0", 6);
        const auto put = [&page](std::uint64_t value, int bytes) {
            for (int i = 0; i < bytes; i++) {
                page += static_cast<char>(value >> (8 * i) & 0xFF);
            }
        };
        put(frames, 8);
        put(7, 4);
        put(number++, 4);
        put(0, 4);  // nobody looks at the checksum
        put(packet.size() / 255 + 1, 1);
        page.append(packet.size() / 255, '\xFF');
        put(packet.size() % 255, 1);
        file += page + packet;
    }
    return file;
}

std::vector<std::string> song(int channels, int blocks) {
    std::vector<std::string> packets = {start(channels), header(3, BitWriter().put(0, 32).put(0, 32).put(1, 1)), setup()};
    const auto is_long = [](int i) { return i % 8 != 5 && i % 8 != 6; };
    for (int i = 0; i < blocks; i++) {
        packets.push_back(block(is_long(i), i > 0 && is_long(i - 1), is_long(i + 1), channels));
    }
    return packets;
}

void testTone() {
    std::string problem;
    for (const int channels : {1, 2}) {
        constexpr std::uint64_t FRAMES = 4000;
        const std::optional<DecodedSound> sound = readVorbis(ogg(song(channels, 5), FRAMES), 10, problem);
        const bool is_read = sound && sound->channels == channels && sound->rate == RATE && sound->samples.size() == FRAMES * static_cast<std::size_t>(channels);
        expect(is_read, "a small file is read, up to its end");
        if (!is_read) {
            std::printf("      %s\n", problem.c_str());
            continue;
        }
        // In the middle of long blocks there is one note alone. The same line in each block isn't quite one sine, but its beats go through 0 this often.
        int crossings = 0;
        for (std::size_t i = 1; i < FRAMES; i++) {
            crossings += (sound->samples[i * static_cast<std::size_t>(channels)] >= 0) != (sound->samples[(i - 1) * static_cast<std::size_t>(channels)] >= 0) ? 1 : 0;
        }
        const double expected = (TONE_LINE + 0.5) / 1024 * FRAMES;
        expect(std::abs(crossings - expected) < 0.05 * expected, "it is as high as it should be");
        // 200 times the floor's 190th of 255 steps down from 1, and 2 blocks over each other.
        const int highest = std::ranges::max(sound->samples);
        const double height = 200 * std::pow(10.0, (190 - 255) * 140.0 / 256 / 20) * 32767;
        expect(highest > 0.6 * std::min(height, 32767.0), "and as loud");
    }
    expect(readVorbis(ogg(song(1, 40), 1'000'000), 10, problem).has_value(), "blocks of both sizes follow each other");
}

void testBroken() {
    std::string problem;
    const std::string whole = ogg(song(2, 12), 100'000);
    expect(!readVorbis("", 10, problem) && !readVorbis("OggS", 10, problem) && !readVorbis(std::string(100'000, 'O'), 10, problem), "what isn't one is refused");
    expect(!readVorbis(ogg(song(1, 60), 1'000'000), 0.5, problem) && problem == "it lasts too long", "so is what is too long");
    const std::atomic<bool> stop = true;
    expect(!readVorbis(ogg(song(1, 60), 1'000'000), 10, problem, &stop), "it can be stopped");
    // Cut off anywhere, and with wrong bytes anywhere: it may be refused or sound wrong, but it ends.
    for (std::size_t size = 0; size < whole.size(); size += 7) {
        readVorbis(std::string_view(whole).substr(0, size), 10, problem);
    }
    std::uint32_t random = 1;
    for (int i = 0; i < 4000; i++) {
        std::string wrong = whole;
        for (int j = 0; j < 1 + i % 4; j++) {
            random = random * 1664525 + 1013904223;
            wrong[(random >> 8) % (i % 2 == 0 ? std::min<std::size_t>(wrong.size(), 400) : wrong.size())] = static_cast<char>(random >> 24);
        }
        readVorbis(wrong, 10, problem);
    }
}

std::string readFile(const char* path) {
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), {}};
}

void compare(const char* ogg_path, const char* wav_path) {
    std::string problem;
    const auto begin = std::chrono::steady_clock::now();
    const std::optional<DecodedSound> sound = readVorbis(readFile(ogg_path), 3600, problem);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count();
    expect(sound.has_value(), "it can be read");
    if (!sound) {
        std::printf("      %s: %s\n", ogg_path, problem.c_str());
        return;
    }
    if (std::string_view(wav_path) == "-") {
        std::printf("%s: %d channels, %.2f s in %.0f ms\n", ogg_path, sound->channels, static_cast<double>(sound->samples.size()) / sound->channels / sound->rate, ms);
        return;
    }
    const std::string wav = readFile(wav_path);
    const std::size_t data = wav.find("data");
    std::vector<std::int16_t> samples(data == std::string::npos ? 0 : (wav.size() - data - 8) / 2);
    std::memcpy(samples.data(), wav.data() + wav.size() - samples.size() * 2, samples.size() * 2);
    double noise = 0, strength = 1;
    for (std::size_t i = 0; i < std::min(samples.size(), sound->samples.size()); i++) {
        noise += std::pow(double(samples[i]) - sound->samples[i], 2);
        strength += std::pow(double(samples[i]), 2);
    }
    const double decibels = 10 * std::log10(noise / strength);
    std::printf("%s: %d channels, %.2f s in %.0f ms, %.1f dB beside the .wav\n", ogg_path, sound->channels, static_cast<double>(sound->samples.size()) / sound->channels / sound->rate, ms, decibels);
    expect(decibels < -10, "it is the same sound");
}

}  // namespace

int main(int argc, char** argv) {
    testTone();
    testBroken();
    for (int i = 1; i + 1 < argc; i += 2) {
        compare(argv[i], argv[i + 1]);
    }
    return finishTest("vorbis_test");
}
