#include "vorbis.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <complex>
#include <cstring>
#include <numbers>
#include <numeric>
#include <span>
#include <stdexcept>

namespace {

// What is wrong with a file. Only readVorbis() catches it.
struct Broken : std::runtime_error {
    using std::runtime_error::runtime_error;
};

constexpr int MOST_CHANNELS_READ = 8;
constexpr std::size_t MOST_BOOK_VALUES = 1 << 22;  // of all code books together; usual files have some ten thousand
constexpr std::size_t MOST_ENTRIES = 1 << 20;      // the same
constexpr std::size_t MOST_SAMPLES = 1 << 28;      // half a gigabyte: over 45 minutes in stereo

// --- Packets ---

// An .ogg file is made of pages, and those of pieces of up to 255 bytes. A piece that is shorter ends a packet.
class Packets {
public:
    explicit Packets(std::string_view file) : m_file(file) {}

    // False at the end of the file.
    bool next(std::string& packet) {
        packet.clear();
        while (true) {
            if (m_piece == m_pieces.size() && !openPage()) {
                return false;
            }
            while (m_piece < m_pieces.size()) {
                const std::size_t size = static_cast<unsigned char>(m_pieces[m_piece++]);
                packet += m_file.substr(std::min(m_at, m_file.size()), size);
                m_at += size;
                if (size < 255) {
                    return true;
                }
            }
        }
    }
    // How many samples the whole file has, by its last page; less than 0: it doesn't say.
    std::int64_t lastPosition() const { return m_position; }

private:
    static constexpr std::size_t HEAD = 27;
    std::uint64_t number(std::size_t at, int bytes) const {
        std::uint64_t value = 0;
        for (int i = 0; i < bytes; i++) {
            value |= std::uint64_t(static_cast<unsigned char>(m_file[at + static_cast<std::size_t>(i)])) << (8 * i);
        }
        return value;
    }
    // The next page of the first stream in the file; there may be others beside it, such as a picture.
    bool openPage() {
        while (true) {
            m_at = m_file.find("OggS", m_at);
            if (m_at == std::string_view::npos || m_file.size() - m_at < HEAD) {
                m_at = m_file.size();
                return false;
            }
            const auto position = static_cast<std::int64_t>(number(m_at + 6, 8));
            const std::uint64_t stream = number(m_at + 14, 4);
            const std::size_t count = number(m_at + 26, 1);
            m_pieces = m_file.substr(m_at + HEAD, count);
            m_piece = 0;
            m_at += HEAD + count;
            m_stream = m_stream ? m_stream : stream;
            if (stream == *m_stream) {
                m_position = position >= 0 ? position : m_position;
                return true;
            }
            m_at += std::accumulate(m_pieces.begin(), m_pieces.end(), std::size_t(0), [](std::size_t sum, char size) { return sum + static_cast<unsigned char>(size); });
            m_pieces = {};
        }
    }

    std::string_view m_file, m_pieces;
    std::size_t m_at = 0, m_piece = 0;
    std::optional<std::uint64_t> m_stream;
    std::int64_t m_position = -1;
};

// The lowest bit of each byte comes first. Behind the end there are only zeros, and isOver() is true.
class Bits {
public:
    explicit Bits(std::string_view bytes) : m_bytes(bytes) {}

    int bit() {
        if (m_at >= m_bytes.size() * 8) {
            m_is_over = true;
            return 0;
        }
        const int value = static_cast<unsigned char>(m_bytes[m_at / 8]) >> (m_at % 8) & 1;
        m_at++;
        return value;
    }
    std::uint32_t number(int bits) {
        std::uint32_t value = 0;
        for (int i = 0; i < bits; i++) {
            value |= static_cast<std::uint32_t>(bit()) << i;
        }
        return value;
    }
    int small(int bits) { return static_cast<int>(number(bits)); }  // up to 31 of them
    bool isOver() const { return m_is_over; }

private:
    std::string_view m_bytes;
    std::size_t m_at = 0;
    bool m_is_over = false;
};

// How many bits a number needs.
int bitsOf(std::uint32_t number) { return std::bit_width(number); }

// --- Code books ---

// Frequent values have short codes. Each can stand for several numbers at once.
struct Book {
    static constexpr int NONE = -1;

    int dimensions = 0;
    std::vector<float> values;  // `dimensions` for each entry; empty if it only gives the entry's number
    // The codes as a tree: for a 0 and a 1 the next node, or ~entry at its end.
    struct Node {
        std::array<int, 2> next = {0, 0};  // 0: there is no such code
    };
    std::vector<Node> nodes{1};

