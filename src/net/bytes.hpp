// Writing and reading what is in a packet. The reader never goes past the end: after a bad read it
// gives zeros and isOk() stays false, so a message can be read whole and checked once.
#pragma once

#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "debug/check.hpp"

using Bytes = std::vector<std::uint8_t>;

class ByteWriter {
public:
    void writeU8(std::uint8_t value) { m_bytes.push_back(value); }
    void writeU16(std::uint16_t value) { writeLittle(value, 2); }
    void writeU32(std::uint32_t value) { writeLittle(value, 4); }
    void writeU64(std::uint64_t value) { writeLittle(value, 8); }
    void writeF32(float value) { writeU32(std::bit_cast<std::uint32_t>(value)); }
    void writeF64(double value) { writeU64(std::bit_cast<std::uint64_t>(value)); }

    // Small numbers take one byte, so rider numbers need no upper limit.
    void writeVar(std::uint32_t value) {
        while (value >= 0x80) {
            writeU8(static_cast<std::uint8_t>(value | 0x80));
            value >>= 7;
        }
        writeU8(static_cast<std::uint8_t>(value));
    }
    // The same for numbers that can be negative: 0, -1, 1, -2, 2 become 0, 1, 2, 3, 4.
    void writeSignedVar(std::int32_t value) {
        writeVar(static_cast<std::uint32_t>(value) << 1 ^ static_cast<std::uint32_t>(value >> 31));
    }

    void writeBytes(std::span<const std::uint8_t> bytes) { m_bytes.insert(m_bytes.end(), bytes.begin(), bytes.end()); }
    void writeText(std::string_view text) {
        CHECK(text.size() <= UINT16_MAX, "text too long to send", text.size());
        writeU16(static_cast<std::uint16_t>(text.size()));
        m_bytes.insert(m_bytes.end(), text.begin(), text.end());
    }

    std::size_t size() const { return m_bytes.size(); }
    const Bytes& bytes() const { return m_bytes; }

private:
    void writeLittle(std::uint64_t value, int count) {
        const std::size_t at = m_bytes.size();
        m_bytes.resize(at + static_cast<std::size_t>(count));
        for (int i = 0; i < count; i++) {
            m_bytes[at + static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(value >> (8 * i));
        }
    }

    Bytes m_bytes;
};

class ByteReader {
public:
    explicit ByteReader(std::span<const std::uint8_t> bytes) : m_bytes(bytes) {}

    std::uint8_t readU8() { return static_cast<std::uint8_t>(readLittle(1)); }
    std::uint16_t readU16() { return static_cast<std::uint16_t>(readLittle(2)); }
    std::uint32_t readU32() { return static_cast<std::uint32_t>(readLittle(4)); }
    std::uint64_t readU64() { return readLittle(8); }

    // Infinity and "not a number" count as damage: one would spread through the whole race.
    float readF32() {
        const float value = std::bit_cast<float>(readU32());
        if (!std::isfinite(value)) {
            m_is_ok = false;
            return 0;
        }
        return value;
    }
    // Any number at all: only mods use these, and a mod may mean infinity.
    double readF64() { return std::bit_cast<double>(readU64()); }

    std::uint32_t readVar() {
        std::uint32_t value = 0;
        for (int shift = 0; shift < 35; shift += 7) {
            const std::uint8_t part = readU8();
            value |= static_cast<std::uint32_t>(part & 0x7F) << shift;
            if ((part & 0x80) == 0) {
                return value;
            }
        }
        m_is_ok = false;
        return 0;
    }
    std::int32_t readSignedVar() {
        const std::uint32_t value = readVar();
        return static_cast<std::int32_t>(value >> 1 ^ (0 - (value & 1)));
    }

    // Points into the packet.
    std::span<const std::uint8_t> readBytes(std::size_t count) {
        if (!m_is_ok || count > left()) {
            m_is_ok = false;
            return {};
        }
        const auto result = m_bytes.subspan(m_position, count);
        m_position += count;
        return result;
    }
    std::span<const std::uint8_t> readRest() { return readBytes(left()); }
    std::string readText(std::size_t longest) {
        const std::size_t length = readU16();
        if (length > longest) {
            m_is_ok = false;
            return {};
        }
        const auto bytes = readBytes(length);
        return std::string(bytes.begin(), bytes.end());
    }

    std::size_t left() const { return m_bytes.size() - m_position; }
    bool isOk() const { return m_is_ok; }
    // For messages that must be read to the last byte.
    bool isFinished() const { return m_is_ok && left() == 0; }

private:
    std::uint64_t readLittle(std::size_t count) {
        const auto bytes = readBytes(count);
        std::uint64_t value = 0;
        for (std::size_t i = 0; i < bytes.size(); i++) {
            value |= static_cast<std::uint64_t>(bytes[i]) << (8 * i);
        }
        return value;
    }

    std::span<const std::uint8_t> m_bytes;
    std::size_t m_position = 0;
    bool m_is_ok = true;
};
