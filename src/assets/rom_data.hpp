// The player's ROM in memory, and reading numbers from it. The ROM is checked, but its contents are
// still treated as untrusted: whatever points outside is found here.
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

constexpr std::size_t ROM_SIZE = 32 * 1024 * 1024;

// The ROM or a part of it, such as one file.
using RomBytes = std::span<const std::uint8_t>;

// Road Rash 64, USA v1.0, checked and in the cartridge's byte order.
class Rom {
public:
    // Takes a whole ROM file in any of the three byte orders they come in (.z64, .v64, .n64).
    // Nothing if it is any other file.
    static std::optional<Rom> check(std::vector<std::uint8_t> file);

    RomBytes bytes() const { return m_bytes; }

private:
    explicit Rom(std::vector<std::uint8_t> bytes) : m_bytes(std::move(bytes)) {}

    std::vector<std::uint8_t> m_bytes;
};

// Data in the ROM makes no sense. convertAssets() catches it and leaves the asset out.
class DamagedData : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// Part of `bytes`. Throws DamagedData if it isn't completely inside.
RomBytes romPart(RomBytes bytes, std::int64_t offset, std::int64_t size);
RomBytes romPart(RomBytes bytes, std::int64_t offset);  // up to the end

// Reads one value after the other, highest byte first as on the N64. Throws DamagedData at the end.
class RomReader {
public:
    explicit RomReader(RomBytes bytes, std::int64_t offset = 0) : m_left(romPart(bytes, offset)) {}

    std::uint8_t u8() { return take(1)[0]; }
    std::int8_t s8() { return static_cast<std::int8_t>(u8()); }
    std::uint16_t u16();
    std::int16_t s16() { return static_cast<std::int16_t>(u16()); }
    std::uint32_t u32();
    std::int32_t s32() { return static_cast<std::int32_t>(u32()); }
    float f32();  // also throws for infinity and NaN
    std::string text(std::size_t size);  // up to the first 0 byte; always moves on by `size`
    void skip(std::size_t size) { take(size); }

private:
    RomBytes take(std::size_t size);

    RomBytes m_left;
};