    // NONE if there is no such code, or the packet is over.
    int read(Bits& bits) const {
        int node = 0;
        do {
            node = nodes[static_cast<std::size_t>(node)].next[static_cast<std::size_t>(bits.bit())];
        } while (node > 0);
        return node < 0 && !bits.isOver() ? ~node : NONE;
    }
    const float* valuesOf(int entry) const { return &values[static_cast<std::size_t>(entry) * static_cast<std::size_t>(dimensions)]; }

    void addCode(std::uint32_t code, int length, int entry) {
        std::size_t node = 0;
        for (int i = 0; i < length; i++) {
            const std::size_t side = code >> (31 - i) & 1;
            if (i == length - 1) {
                nodes[node].next[side] = ~entry;
            } else {
                if (nodes[node].next[side] == 0) {
                    nodes[node].next[side] = static_cast<int>(nodes.size());
                    nodes.emplace_back();
                }
                node = static_cast<std::size_t>(nodes[node].next[side]);
            }
        }
    }
    // Each entry gets the first code of its length that is still free. 0: an entry that isn't used.
    void makeCodes(const std::vector<int>& lengths) {
        std::array<std::uint32_t, 33> free = {};  // of each length one, from the top bit on; 0: none
        bool is_first = true;
        for (std::size_t entry = 0; entry < lengths.size(); entry++) {
            const int length = lengths[entry];
            if (length == 0) {
                continue;
            }
            int from = is_first ? 0 : length;
            while (from > 0 && free[static_cast<std::size_t>(from)] == 0) {
                from--;
            }
            if (from == 0 && !is_first) {
                throw Broken("a code book has too many codes");
            }
            const std::uint32_t code = free[static_cast<std::size_t>(from)];
            free[static_cast<std::size_t>(from)] = 0;
            for (int i = from + 1; i <= length; i++) {
                free[static_cast<std::size_t>(i)] = code + (1u << (32 - i));
            }
            is_first = false;
            addCode(code, length, static_cast<int>(entry));
        }
        if (std::ranges::count_if(lengths, [](int length) { return length > 0; }) == 1) {
            nodes[0].next[1] = nodes[0].next[1] == 0 ? nodes[0].next[0] : nodes[0].next[1];  // of a single one both bits mean it
        }
    }
};

float readFloat(Bits& bits) {
    const std::uint32_t packed = bits.number(32);
    const auto digits = static_cast<float>(packed & 0x1FFFFF);
    return std::ldexp((packed & 0x80000000) != 0 ? -digits : digits, static_cast<int>(packed >> 21 & 0x3FF) - 788);
}

std::vector<int> readLengths(Bits& bits, std::size_t entries) {
    std::vector<int> lengths(entries);
    if (bits.bit() != 0) {  // in order: so many of each length
        int length = bits.small(5) + 1;
        for (std::size_t entry = 0; entry < entries; length++) {
            const std::size_t count = bits.number(bitsOf(static_cast<std::uint32_t>(entries - entry)));
            if (length > 32 || count > entries - entry) {
                throw Broken("a code book makes no sense");
            }
            std::fill_n(lengths.begin() + static_cast<std::ptrdiff_t>(entry), count, length);
            entry += count;
        }
        return lengths;
    }
    const bool has_gaps = bits.bit() != 0;
    for (int& length : lengths) {
        length = !has_gaps || bits.bit() != 0 ? bits.small(5) + 1 : 0;
    }
    return lengths;
}

// How many steps each dimension has, if every mixture of them is an entry.
std::size_t stepsOf(std::size_t entries, int dimensions) {
    const auto fits = [&](std::size_t steps) {
        std::size_t product = 1;
        for (int i = 0; i < dimensions && product <= entries; i++) {
            product *= steps;
        }
        return product <= entries;
    };
    auto steps = static_cast<std::size_t>(std::floor(std::pow(static_cast<double>(entries), 1.0 / dimensions)));
    while (fits(steps + 1)) {
        steps++;
    }
    while (steps > 1 && !fits(steps)) {
        steps--;
    }
    return steps;
}

void readValues(Bits& bits, Book& book, std::size_t entries, std::size_t& values_left) {
    const int kind = bits.small(4);
    if (kind == 0) {
        return;
    }
    const float least = readFloat(bits), step = readFloat(bits);
    const int size = bits.small(4) + 1;
    const bool adds_up = bits.bit() != 0;
    const auto dimensions = static_cast<std::size_t>(book.dimensions);
    if (kind > 2 || dimensions == 0 || entries > values_left / dimensions) {
        throw Broken("a code book has too many values");
    }
    values_left -= entries * dimensions;
    std::vector<std::uint32_t> numbers(kind == 1 ? stepsOf(entries, book.dimensions) : entries * dimensions);
    std::ranges::generate(numbers, [&] { return bits.number(size); });
    book.values.resize(entries * dimensions);
    for (std::size_t entry = 0; entry < entries; entry++) {
        float last = 0;
        std::size_t rest = entry;
        for (std::size_t i = 0; i < dimensions; i++) {
            const std::uint32_t number = numbers[kind == 1 ? rest % numbers.size() : entry * dimensions + i];
            rest /= numbers.size();
            const float value = static_cast<float>(number) * step + least + last;
            last = adds_up ? value : 0;
            book.values[entry * dimensions + i] = value;
        }
    }
}

// --- The rough shape of the spectrum ("floor") ---

struct Floor {
    struct Class {
        int dimensions = 0;
        int bits = 0;  // of the choice among its books
        int master = Book::NONE;
        std::array<int, 8> books = {};
    };
    std::vector<int> partitions;  // the class of each
    std::vector<Class> classes;
    int multiplier = 1;
    std::vector<int> x;                  // where its points are
    std::vector<std::size_t> order;      // of them from left to right
    std::vector<std::array<std::size_t, 2>> beside;  // for each point the nearest earlier one on the left and on the right
};

// From one point of the shape to the next, in whole steps.
int heightBetween(int x0, int y0, int x1, int y1, int x) {
    const int across = x1 - x0, up = y1 - y0;
    const int height = std::abs(up) * (x - x0) / across;
    return up < 0 ? y0 - height : y0 + height;
}

// 256 heights, each 140/256 decibels above the last.
const std::array<float, 256> HEIGHTS = [] {
    std::array<float, 256> heights;
    for (std::size_t i = 0; i < heights.size(); i++) {
        heights[i] = static_cast<float>(std::pow(10.0, (static_cast<double>(i) - 255) * (140.0 / 256) / 20));
    }
    return heights;
}();

// --- The rest ("residue"), and how both make a block ---

struct Residue {
    int kind = 0;
    std::size_t begin = 0, end = 0, part_size = 1;
    int class_count = 0;
    int class_book = 0;
    std::vector<std::array<int, 8>> books;  // of each class, for each of the eight passes
};
struct Mapping {
    struct Couple {
        std::size_t magnitude = 0, angle = 0;
    };
    std::vector<Couple> couples;
    std::vector<std::size_t> part_of;  // each channel's
    struct Part {
        std::size_t floor = 0, residue = 0;
    };
    std::vector<Part> parts;
};
struct Mode {
    bool is_long = false;
    std::size_t mapping = 0;
};

// --- From a spectrum to samples ---

// The inverse MDCT of one size, by way of a fast Fourier transform with a quarter of its points.
class Transform {
public:
    explicit Transform(std::size_t size) : m_half(size / 2), m_points(size / 4), m_turned(m_points), m_circle(m_points / 2), m_twist(m_points) {
        constexpr double PI = std::numbers::pi;
        const int bits = std::countr_zero(m_points);
        for (std::size_t i = 0; i < m_points; i++) {
            for (int bit = 0; bit < bits; bit++) {
                m_turned[i] |= (i >> bit & 1) << (bits - 1 - bit);
            }
            m_twist[i] = std::polar(1.0, -PI * (4.0 * static_cast<double>(i) + 1) / (4.0 * static_cast<double>(m_half)));
        }
        for (std::size_t i = 0; i < m_circle.size(); i++) {
            m_circle[i] = std::polar(1.0, -2 * PI * static_cast<double>(i) / static_cast<double>(m_points));
        }
        // It rises over half a block and falls over the other.
        m_slope.resize(m_half);
        for (std::size_t i = 0; i < m_half; i++) {
            const double part = std::sin((static_cast<double>(i) + 0.5) / static_cast<double>(m_half) * PI / 2);
            m_slope[i] = static_cast<float>(std::sin(PI / 2 * part * part));
        }
    }
    std::size_t half() const { return m_half; }
    const std::vector<float>& slope() const { return m_slope; }

