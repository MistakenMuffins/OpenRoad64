// Letters: where each character is in the pictures of the original's fonts, and how wide.
//
// To draw one: put its rectangle of the texture at the pen's place plus x_offset and y_offset, with y
// down and one pixel of the picture as one pixel of the N64's 320 x 240, then move the pen on by
// `advance`. The pictures are white; the original gives them their colour and often a black copy
// one pixel further down and right as a shadow.
#pragma once

#include <map>

#include "core/text_id.hpp"
#include "rom_data.hpp"

struct Glyph {
    TextId texture;  // names nothing for a gap, such as the space
    int left = 0, top = 0, width = 0, height = 0;  // the rectangle, in pixels of the texture
    int x_offset = 0, y_offset = 0;
    int advance = 0;
};

struct Font {
    int height = 0;  // of all characters
    std::map<char32_t, Glyph> glyphs;

    // The glyph of a character. A small letter that the font doesn't have gives the capital, as in the
    // original. Null if there is neither.
    const Glyph* find(char32_t character) const;
};

enum class RomFont { SMALL, MEDIUM, LARGE };

// Throws DamagedData.
Font convertFont(RomBytes rom, RomFont which);
