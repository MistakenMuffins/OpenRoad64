// How loud the original's numbers are. Its volumes go from 0 to 255, and each step to the sound chip was measured with the
// original's machine code: docs/sound.md.
#pragma once

#include <algorithm>
#include <cmath>
#include <numbers>

constexpr float VOLUME_FULL = 132;       // everything from here on is equally loud
constexpr float VOLUME_NORMAL = 128;     // of a sound in the menus
constexpr float VOLUME_LEAST = 18;       // what isn't louder than this the game doesn't play at all (SOUND_VOLUME_MIN)
constexpr float HEARING_RANGE = 130;     // metres; nothing is left of a sound that is so far away

// What the samples are multiplied by. Only whole numbers reach the original's sound chip, and it squares them: half the volume
// is a quarter of the height.
inline float loudnessOf(float volume) {
    constexpr float CHIP_STEPS = 127.0f * 127 * 127 / 8192;  // for each of the volume's steps
    constexpr float CHIP_FULL = 32767;
    const float steps = std::max(std::min(std::floor(std::max(0.0f, volume)) * CHIP_STEPS, CHIP_FULL) - 1, 0.0f);
    const float part = std::floor(steps) / (CHIP_FULL + 1);
    return part * part;
}

// Each side's part of a sound in the middle, so that both together are as strong as one speaker alone. All of the
// original's sounds are there.
inline constexpr float MIDDLE = std::numbers::sqrt2_v<float> / 2;
