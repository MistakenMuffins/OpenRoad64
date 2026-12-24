#include "rom_data.hpp"

#include <array>
#include <bit>
#include <cstring>
#include <format>
#include <utility>

namespace {

// SHA-1 of the USA v1.0 ROM, the same one the decomp is checked against:
// 87727a298f583ec8325f5655088ff21e37b335b2
constexpr std::array<std::uint32_t, 5> ROM_SHA1 = {0x87727A29, 0x8F583EC8, 0x325F5655, 0x088FF21E, 0x37B335B2};

// Every N64 ROM starts with these four bytes, in its file's byte order.
constexpr std::uint8_t MAGIC_Z64[4] = {0x80, 0x37, 0x12, 0x40};  // big-endian, as on the cartridge
constexpr std::uint8_t MAGIC_V64[4] = {0x37, 0x80, 0x40, 0x12};  // each pair of bytes swapped
constexpr std::uint8_t MAGIC_N64[4] = {0x40, 0x12, 0x37, 0x80};  // each group of four reversed

// Puts the ROM in cartridge order. False if it isn't an N64 ROM.
bool toCartridgeOrder(std::uint8_t* rom) {
    if (std::memcmp(rom, MAGIC_Z64, 4) == 0) {
        return true;
    }
    if (std::memcmp(rom, MAGIC_V64, 4) == 0) {
        for (std::size_t i = 0; i < ROM_SIZE; i += 2) {
            std::swap(rom[i], rom[i + 1]);
        }
        return true;
    }
    if (std::memcmp(rom, MAGIC_N64, 4) == 0) {
        for (std::size_t i = 0; i < ROM_SIZE; i += 4) {
            std::swap(rom[i], rom[i + 3]);
            std::swap(rom[i + 1], rom[i + 2]);
        }
        return true;
    }
    return false;
}

void sha1Block(std::array<std::uint32_t, 5>& hash, const std::uint8_t* block) {
    std::uint32_t words[80];
    for (int i = 0; i < 16; i++) {
        words[i] = std::uint32_t(block[i * 4]) << 24 | std::uint32_t(block[i * 4 + 1]) << 16 |
                   std::uint32_t(block[i * 4 + 2]) << 8 | std::uint32_t(block[i * 4 + 3]);
    }
    for (int i = 16; i < 80; i++) {
        words[i] = std::rotl(words[i - 3] ^ words[i - 8] ^ words[i - 14] ^ words[i - 16], 1);
    }
    auto [a, b, c, d, e] = hash;
    for (int i = 0; i < 80; i++) {
        std::uint32_t mix;
        if (i < 20) {
            mix = ((b & c) | (~b & d)) + 0x5A827999;
        } else if (i < 40) {
            mix = (b ^ c ^ d) + 0x6ED9EBA1;
        } else if (i < 60) {
            mix = ((b & c) | (b & d) | (c & d)) + 0x8F1BBCDC;
        } else {
            mix = (b ^ c ^ d) + 0xCA62C1D6;
        }
        const std::uint32_t next = std::rotl(a, 5) + mix + e + words[i];
        e = d;
        d = c;
        c = std::rotl(b, 30);
        b = a;
        a = next;
    }
    hash[0] += a;
    hash[1] += b;
    hash[2] += c;
    hash[3] += d;
    hash[4] += e;
}

// SHA-1 of a whole ROM. Its size is a multiple of 64, so the closing block holds
// only the end marker and the length in bits.
std::array<std::uint32_t, 5> romSha1(const std::uint8_t* rom) {
    std::array<std::uint32_t, 5> hash = {0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0};
    for (std::size_t i = 0; i < ROM_SIZE; i += 64) {
        sha1Block(hash, rom + i);
    }
    std::uint8_t closing[64] = {0x80};
    const std::uint64_t bits = std::uint64_t(ROM_SIZE) * 8;
    for (int i = 0; i < 8; i++) {
        closing[56 + i] = std::uint8_t(bits >> (56 - i * 8));
    }
    sha1Block(hash, closing);
    return hash;
}

}  // namespace

std::optional<Rom> Rom::check(std::vector<std::uint8_t> file) {
    if (file.size() != ROM_SIZE || !toCartridgeOrder(file.data()) || romSha1(file.data()) != ROM_SHA1) {
        return std::nullopt;
    }
    return Rom(std::move(file));
}

RomBytes romPart(RomBytes bytes, std::int64_t offset, std::int64_t size) {
    const auto available = static_cast<std::int64_t>(bytes.size());
    if (offset < 0 || size < 0 || offset > available || size > available - offset) {
        throw DamagedData(std::format("{} bytes at {} are outside of its {} bytes", size, offset, available));
    }
    return bytes.subspan(static_cast<std::size_t>(offset), static_cast<std::size_t>(size));
}

RomBytes romPart(RomBytes bytes, std::int64_t offset) {
    return romPart(bytes, offset, static_cast<std::int64_t>(bytes.size()) - offset);
}

RomBytes RomReader::take(std::size_t size) {
    if (size > m_left.size()) {
        throw DamagedData("ends too early");
    }
    const RomBytes taken = m_left.first(size);
    m_left = m_left.subspan(size);
    return taken;
}

std::uint16_t RomReader::u16() {
    const RomBytes bytes = take(2);
    return static_cast<std::uint16_t>(bytes[0] << 8 | bytes[1]);
}

std::uint32_t RomReader::u32() {
    const RomBytes bytes = take(4);
    return std::uint32_t(bytes[0]) << 24 | std::uint32_t(bytes[1]) << 16 | std::uint32_t(bytes[2]) << 8 | bytes[3];
}

float RomReader::f32() {
    const std::uint32_t bits = u32();
    if ((bits & 0x7F800000) == 0x7F800000) {
        throw DamagedData("a number is infinite or none at all");
    }
    return std::bit_cast<float>(bits);
}

std::string RomReader::text(std::size_t size) {
    const RomBytes bytes = take(size);
    std::string text(bytes.begin(), bytes.end());
    text.resize(text.find('\0') == std::string::npos ? size : text.find('\0'));
    return text;
}
