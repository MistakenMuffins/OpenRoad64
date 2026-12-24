#include "mods/sha256.hpp"

#include <algorithm>
#include <bit>
#include <cstddef>
#include <string>

namespace {

constexpr std::size_t BLOCK_BYTES = 64;

constexpr std::uint32_t ROUND_NUMBERS[64] = {
    0x428A2F98, 0x71374491, 0xB5C0FBCF, 0xE9B5DBA5, 0x3956C25B, 0x59F111F1, 0x923F82A4, 0xAB1C5ED5,
    0xD807AA98, 0x12835B01, 0x243185BE, 0x550C7DC3, 0x72BE5D74, 0x80DEB1FE, 0x9BDC06A7, 0xC19BF174,
    0xE49B69C1, 0xEFBE4786, 0x0FC19DC6, 0x240CA1CC, 0x2DE92C6F, 0x4A7484AA, 0x5CB0A9DC, 0x76F988DA,
    0x983E5152, 0xA831C66D, 0xB00327C8, 0xBF597FC7, 0xC6E00BF3, 0xD5A79147, 0x06CA6351, 0x14292967,
    0x27B70A85, 0x2E1B2138, 0x4D2C6DFC, 0x53380D13, 0x650A7354, 0x766A0ABB, 0x81C2C92E, 0x92722C85,
    0xA2BFE8A1, 0xA81A664B, 0xC24B8B70, 0xC76C51A3, 0xD192E819, 0xD6990624, 0xF40E3585, 0x106AA070,
    0x19A4C116, 0x1E376C08, 0x2748774C, 0x34B0BCB5, 0x391C0CB3, 0x4ED8AA4A, 0x5B9CCA4F, 0x682E6FF3,
    0x748F82EE, 0x78A5636F, 0x84C87814, 0x8CC70208, 0x90BEFFFA, 0xA4506CEB, 0xBEF9A3F7, 0xC67178F2};

using State = std::array<std::uint32_t, 8>;

void addBlock(State& state, const char* block) {
    std::uint32_t words[64];
    for (int i = 0; i < 16; i++) {
        words[i] = 0;
        for (int byte = 0; byte < 4; byte++) {
            words[i] = words[i] << 8 | static_cast<std::uint8_t>(block[i * 4 + byte]);
        }
    }
    for (int i = 16; i < 64; i++) {
        const std::uint32_t a = words[i - 15];
        const std::uint32_t b = words[i - 2];
        words[i] = words[i - 16] + words[i - 7] + (std::rotr(a, 7) ^ std::rotr(a, 18) ^ (a >> 3)) +
                   (std::rotr(b, 17) ^ std::rotr(b, 19) ^ (b >> 10));
    }
    State now = state;
    for (int i = 0; i < 64; i++) {
        const auto [a, b, c, d, e, f, g, h] = now;
        const std::uint32_t first = h + (std::rotr(e, 6) ^ std::rotr(e, 11) ^ std::rotr(e, 25)) + ((e & f) ^ (~e & g)) +
                                    ROUND_NUMBERS[i] + words[i];
        const std::uint32_t second = (std::rotr(a, 2) ^ std::rotr(a, 13) ^ std::rotr(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
        now = {first + second, a, b, c, d + first, e, f, g};
    }
    for (std::size_t i = 0; i < state.size(); i++) {
        state[i] += now[i];
    }
}

}  // namespace

std::array<std::uint8_t, 32> sha256(std::string_view data) {
    State state = {0x6A09E667, 0xBB67AE85, 0x3C6EF372, 0xA54FF53A, 0x510E527F, 0x9B05688C, 0x1F83D9AB, 0x5BE0CD19};
    const std::uint64_t bits = static_cast<std::uint64_t>(data.size()) * 8;
    for (; data.size() >= BLOCK_BYTES; data.remove_prefix(BLOCK_BYTES)) {
        addBlock(state, data.data());
    }
    // The end: the rest, one set bit, zeros, and the length in the last 8 bytes.
    std::string end(data);
    end += '\x80';
    end.resize(end.size() + 8 <= BLOCK_BYTES ? BLOCK_BYTES : 2 * BLOCK_BYTES, '\0');
    for (std::size_t i = 0; i < 8; i++) {
        end[end.size() - 1 - i] = static_cast<char>(bits >> (8 * i));
    }
    for (std::size_t at = 0; at < end.size(); at += BLOCK_BYTES) {
        addBlock(state, end.data() + at);
    }
    std::array<std::uint8_t, 32> hash;
    for (std::size_t i = 0; i < hash.size(); i++) {
        hash[i] = static_cast<std::uint8_t>(state[i / 4] >> (24 - 8 * (i % 4)));
    }
    return hash;
}
