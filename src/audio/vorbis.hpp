// Reads .ogg files with Vorbis in them, which is how most free sounds and songs come. Written after the public description of the
// format, "Vorbis I specification". The files are from strangers: a broken one is refused or ends early, and never does harm.
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

struct DecodedSound {
    int channels = 0;
    int rate = 0;                       // samples a second, of each channel
    std::vector<std::int16_t> samples;  // one of each channel, then the next of each
};

// Nothing if it isn't one, or lasts longer than `most_seconds`; `problem` then says why. It gives up soon after `stop` has become true.
std::optional<DecodedSound> readVorbis(std::string_view file, double most_seconds, std::string& problem, const std::atomic<bool>* stop = nullptr);
