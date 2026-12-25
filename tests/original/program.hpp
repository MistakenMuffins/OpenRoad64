// The decomp's compiled game: loads the code and data out of its ELF file, and knows every symbol's address.
#pragma once

#include "cpu.hpp"

#include <map>
#include <unordered_map>

class Program {
public:
    // names_path: the decomp's symbols/names.txt, which also has the static variables that the ELF doesn't name.
    Program(const std::string& elf_path, const std::string& names_path);

    void loadInto(Cpu& cpu) const;
    u32 address(const std::string& name) const;         // throws a Fault if there is no such symbol
    std::string describe(u32 address) const;            // "RR_gameFrame+0x1C"
    std::vector<std::string> functionsCalled(const Cpu& cpu, u32 begin, u32 end, size_t& total) const;

private:
    struct Section {
        u32 address;
        std::vector<u8> bytes;
    };

    std::vector<Section> m_sections;
    std::unordered_map<std::string, u32> m_addresses;
    std::map<u32, std::string> m_names;                 // by address
};

std::vector<u8> readFile(const std::string& path);
