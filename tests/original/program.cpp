#include "program.hpp"

#include <cstdio>
#include <fstream>
#include <sstream>

std::vector<u8> readFile(const std::string& path) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file) {
        throw std::runtime_error("can't open " + path);
    }
    std::vector<u8> bytes((size_t)file.tellg());
    file.seekg(0);
    file.read((char *)bytes.data(), (std::streamsize)bytes.size());
    return bytes;
}

Program::Program(const std::string& elf_path, const std::string& names_path) {
    std::vector<u8> elf = readFile(elf_path);
    auto word = [&](size_t at) { return __builtin_bswap32(*(const u32 *)&elf.at(at)); };
    auto half = [&](size_t at) { return __builtin_bswap16(*(const u16 *)&elf.at(at)); };
    // The ELF header (32-bit, big-endian): section headers' place, size and number.
    u32 headers = word(0x20);
    u32 header_size = half(0x2E);
    u32 count = half(0x30);
    constexpr u32 SECTION_PROGBITS = 1;
    constexpr u32 SECTION_SYMTAB = 2;
    constexpr u32 FIRST_ADDRESS = 0x80000400;           // the header and boot code before it aren't needed
    constexpr u32 LAST_ADDRESS = 0x80400000;
    for (u32 i = 0; i < count; i++) {
        size_t header = headers + i * header_size;
        u32 type = word(header + 4);
        u32 address = word(header + 12);
        u32 offset = word(header + 16);
        u32 size = word(header + 20);
        // .entry and .main. The assets come out of the ROM by DMA, as in the console.
        if (type == SECTION_PROGBITS && address >= FIRST_ADDRESS && address + size < LAST_ADDRESS) {
            m_sections.push_back({address, {elf.begin() + offset, elf.begin() + offset + size}});
        } else if (type == SECTION_SYMTAB) {
            u32 strings = word(headers + word(header + 24) * header_size + 16);
            for (u32 at = offset; at < offset + size; at += 16) {
                std::string name = (const char *)&elf.at(strings + word(at));
                if (!name.empty() && name.find(".NON_MATCHING") == std::string::npos && name[0] != '$'
                    && name[0] != '.' && name != "gcc2_compiled." && (word(at + 12) >> 24 & 15) < 3) {
                    m_addresses[name] = word(at + 4);
                    m_names[word(at + 4)] = name;
                }
            }
        }
    }
    // Lines like "RR_randI = 0x8001A5D8;  // comment".
    std::ifstream names(names_path);
    std::string line;
    while (std::getline(names, line)) {
        char name[128];
        u32 value;
        if (std::sscanf(line.c_str(), "%127[A-Za-z0-9_] = 0x%X;", name, &value) == 2) {
            m_addresses.try_emplace(name, value);
            m_names.try_emplace(value, name);
        }
    }
}

void Program::loadInto(Cpu& cpu) const {
    for (const Section& section : m_sections) {
        for (size_t i = 0; i < section.bytes.size(); i++) {
            cpu.write8(section.address + (u32)i, section.bytes[i]);
        }
    }
}

u32 Program::address(const std::string& name) const {
    auto found = m_addresses.find(name);
    if (found == m_addresses.end()) {
        throw Fault("no such symbol: " + name);
    }
    return found->second;
}

std::string Program::describe(u32 address) const {
    auto next = m_names.upper_bound(address);
    char text[160];
    if (next == m_names.begin()) {
        return "?";
    }
    --next;
    snprintf(text, sizeof text, "0x%08X %s+0x%X", address, next->second.c_str(), address - next->first);
    return text;
}

// The functions from begin up to end that ran, and in total how many there are.
std::vector<std::string> Program::functionsCalled(const Cpu& cpu, u32 begin, u32 end, size_t& total) const {
    std::vector<std::string> called;
    total = 0;
    for (auto it = m_names.lower_bound(begin); it != m_names.end() && it->first < end; ++it) {
        total++;
        if (cpu.was_called[(it->first & (Cpu::RAM_SIZE - 1)) >> 2]) {
            called.push_back(it->second);
        }
    }
    return called;
}