    // `spectrum` has half() numbers, `out` gets twice as many.
    void run(const std::vector<float>& spectrum, std::vector<float>& out) {
        m_work.resize(m_points);
        for (std::size_t i = 0; i < m_points; i++) {
            m_work[m_turned[i]] = times({spectrum[2 * i], spectrum[m_half - 1 - 2 * i]}, m_twist[i]);
        }
        for (std::size_t width = 1; width < m_points; width *= 2) {
            const std::size_t step = m_points / (2 * width);
            for (std::size_t first = 0; first < m_points; first += 2 * width) {
                for (std::size_t i = 0; i < width; i++) {
                    const Point a = m_work[first + i], b = times(m_work[first + i + width], m_circle[i * step]);
                    m_work[first + i] = a + b;
                    m_work[first + i + width] = a - b;
                }
            }
        }
        m_cosines.resize(m_half);
        for (std::size_t i = 0; i < m_points; i++) {
            const Point point = times(m_work[i], m_twist[i]);
            m_cosines[2 * i] = point.real();
            m_cosines[m_half - 1 - 2 * i] = -point.imag();
        }
        out.resize(2 * m_half);
        for (std::size_t i = 0; i < m_points; i++) {
            out[i] = m_cosines[m_points + i];
            out[m_half - 1 - i] = -m_cosines[m_points + i];
            out[m_half + i] = -m_cosines[m_points - 1 - i];
            out[2 * m_half - 1 - i] = -m_cosines[m_points - 1 - i];
        }
    }

private:
    using Point = std::complex<float>;
    // std::complex's own looks after infinite numbers, which takes long.
    static Point times(const Point& a, const Point& b) { return {a.real() * b.real() - a.imag() * b.imag(), a.real() * b.imag() + a.imag() * b.real()}; }

