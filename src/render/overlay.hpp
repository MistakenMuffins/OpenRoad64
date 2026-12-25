// Flat pictures and text on top of the views: menus, speedometer, messages.
#pragma once

#include <cstdint>
#include <map>
#include <string_view>
#include <vector>

#include "scene.hpp"

struct OverlayPicture {
    TextureId texture;        // none: just the colour
    float x = 0, y = 0;       // top left corner
    float width = 0, height = 0;
    float turn = 0;           // around its middle, in radians, clockwise
    float left = 0, top = 0, right = 1, bottom = 1;  // the part of the texture; swapped ones mirror it
    Rgba color;
    Rgba second_color;
    PictureColors colors = PictureColors::TINTED;
};

struct OverlayVertex {
    float x = 0, y = 0;
    float u = 0, v = 0;
    Rgba color;
};

// Letters in textures. The game or a mod fills it; the renderer has no letters of its own.
struct BitmapFont {
    struct Letter {
        TextureId texture;     // none for a gap, such as the space
        float left = 0, top = 0, right = 0, bottom = 0;  // in the texture, 0 to 1
        float width = 0, height = 0;
        float x = 0, y = 0;    // from the pen to its top left corner
        float advance = 0;     // to the next letter
    };
    float line_height = 16;
    std::map<char32_t, Letter> letters;
    char32_t unknown = U'?';  // shown for what isn't there
};

// Drawn in the order of adding. x goes right, y down from the picture's top left corner. The picture
// is `rows` high, and as wide as its shape makes it: 320 for 4:3 and 240 rows.
class Overlay {
public:
    static constexpr float ORIGINAL_ROWS = 240;
    float rows = ORIGINAL_ROWS;
    double seconds = 0;  // for animated textures

    void clear();
    void add(const OverlayPicture& picture);
    void addRectangle(float x, float y, float width, float height, Rgba color);
    // Three for each triangle.
    void addTriangles(TextureId texture, const std::vector<OverlayVertex>& corners);
    // x, y is the top left corner of UTF-8 text; '\n' starts a new line. For the shadow under the
    // original's letters, add the text twice, first in black and one unit further down and right.
    void addText(const BitmapFont& font, std::string_view text, float x, float y, float scale, Rgba color);

    // Until the next call, only what is inside this rectangle is drawn.
    void clipTo(float x, float y, float width, float height);
    void clipToAll();

    // --- For the renderer ---
    struct Corner {
        float x, y, u, v;
        Rgba color, second_color;
        PictureColors colors;
    };
    // Corners with the same texture and clip rectangle.
    struct Batch {
        TextureId texture;
        bool is_clipped = false;
        float clip_x = 0, clip_y = 0, clip_width = 0, clip_height = 0;
        std::uint32_t first_index = 0;
        std::uint32_t index_count = 0;
    };
    const std::vector<Corner>& corners() const { return m_corners; }
    const std::vector<std::uint32_t>& indices() const { return m_indices; }
    const std::vector<Batch>& batches() const { return m_batches; }

private:
    Batch& batchFor(TextureId texture);

    std::vector<Corner> m_corners;
    std::vector<std::uint32_t> m_indices;
    std::vector<Batch> m_batches;
    Batch m_clip;  // the clip rectangle for new batches
};

// The letters stand side by side in the original's pictures. Made larger, each would show the edge of its neighbour, so
// this leaves half a pixel off all around; there is nothing in it.
BitmapFont withoutEdges(BitmapFont font);
// `font` with the signs that only `other` has, made as small as its own.
BitmapFont withLettersOf(BitmapFont font, const BitmapFont& other);

float textWidth(const BitmapFont& font, std::string_view text, float scale);
