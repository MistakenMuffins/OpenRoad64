// How large packed data becomes, without unpacking it. A small picture from a stranger could be made to fill all memory,
// and SDL's reader for PNG has no limit of its own.
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

// Of data in zlib's format (RFC 1950 and 1951). Nothing if it is damaged or becomes larger than `limit`.
std::optional<std::size_t> inflatedSize(std::span<const std::uint8_t> packed, std::size_t limit);