    std::size_t m_half, m_points;
    std::vector<std::size_t> m_turned;
    std::vector<Point> m_circle, m_twist, m_work;
    std::vector<float> m_cosines, m_slope;
};

// --- All of it ---

class Decoder {
public:
    Decoder(std::string_view file, double most_seconds, const std::atomic<bool>* stop) : m_packets(file), m_most_seconds(most_seconds), m_stop(stop) {}

    DecodedSound run() {
        std::string packet;
        readStart(expectHeader(packet, 1));
        expectHeader(packet, 3);  // names and the like
        readSetup(expectHeader(packet, 5));
        const std::size_t most = std::min(static_cast<std::size_t>(m_most_seconds * m_sound.rate) * m_channels, MOST_SAMPLES);
        while (m_packets.next(packet)) {
            readBlock(Bits(packet));
            if (m_sound.samples.size() > most) {
                throw Broken("it lasts too long");
            }
            if (m_stop != nullptr && *m_stop) {
                throw Broken("nobody needs it any more");
            }
        }
        // The last block goes on for longer than the sound.
        if (const std::int64_t frames = m_packets.lastPosition(); frames >= 0 && static_cast<std::uint64_t>(frames) < m_sound.samples.size() / m_channels) {
            m_sound.samples.resize(static_cast<std::size_t>(frames) * m_channels);
        }
        if (m_sound.samples.empty()) {
            throw Broken("there is nothing in it");
        }
        return std::move(m_sound);
    }

private:
    std::string_view expectHeader(std::string& packet, char kind) {
        if (!m_packets.next(packet) || packet.size() < 7 || packet[0] != kind || packet.compare(1, 6, "vorbis") != 0) {
            throw Broken("it isn't Vorbis");
        }
        return std::string_view(packet).substr(7);
    }

    void readStart(std::string_view header) {
        Bits bits(header);
        const std::uint32_t version = bits.number(32);
        m_channels = bits.number(8);
        const std::uint32_t rate = bits.number(32);
        bits.number(32), bits.number(32), bits.number(32);  // how many bits a second it has
        const int small = bits.small(4), large = bits.small(4);
        if (bits.isOver() || version != 0 || m_channels == 0 || m_channels > MOST_CHANNELS_READ || rate < 1000 || rate > 200'000 || small < 6 || large > 13 || small > large) {
            throw Broken("its beginning makes no sense");
        }
        m_sound.channels = static_cast<int>(m_channels);
        m_sound.rate = static_cast<int>(rate);
        m_transforms = {Transform(std::size_t(1) << small), Transform(std::size_t(1) << large)};
        m_overlap.resize(m_channels);
        m_spectra.resize(m_channels);
        m_shapes.resize(m_channels);
    }

    void readSetup(std::string_view header) {
        Bits bits(header);
        const auto readAll = [&bits](int count, auto& list, auto readOne) {
            for (int i = 0; i < count && !bits.isOver(); i++) {
                list.push_back(readOne());
            }
        };
        std::size_t entries_left = MOST_ENTRIES, values_left = MOST_BOOK_VALUES;
        readAll(bits.small(8) + 1, m_books, [&] { return readBook(bits, entries_left, values_left); });
        for (int i = bits.small(6) + 1; i > 0; i--) {
            bits.number(16);  // never used
        }
        readAll(bits.small(6) + 1, m_floors, [&] { return readFloor(bits); });
        readAll(bits.small(6) + 1, m_residues, [&] { return readResidue(bits); });
        readAll(bits.small(6) + 1, m_mappings, [&] { return readMapping(bits); });
        readAll(bits.small(6) + 1, m_modes, [&] {
            Mode mode;
            mode.is_long = bits.bit() != 0;
            const std::uint32_t kinds = bits.number(32);
            mode.mapping = expectBelow(bits.number(8), m_mappings.size());
            if (kinds != 0) {
                throw Broken("it is of a kind that isn't known");
            }
            return mode;
        });
        if (bits.bit() == 0) {
            throw Broken("its setup is cut off");
        }
    }

