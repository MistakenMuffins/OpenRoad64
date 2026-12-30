// Sound files that Windows itself can read, such as .mp3, .m4a, .wma and .flac. There is nothing like that on other systems yet.
#pragma once

#include <atomic>
#include <filesystem>
#include <optional>
#include <string>

#include "audio/vorbis.hpp"

// Nothing if it can't be read, or lasts longer than `most_seconds`; `problem` then says why. It gives up soon after `stop` has
// become true. Takes its time: for another thread than the one that draws.
std::optional<DecodedSound> readWithSystem(const std::filesystem::path& path, double most_seconds, std::string& problem, const std::atomic<bool>* stop = nullptr);
