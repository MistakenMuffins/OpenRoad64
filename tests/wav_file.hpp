// Sounds as a file, to listen to. Those that come from the ROM: never into git.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <vector>

#include "audio/mixer.hpp"

inline void writeWav(const std::filesystem::path& path, const std::vector<float>& samples, int channels) {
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
