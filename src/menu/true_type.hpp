// Reads the letters of a TrueType font (.ttf) and turns them into small pictures. Only what our own fonts need: outlines,
// widths, and one table of characters. A damaged file gives no font, or letters without a shape.
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

struct LetterShape {
    int left = 0, top = 0;  // of the picture, from the pen on the baseline; y goes down
    int width = 0, height = 0;
    std::vector<std::uint8_t> cover;  // how much of each pixel is inside the letter, row by row
};

class TrueTypeFont {
public:
    static std::optional<TrueTypeFont> read(std::vector<std::uint8_t> file);

    int glyphOf(char32_t letter) const;  // 0: the font doesn't have it
    // All in the height of a capital letter, which is 1.
    float advance(int glyph) const;
    // `size`: how many pixels a capital letter is high. `stretch` makes it wider or narrower.
    LetterShape shape(int glyph, float size, float stretch = 1) const;

private:
    struct Point {
        float x = 0, y = 0;
        bool is_on = true;  // on the outline, not beside it to bend it
    };
    using Outline = std::vector<std::vector<Point>>;  // closed lines

    struct Table {
        std::size_t start = 0, size = 0;
    };
    Table table(std::string_view name) const;
    int u8(std::size_t at) const { return at < m_file.size() ? m_file[at] : 0; }
    int u16(std::size_t at) const { return u8(at) << 8 | u8(at + 1); }
    int s16(std::size_t at) const { return static_cast<std::int16_t>(u16(at)); }
    std::size_t u32(std::size_t at) const { return static_cast<std::size_t>(u16(at)) << 16 | static_cast<std::size_t>(u16(at + 2)); }
    void addOutline(int glyph, Outline& outline, int depth) const;
    void addSimple(std::size_t at, int lines, Outline& outline) const;
    void addComposite(std::size_t at, Outline& outline, int depth) const;

    std::vector<std::uint8_t> m_file;
    Table m_letters, m_places, m_shapes, m_widths;  // cmap's subtable, loca, glyf, hmtx
    int m_glyphs = 0, m_width_count = 0;
    bool m_has_long_places = false;
    float m_capital = 1;  // the height of an H, in the font's own units
};
