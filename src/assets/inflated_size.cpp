#include "inflated_size.hpp"

#include <algorithm>
#include <array>

namespace {

constexpr int MAX_CODE_BITS = 15;

struct Damaged {};

class BitReader {
public:
    explicit BitReader(std::span<const std::uint8_t> bytes) : m_bytes(bytes) {}

    std::uint32_t bits(int count) {
        std::uint32_t value = 0;
        for (int i = 0; i < count; i++) {
            const std::size_t byte = m_at / 8;
            if (byte >= m_bytes.size()) {
                throw Damaged();
            }
            value |= static_cast<std::uint32_t>(m_bytes[byte] >> (m_at % 8) & 1) << i;
            m_at++;
        }
        return value;
    }
    void skipToByte() { m_at = (m_at + 7) / 8 * 8; }
    void skipBytes(std::size_t count) {
        if (count > m_bytes.size() - m_at / 8) {
            throw Damaged();
        }
        m_at += count * 8;
    }

private:
    std::span<const std::uint8_t> m_bytes;
    std::size_t m_at = 0;  // in bits
};

// Huffman's codes, given by how many bits each symbol has.
class Codes {
public:
    explicit Codes(std::span<const std::uint8_t> lengths) {
        for (const std::uint8_t length : lengths) {
            m_count[length]++;
        }
        m_count[0] = 0;
        std::array<std::uint16_t, MAX_CODE_BITS + 2> place{};
        int left = 1;
        for (int length = 1; length <= MAX_CODE_BITS; length++) {
            left = left * 2 - m_count[length];
            if (left < 0) {
                throw Damaged();  // more codes than there can be
            }
            place[length + 1] = static_cast<std::uint16_t>(place[length] + m_count[length]);
        }
        for (std::size_t symbol = 0; symbol < lengths.size(); symbol++) {
            if (lengths[symbol] != 0) {
                m_symbols[place[lengths[symbol]]++] = static_cast<std::uint16_t>(symbol);
            }
        }
    }

    int read(BitReader& in) const {
        int code = 0, first = 0, place = 0;
        for (int length = 1; length <= MAX_CODE_BITS; length++) {
            code |= static_cast<int>(in.bits(1));
            const int count = m_count[length];
            if (code - first < count) {
                return m_symbols[place + code - first];
            }
            place += count;
            first = (first + count) * 2;
            code *= 2;
        }
        throw Damaged();
    }

private:
    std::array<std::uint16_t, MAX_CODE_BITS + 1> m_count{};
    std::array<std::uint16_t, 288> m_symbols{};
};

struct BlockCodes {
    Codes lengths, distances;
};

BlockCodes usualCodes() {
    std::array<std::uint8_t, 288> lengths;
    std::fill(lengths.begin(), lengths.begin() + 144, std::uint8_t{8});
    std::fill(lengths.begin() + 144, lengths.begin() + 256, std::uint8_t{9});
    std::fill(lengths.begin() + 256, lengths.begin() + 280, std::uint8_t{7});
    std::fill(lengths.begin() + 280, lengths.end(), std::uint8_t{8});
    std::array<std::uint8_t, 30> distances;
    distances.fill(5);
    return {Codes(lengths), Codes(distances)};
}

BlockCodes readCodes(BitReader& in) {
    constexpr std::array<std::uint8_t, 19> ORDER = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
    const std::size_t length_count = in.bits(5) + 257;
    const std::size_t distance_count = in.bits(5) + 1;
    const std::size_t code_count = in.bits(4) + 4;
    if (length_count > 286 || distance_count > 30) {
        throw Damaged();
    }
    std::array<std::uint8_t, 19> code_lengths{};
    for (std::size_t i = 0; i < code_count; i++) {
        code_lengths[ORDER[i]] = static_cast<std::uint8_t>(in.bits(3));
    }
    const Codes codes(code_lengths);
    std::array<std::uint8_t, 286 + 30> lengths{};
    for (std::size_t i = 0; i < length_count + distance_count;) {
        const int symbol = codes.read(in);
        if (symbol < 16) {
            lengths[i++] = static_cast<std::uint8_t>(symbol);
            continue;
        }
        if (symbol == 16 && i == 0) {
            throw Damaged();
        }
        const std::uint8_t repeated = symbol == 16 ? lengths[i - 1] : std::uint8_t{0};
        const std::size_t times = symbol == 16 ? 3 + in.bits(2) : symbol == 17 ? 3 + in.bits(3) : 11 + in.bits(7);
        if (times > length_count + distance_count - i) {
            throw Damaged();
        }
        std::fill_n(lengths.begin() + static_cast<std::ptrdiff_t>(i), times, repeated);
        i += times;
    }
    const std::span<const std::uint8_t> all(lengths);
    return {Codes(all.first(length_count)), Codes(all.subspan(length_count, distance_count))};
}

}  // namespace

std::optional<std::size_t> inflatedSize(std::span<const std::uint8_t> packed, std::size_t limit) {
    constexpr int END = 256;
    constexpr std::array<std::uint16_t, 29> LENGTHS = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
    constexpr std::array<std::uint8_t, 29> LENGTH_BITS = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
    try {
        BitReader in(packed);
        const std::uint32_t header = in.bits(8) << 8;
        if (((header | in.bits(8)) % 31) != 0 || (header >> 8 & 15) != 8) {
            return std::nullopt;
        }
        std::size_t size = 0;
        for (bool is_last = false; !is_last;) {
            is_last = in.bits(1) != 0;
            const std::uint32_t kind = in.bits(2);
            if (kind == 0) {
                in.skipToByte();
                const std::uint32_t count = in.bits(16);
                in.bits(16);  // the same once more, inverted
                in.skipBytes(count);
                size += count;
            } else if (kind == 3) {
                return std::nullopt;
            } else {
                static const BlockCodes USUAL = usualCodes();  // a file can have millions of tiny blocks
                std::optional<BlockCodes> own;
                if (kind == 2) {
                    own = readCodes(in);
                }
                const BlockCodes& codes = own ? *own : USUAL;
                for (int symbol; (symbol = codes.lengths.read(in)) != END;) {
                    if (symbol < END) {
                        size++;
                    } else if (const auto number = static_cast<std::size_t>(symbol - END - 1); number < LENGTHS.size()) {
                        size += LENGTHS[number] + in.bits(LENGTH_BITS[number]);
                        const int distance = codes.distances.read(in);
                        in.bits(distance < 2 ? 0 : distance / 2 - 1);  // how far back it copies from doesn't matter here
                    } else {
                        return std::nullopt;
                    }
                    if (size > limit) {
                        return std::nullopt;
                    }
                }
            }
            if (size > limit) {
                return std::nullopt;
            }
        }
        return size;
    } catch (const Damaged&) {
        return std::nullopt;
    }
}