    static std::size_t expectBelow(std::size_t number, std::size_t count) {
        if (number >= count) {
            throw Broken("its setup names something that isn't there");
        }
        return number;
    }

    static Book readBook(Bits& bits, std::size_t& entries_left, std::size_t& values_left) {
        if (bits.number(24) != 0x564342) {
            throw Broken("a code book is broken");
        }
        Book book;
        book.dimensions = bits.small(16);
        const std::size_t entries = bits.number(24);
        if (entries > entries_left) {
            throw Broken("its code books are too large");
        }
        entries_left -= entries;
        book.makeCodes(readLengths(bits, entries));
        readValues(bits, book, entries, values_left);
        return book;
    }

    Floor readFloor(Bits& bits) const {
        if (bits.number(16) != 1) {
            throw Broken("it is from a very old encoder, which isn't supported");
        }
        Floor floor;
        floor.partitions.resize(bits.number(5));
        std::ranges::generate(floor.partitions, [&] { return bits.small(4); });
        floor.classes.resize(floor.partitions.empty() ? 0 : static_cast<std::size_t>(std::ranges::max(floor.partitions)) + 1);
        for (Floor::Class& each : floor.classes) {
            each.dimensions = bits.small(3) + 1;
            each.bits = bits.small(2);
            each.master = each.bits > 0 ? static_cast<int>(expectBelow(bits.number(8), m_books.size())) : Book::NONE;
            for (std::size_t i = 0; i < std::size_t(1) << each.bits; i++) {
                const int book = bits.small(8) - 1;
                each.books[i] = book < 0 ? Book::NONE : static_cast<int>(expectBelow(static_cast<std::size_t>(book), m_books.size()));
            }
        }
        floor.multiplier = bits.small(2) + 1;
        const int range = bits.small(4);
        floor.x = {0, 1 << range};
        for (const int number : floor.partitions) {
            for (int i = 0; i < floor.classes[static_cast<std::size_t>(number)].dimensions; i++) {
                floor.x.push_back(bits.small(range));
            }
        }
        floor.order.resize(floor.x.size());
        std::iota(floor.order.begin(), floor.order.end(), std::size_t(0));
        std::ranges::sort(floor.order, {}, [&](std::size_t point) { return floor.x[point]; });
        if (std::ranges::adjacent_find(floor.order, {}, [&](std::size_t point) { return floor.x[point]; }) != floor.order.end()) {
            throw Broken("two points of a floor are in the same place");
        }
        floor.beside.resize(floor.x.size());
        for (std::size_t point = 2; point < floor.x.size(); point++) {
            std::size_t left = 0, right = 1;
            for (std::size_t other = 0; other < point; other++) {
                left = floor.x[other] < floor.x[point] && floor.x[other] > floor.x[left] ? other : left;
                right = floor.x[other] > floor.x[point] && floor.x[other] < floor.x[right] ? other : right;
            }
            floor.beside[point] = {left, right};
        }
        return floor;
    }

    Residue readResidue(Bits& bits) const {
        Residue residue;
        residue.kind = bits.small(16);
        residue.begin = bits.number(24);
        residue.end = bits.number(24);
        residue.part_size = bits.number(24) + 1;
        residue.class_count = bits.small(6) + 1;
        residue.class_book = static_cast<int>(expectBelow(bits.number(8), m_books.size()));
        if (residue.kind > 2 || residue.end < residue.begin || m_books[static_cast<std::size_t>(residue.class_book)].dimensions == 0) {
            throw Broken("a residue makes no sense");
        }
        std::vector<int> passes(static_cast<std::size_t>(residue.class_count));
        for (int& each : passes) {
            each = bits.small(3);
            each |= bits.bit() != 0 ? bits.small(5) << 3 : 0;
        }
        for (const int each : passes) {
            std::array<int, 8>& books = residue.books.emplace_back();
            for (std::size_t pass = 0; pass < books.size(); pass++) {
                books[pass] = (each >> pass & 1) != 0 ? static_cast<int>(expectBelow(bits.number(8), m_books.size())) : Book::NONE;
                if (books[pass] != Book::NONE && m_books[static_cast<std::size_t>(books[pass])].values.empty()) {
                    throw Broken("a residue needs a code book with values");
                }
            }
        }
        return residue;
    }

