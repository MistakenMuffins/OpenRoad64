#include "font.hpp"

#include <array>
#include <vector>

#include "asset_names.hpp"

namespace {

// Which cell of a sheet a character is in (FontGlyph in the decomp's font.c).
struct RomGlyph {
    bool is_drawn = false;  // else there is only a gap, or nothing at all
    int column = 0;
    int row = 0;
    int y_offset = 0;
    int width = 0;
    int sheet = 0;

    explicit RomGlyph(RomReader& reader) {
        is_drawn = reader.u16() != 0;
        column = reader.s16();
        row = reader.s16();
        reader.skip(2);  // always 0
        y_offset = reader.s16();
        width = reader.s8();
        sheet = reader.s8();
    }
};

struct RomFontPlace {
    std::int64_t glyphs;  // the list's place in the ROM, among the program's data
    int count;            // from FIRST_CHARACTER on
    int cell_width;
    int cell_height;
    std::vector<TextureNumber> sheets;
};

constexpr char32_t FIRST_CHARACTER = 0x1F;

RomFontPlace placeOf(RomFont font) {
    switch (font) {
        case RomFont::SMALL: return {0x9DF04, 63, 12, 12, {TEXTURE_FONT_SMALL}};
        case RomFont::MEDIUM: return {0x9DDC0, 27, 16, 16, {TEXTURE_FONT_MEDIUM}};
        case RomFont::LARGE: break;
    }
    return {0x9E1F8, 97, 16, 20, {TEXTURE_FONT_LARGE_1, TEXTURE_FONT_LARGE_2, TEXTURE_FONT_LARGE_3}};
}

}  // namespace

Font convertFont(RomBytes rom, RomFont which) {
    constexpr int MAX_CELL = 32;  // columns or rows; more than a texture can have

    const RomFontPlace place = placeOf(which);
    Font font;
    font.height = place.cell_height;
    RomReader reader(rom, place.glyphs);
    for (int i = 0; i < place.count; i++) {
        const RomGlyph stored(reader);
        if (!stored.is_drawn && (stored.width == 0 || FIRST_CHARACTER + i >= U'a')) {
            continue;  // the large font has widths for small letters, but no pictures
        }
        Glyph glyph;
        glyph.advance = stored.width;
        if (stored.is_drawn) {
            if (stored.sheet < 0 || stored.sheet >= static_cast<int>(place.sheets.size()) || stored.column < 0 || stored.column >= MAX_CELL ||
                stored.row < 0 || stored.row >= MAX_CELL) {
                throw DamagedData("a letter outside its picture");
            }
            glyph.texture = baseId(place.sheets[stored.sheet]);
            glyph.left = stored.column * place.cell_width;
            glyph.top = stored.row * place.cell_height;
            glyph.width = place.cell_width;
            glyph.height = place.cell_height;
            glyph.x_offset = stored.width - place.cell_width;  // the letters are at the right edge of their cells
            glyph.y_offset = stored.y_offset;
        }
        font.glyphs.emplace(FIRST_CHARACTER + i, std::move(glyph));
    }
    return font;
}

const Glyph* Font::find(char32_t character) const {
    auto found = glyphs.find(character);
    if (found == glyphs.end() && character >= U'a' && character <= U'z') {
        found = glyphs.find(character - U'a' + U'A');
    }
    return found == glyphs.end() ? nullptr : &found->second;
}
