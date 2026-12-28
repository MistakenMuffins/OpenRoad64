#include "mods/mod_archive.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <set>

namespace {

constexpr std::uint32_t FILE_MARK = 0x04034b50, ENTRY_MARK = 0x02014b50, END_MARK = 0x06054b50;
constexpr std::size_t FILE_BYTES = 30, ENTRY_BYTES = 46, END_BYTES = 22;
constexpr std::size_t LONGEST_COMMENT = 65535;
constexpr std::uint16_t VERSION = 20, UTF8_NAMES = 1 << 11, ENCRYPTED = 1;
constexpr std::uint16_t FIRST_DAY = 1 << 5 | 1;  // 1 January 1980: a real date would make each file another one
constexpr std::uint32_t LINK = 0120000, KIND_OF_FILE = 0170000;  // in the upper half of an entry's attributes

std::uint32_t crc32(std::string_view data) {
    static const auto s_table = [] {
        std::array<std::uint32_t, 256> table{};
        for (std::uint32_t i = 0; i < table.size(); i++) {
            std::uint32_t value = i;
            for (int bit = 0; bit < 8; bit++) {
                value = value >> 1 ^ (value & 1 ? 0xEDB88320u : 0);
            }
            table[i] = value;
        }
        return table;
    }();
    std::uint32_t sum = ~0u;
    for (const char byte : data) {
        sum = sum >> 8 ^ s_table[(sum ^ static_cast<std::uint8_t>(byte)) & 0xFF];
    }
    return ~sum;
}

// Lowest byte first, as in the whole format.
void put(std::string& out, std::uint32_t value, int bytes) {
    for (int i = 0; i < bytes; i++) {
        out += static_cast<char>(value >> (8 * i));
    }
}

// The place has to be inside.
std::uint32_t numberAt(std::string_view data, std::size_t place, int bytes) {
    std::uint32_t value = 0;
    for (int i = 0; i < bytes; i++) {
        value |= static_cast<std::uint32_t>(static_cast<std::uint8_t>(data[place + static_cast<std::size_t>(i)])) << (8 * i);
    }
    return value;
}

// What both the file's own header and its entry in the list say.
void putStart(std::string& out, std::string_view name, std::string_view contents) {
    put(out, VERSION, 2);
    put(out, UTF8_NAMES, 2);
    put(out, 0, 2);  // not compressed
    put(out, 0, 2);
    put(out, FIRST_DAY, 2);
    put(out, crc32(contents), 4);
    put(out, static_cast<std::uint32_t>(contents.size()), 4);
    put(out, static_cast<std::uint32_t>(contents.size()), 4);
    put(out, static_cast<std::uint32_t>(name.size()), 2);
    put(out, 0, 2);
}

bool leadsOut(std::string_view name) {
    if (name.empty() || name.front() == '/' || name.find_first_of(std::string_view("\\:\0", 3)) != std::string_view::npos) {
        return true;
    }
    for (std::size_t start = 0; start <= name.size();) {
        const std::size_t end = std::min(name.find('/', start), name.size());
        const std::string_view part = name.substr(start, end - start);
        if (part == ".." || part == ".") {
            return true;
        }
        start = end + 1;
    }
    return false;
}

std::optional<std::size_t> findEnd(std::string_view data) {
    if (data.size() < END_BYTES) {
        return std::nullopt;
    }
    const std::size_t last = data.size() - END_BYTES;
    for (std::size_t back = 0; back <= std::min(last, LONGEST_COMMENT); back++) {
        if (numberAt(data, last - back, 4) == END_MARK && numberAt(data, last - back + 20, 2) == back) {
            return last - back;
        }
    }
    return std::nullopt;
}

}  // namespace