    Mapping readMapping(Bits& bits) const {
        if (bits.number(16) != 0) {
            throw Broken("it is of a kind that isn't known");
        }
        Mapping mapping;
        mapping.parts.resize(bits.bit() != 0 ? bits.number(4) + 1 : 1);
        if (bits.bit() != 0) {
            mapping.couples.resize(bits.number(8) + 1);
            const int size = bitsOf(static_cast<std::uint32_t>(m_channels) - 1);
            for (Mapping::Couple& couple : mapping.couples) {
                couple.magnitude = expectBelow(bits.number(size), m_channels);
                couple.angle = expectBelow(bits.number(size), m_channels);
                if (couple.magnitude == couple.angle) {
                    throw Broken("a channel is coupled to itself");
                }
            }
        }
        bits.number(2);
        mapping.part_of.resize(m_channels);
        if (mapping.parts.size() > 1) {
            std::ranges::generate(mapping.part_of, [&] { return expectBelow(bits.number(4), mapping.parts.size()); });
        }
        for (Mapping::Part& part : mapping.parts) {
            bits.number(8);
            part.floor = expectBelow(bits.number(8), m_floors.size());
            part.residue = expectBelow(bits.number(8), m_residues.size());
        }
        return mapping;
    }

    // --- Blocks ---

    // The heights of a floor's points; none if the channel is silent in this block.
    std::vector<int> readShape(Bits& bits, const Floor& floor) const {
        if (bits.bit() == 0) {
            return {};
        }
        constexpr int RANGES[] = {256, 128, 86, 64};
        const int range = RANGES[floor.multiplier - 1];
        const int size = bitsOf(static_cast<std::uint32_t>(range - 1));
        std::vector<int> given = {bits.small(size), bits.small(size)};
        for (const int number : floor.partitions) {
            const Floor::Class& each = floor.classes[static_cast<std::size_t>(number)];
            int choice = each.bits > 0 ? std::max(m_books[static_cast<std::size_t>(each.master)].read(bits), 0) : 0;
            for (int i = 0; i < each.dimensions; i++) {
                const int book = each.books[static_cast<std::size_t>(choice & ((1 << each.bits) - 1))];
                choice >>= each.bits;
                given.push_back(book != Book::NONE ? std::clamp(m_books[static_cast<std::size_t>(book)].read(bits), 0, range - 1) : 0);
            }
        }
        if (bits.isOver()) {
            return {};
        }
        // Each is told as how far it is from the line between those beside it. Less than 0 marks one that is on that line.
        std::vector<bool> counts(given.size(), false);
        counts[0] = counts[1] = true;
        for (std::size_t point = 2; point < given.size(); point++) {
            const auto [left, right] = floor.beside[point];
            const int expected = heightBetween(floor.x[left], given[left], floor.x[right], given[right], floor.x[point]);
            const int above = range - expected, below = expected, room = 2 * std::min(above, below);
            const int told = given[point];
            given[point] = expected;
            if (told != 0) {
                counts[left] = counts[right] = counts[point] = true;
                given[point] = told >= room ? (above > below ? told - below + expected : expected - told + above - 1) : (told % 2 != 0 ? expected - (told + 1) / 2 : expected + told / 2);
            }
        }
        for (std::size_t point = 0; point < given.size(); point++) {
            given[point] = counts[point] ? std::clamp(given[point], 0, range - 1) : -1;
        }
        return given;
    }

    static void applyShape(const Floor& floor, const std::vector<int>& heights, std::vector<float>& spectrum) {
        const int size = static_cast<int>(spectrum.size());
        int x0 = 0, y0 = heights[0] * floor.multiplier;
        const auto put = [&](int x, int y) { spectrum[static_cast<std::size_t>(x)] *= HEIGHTS[static_cast<std::size_t>(std::clamp(y, 0, 255))]; };
        for (const std::size_t point : floor.order) {
            if (point == 0 || heights[point] < 0) {
                continue;
            }
            const int x1 = floor.x[point], y1 = heights[point] * floor.multiplier;
            // As heightBetween() for every x, without a division for each.
            const int across = x1 - x0, up = y1 - y0, base = up / across, rest = std::abs(up) - std::abs(base * across), side = up < 0 ? base - 1 : base + 1;
            int y = y0, late = 0;
            for (int x = x0; x < std::min(x1, size); x++) {
                put(x, y);
                late += rest;
                y += late >= across ? side : base;
                late -= late >= across ? across : 0;
            }
            x0 = x1;
            y0 = y1;
        }
        for (int x = x0; x < size; x++) {
            put(x, y0);
        }
    }

