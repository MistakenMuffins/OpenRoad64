#include "credits.hpp"

namespace {

// s_credits in the decomp's src/menu/frontend.c.
constexpr std::int64_t DATA_ADDRESS = 0x7FFFF400;
constexpr std::int64_t CREDITS = 0x8009E2C8 - DATA_ADDRESS;
constexpr int MOST_LINES = 1000;
constexpr std::size_t LONGEST_TEXT = 64;
constexpr int FONT_LARGE = 3;
constexpr float WHOLE_GAP = 127;

std::string textAt(RomBytes rom, std::uint32_t address) { return RomReader(rom, address - DATA_ADDRESS).text(LONGEST_TEXT); }

}  // namespace

std::vector<CreditLine> convertCredits(RomBytes rom) {
    std::vector<CreditLine> lines;
    RomReader reader(rom, CREDITS);
    for (int i = 0; i < MOST_LINES; i++) {
        const std::uint32_t left = reader.u32();
        const std::uint32_t right = reader.u32();
        CreditLine line;
        line.is_large = reader.u16() == FONT_LARGE;
        line.is_heading = reader.u8() != 0;
        line.gap = static_cast<float>(reader.s8()) / WHOLE_GAP;
        if (left == 0) {
            return lines;
        }
        line.left = textAt(rom, left);
        line.right = textAt(rom, right);
        lines.push_back(std::move(line));
    }
    throw DamagedData("credits without an end");
}