std::string writeArchive(const std::map<std::string, std::string>& files) {
    std::string out, entries;
    for (const auto& [name, contents] : files) {
        put(entries, ENTRY_MARK, 4);
        put(entries, VERSION, 2);
        putStart(entries, name, contents);
        put(entries, 0, 2 + 2 + 2);
        put(entries, 0, 4);
        put(entries, static_cast<std::uint32_t>(out.size()), 4);
        entries += name;
        put(out, FILE_MARK, 4);
        putStart(out, name, contents);
        out += name;
        out += contents;
    }
    const std::size_t entries_at = out.size();
    out += entries;
    put(out, END_MARK, 4);
    put(out, 0, 4);
    put(out, static_cast<std::uint32_t>(files.size()), 2);
    put(out, static_cast<std::uint32_t>(files.size()), 2);
    put(out, static_cast<std::uint32_t>(entries.size()), 4);
    put(out, static_cast<std::uint32_t>(entries_at), 4);
    put(out, 0, 2);
    return out;
}

std::optional<std::vector<ArchiveFile>> readArchive(std::string_view data, std::string& problem) {
    const auto fail = [&problem](std::string why) {
        problem = std::move(why);
        return std::nullopt;
    };
    const std::optional<std::size_t> end = findEnd(data);
    if (!end) {
        return fail("isn't a ZIP file, or is cut off");
    }
    const std::uint32_t count = numberAt(data, *end + 10, 2);
    const std::size_t entries_size = numberAt(data, *end + 12, 4), entries_at = numberAt(data, *end + 16, 4);
    if (numberAt(data, *end + 4, 4) != 0 || numberAt(data, *end + 8, 2) != count || entries_at > *end || entries_size != *end - entries_at) {
        return fail("is damaged, or in several parts");
    }
    std::vector<ArchiveFile> files;
    std::set<std::string> names;
    std::size_t at = entries_at, bytes = 0;
    for (std::uint32_t i = 0; i < count; i++) {
        if (*end - at < ENTRY_BYTES || numberAt(data, at, 4) != ENTRY_MARK) {
            return fail("is damaged");
        }
        const std::uint32_t flags = numberAt(data, at + 8, 2), method = numberAt(data, at + 10, 2), sum = numberAt(data, at + 16, 4);
        const std::size_t packed_size = numberAt(data, at + 20, 4), size = numberAt(data, at + 24, 4);
        const std::size_t name_size = numberAt(data, at + 28, 2), more = std::size_t{numberAt(data, at + 30, 2)} + numberAt(data, at + 32, 2);
        const std::uint32_t attributes = numberAt(data, at + 38, 4) >> 16;
        const std::size_t file_at = numberAt(data, at + 42, 4);
        if (*end - at - ENTRY_BYTES < name_size + more) {
            return fail("is damaged");
        }
        const std::string name(data.substr(at + ENTRY_BYTES, name_size));
        at += ENTRY_BYTES + name_size + more;
        if (leadsOut(name)) {
            return fail("has a file whose name leads out of it");
        }
        if (!names.insert(name).second) {
            return fail("has two files " + name);
        }
        if ((attributes & KIND_OF_FILE) == LINK) {
            return fail("has a link: " + name);
        }
        if ((flags & ENCRYPTED) != 0) {
            return fail("needs a password");
        }
        if (method != 0 || packed_size != size) {
            return fail("is compressed. Pack it with the launcher, or with the compression set to \"store\"");
        }
        if (entries_at < FILE_BYTES || file_at > entries_at - FILE_BYTES || numberAt(data, file_at, 4) != FILE_MARK) {
            return fail("is damaged");
        }
        const std::size_t start = file_at + FILE_BYTES + numberAt(data, file_at + 26, 2) + numberAt(data, file_at + 28, 2);
        bytes += size;
        if (start > entries_at || size > entries_at - start || bytes > data.size()) {
            return fail("is damaged");
        }
        const std::string_view contents = data.substr(start, size);
        if (data.substr(file_at + FILE_BYTES, numberAt(data, file_at + 26, 2)) != name || crc32(contents) != sum) {
            return fail("is damaged: " + name + " isn't what it was");
        }
        if (name.back() != '/') {  // else a folder
            files.push_back({name, contents});
        }
    }
    return files;
}