    // One part of a spectrum. False if the packet is over: what is there by then counts.
    static bool addPart(Bits& bits, const Book& book, bool is_spread, float* out, std::size_t size) {
        const auto dimensions = static_cast<std::size_t>(book.dimensions);
        const std::size_t steps = size / dimensions;
        for (std::size_t i = 0; i < steps; i++) {
            const int entry = book.read(bits);
            if (entry == Book::NONE) {
                return false;
            }
            const float* const values = book.valuesOf(entry);
            for (std::size_t j = 0; j < dimensions; j++) {
                out[is_spread ? i + j * steps : i * dimensions + j] += values[j];
            }
        }
        return true;
    }

    // `spectra`: of the channels that aren't silent; null for the others.
    void readResidueOf(Bits& bits, const Residue& residue, std::vector<std::vector<float>*> spectra, std::size_t size) {
        std::erase(spectra, nullptr);
        if (spectra.empty()) {
            return;
        }
        const Book& class_book = m_books[static_cast<std::size_t>(residue.class_book)];
        const auto at_once = static_cast<std::size_t>(class_book.dimensions);
        const std::size_t parts = (std::min(residue.end, size) - std::min(residue.begin, size)) / residue.part_size;
        std::vector<std::vector<int>> classes(spectra.size(), std::vector<int>(parts, 0));
        for (std::size_t pass = 0; pass < 8; pass++) {
            for (std::size_t first = 0; first < parts; first += at_once) {
                for (std::size_t channel = 0; channel < spectra.size() && pass == 0; channel++) {
                    int packed = class_book.read(bits);
                    if (packed == Book::NONE) {
                        return;
                    }
                    // The last one comes first. Once nothing is left all others are 0, and with a single class all are.
                    for (std::size_t i = at_once; packed > 0 && residue.class_count > 1 && i-- > 0;) {
                        if (first + i < parts) {
                            classes[channel][first + i] = packed % residue.class_count;
                        }
                        packed /= residue.class_count;
                    }
                }
                for (std::size_t part = first; part < std::min(first + at_once, parts); part++) {
                    for (std::size_t channel = 0; channel < spectra.size(); channel++) {
                        const int book = residue.books[static_cast<std::size_t>(classes[channel][part])][pass];
                        float* const out = spectra[channel]->data() + residue.begin + part * residue.part_size;
                        if (book != Book::NONE && !addPart(bits, m_books[static_cast<std::size_t>(book)], residue.kind == 0, out, residue.part_size)) {
                            return;
                        }
                    }
                }
            }
        }
    }

    // The channels of one part of the mapping.
    void readSpectra(Bits& bits, const Residue& residue, std::span<const std::size_t> channels, const std::vector<bool>& is_silent, std::size_t size) {
        std::vector<std::vector<float>*> wanted;
        std::ranges::transform(channels, std::back_inserter(wanted), [&](std::size_t channel) { return is_silent[channel] ? nullptr : &m_spectra[channel]; });
        if (residue.kind != 2) {
            readResidueOf(bits, residue, std::move(wanted), size);
        } else if (std::ranges::any_of(wanted, [](const auto* each) { return each != nullptr; })) {
            // All channels are in one row, one number of each after the other.
            m_row.assign(size * channels.size(), 0);
            readResidueOf(bits, residue, {&m_row}, m_row.size());
            for (std::size_t i = 0; i < m_row.size(); i++) {
                m_spectra[channels[i % channels.size()]][i / channels.size()] = m_row[i];
            }
        }
    }

    void readBlock(Bits bits) {
        if (bits.bit() != 0) {
            return;  // not a block
        }
        const std::size_t number = bits.number(bitsOf(static_cast<std::uint32_t>(m_modes.size()) - 1));
        if (number >= m_modes.size() || bits.isOver()) {
            return;
        }
        const Mode& mode = m_modes[number];
        const bool was_long = mode.is_long && bits.bit() != 0;
        const bool gets_long = mode.is_long && bits.bit() != 0;
        const Mapping& mapping = m_mappings[mode.mapping];
        Transform& transform = m_transforms[mode.is_long ? 1 : 0];
        const std::size_t half = transform.half();
        for (std::size_t i = 0; i < m_channels; i++) {
            m_spectra[i].assign(half, 0);
            m_shapes[i] = readShape(bits, m_floors[mapping.parts[mapping.part_of[i]].floor]);
        }
        std::vector<bool> is_silent;
        for (const std::vector<int>& shape : m_shapes) {
            is_silent.push_back(shape.empty());
        }
        for (const Mapping::Couple& couple : mapping.couples) {
            const bool are_silent = is_silent[couple.magnitude] && is_silent[couple.angle];
            is_silent[couple.magnitude] = is_silent[couple.angle] = are_silent;
        }
        for (std::size_t part = 0; part < mapping.parts.size(); part++) {
            std::vector<std::size_t> channels;
            for (std::size_t i = 0; i < m_channels; i++) {
                if (mapping.part_of[i] == part) {
                    channels.push_back(i);
                }
            }
            if (!channels.empty()) {
                readSpectra(bits, m_residues[mapping.parts[part].residue], channels, is_silent, half);
            }
        }
        for (auto couple = mapping.couples.rbegin(); couple != mapping.couples.rend(); ++couple) {
            for (std::size_t i = 0; i < half; i++) {
                float& a = m_spectra[couple->magnitude][i];
                float& b = m_spectra[couple->angle][i];
                const float magnitude = a, angle = b;
                a = angle > 0 ? magnitude : magnitude + (magnitude > 0 ? angle : -angle);
                b = angle > 0 ? magnitude + (magnitude > 0 ? -angle : angle) : magnitude;
            }
        }
        for (std::size_t i = 0; i < m_channels; i++) {
            if (m_shapes[i].empty()) {
                std::ranges::fill(m_spectra[i], 0.0f);
            } else {
                applyShape(m_floors[mapping.parts[mapping.part_of[i]].floor], m_shapes[i], m_spectra[i]);
            }
        }
        addBlock(transform, mode.is_long && !was_long, mode.is_long && !gets_long);
    }

    // Its first half is mixed with the second half of the last one. Beside a short block a long one rises, or falls, as a short one does.
    void addBlock(Transform& transform, bool rises_short, bool falls_short) {
        const std::size_t half = transform.half(), short_half = m_transforms[0].half();
        const std::vector<float>& rise = rises_short ? m_transforms[0].slope() : transform.slope();
        const std::vector<float>& fall = falls_short ? m_transforms[0].slope() : transform.slope();
        const std::size_t rise_from = rises_short ? (half - short_half) / 2 : 0, fall_from = falls_short ? (half - short_half) / 2 : 0;
        const std::size_t before = m_overlap[0].size();
        // From the middle of the last block to the middle of this one.
        const std::size_t count = before == 0 ? 0 : (before + half) / 2;
        const std::size_t first = m_sound.samples.size();
        m_sound.samples.resize(first + count * m_channels);
        for (std::size_t channel = 0; channel < m_channels; channel++) {
            transform.run(m_spectra[channel], m_block);
            for (std::size_t i = 0; i < half; i++) {
                m_block[i] *= i < rise_from ? 0 : i < rise_from + rise.size() ? rise[i - rise_from] : 1;
                m_block[half + i] *= i < fall_from ? 1 : i < fall_from + fall.size() ? fall[fall.size() - 1 - (i - fall_from)] : 0;
            }
            std::vector<float>& overlap = m_overlap[channel];
            for (std::size_t i = 0; i < count; i++) {
                // Both begin at different places if one is longer.
                const std::ptrdiff_t in_block = static_cast<std::ptrdiff_t>(i) + (static_cast<std::ptrdiff_t>(half) - static_cast<std::ptrdiff_t>(before)) / 2;
                const float sample = (i < before ? overlap[i] : 0) + (in_block >= 0 && in_block < static_cast<std::ptrdiff_t>(half) ? m_block[static_cast<std::size_t>(in_block)] : 0);
                const float whole = std::isfinite(sample) ? std::clamp(sample * 32767, -32768.0f, 32767.0f) : 0;
                m_sound.samples[first + i * m_channels + channel] = static_cast<std::int16_t>(std::lround(whole));
            }
            overlap.assign(m_block.begin() + static_cast<std::ptrdiff_t>(half), m_block.end());
        }
    }

    Packets m_packets;
    double m_most_seconds;
    const std::atomic<bool>* m_stop;
    DecodedSound m_sound;
    std::size_t m_channels = 0;
    std::vector<Transform> m_transforms;  // for short and for long blocks
    std::vector<Book> m_books;
    std::vector<Floor> m_floors;
    std::vector<Residue> m_residues;
    std::vector<Mapping> m_mappings;
    std::vector<Mode> m_modes;
    std::vector<std::vector<float>> m_spectra, m_overlap;  // of each channel
    std::vector<std::vector<int>> m_shapes;
    std::vector<float> m_block, m_row;
};

}  // namespace

std::optional<DecodedSound> readVorbis(std::string_view file, double most_seconds, std::string& problem, const std::atomic<bool>* stop) {
    try {
        return Decoder(file, most_seconds, stop).run();
    } catch (const Broken& broken) {
        problem = broken.what();
        return std::nullopt;
    }
}
