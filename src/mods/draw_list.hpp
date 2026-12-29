// What a script draws: plain data, so it can be thrown away if the script fails halfway, looked at by a test, and drawn by
// whatever draws the picture (src/draw_list_painter.hpp). All of it is in the units of the view it was made for: x goes
// right, y down, from its top left corner.
#pragma once

#include <array>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "core/text_id.hpp"

constexpr float VIEW_HEIGHT = 240;  // of every view, in its own units: as many as the original's screen has rows

struct DrawColor {
    float red = 1, green = 1, blue = 1, alpha = 1;
    bool operator==(const DrawColor&) const = default;
};

struct DrawRect {
    float x = 0, y = 0, width = 0, height = 0;
    bool operator==(const DrawRect&) const = default;
};

// SHARP is the launcher's own lettering, GAME that of the main game's menus (as ORIGINAL during a race). The others are the
// original's, from the player's ROM; ORIGINAL is the one of them that comes nearest to the size wanted.
enum class DrawFont { SHARP, GAME, ORIGINAL, ORIGINAL_SMALL, ORIGINAL_MEDIUM, ORIGINAL_LARGE };
constexpr int DRAW_FONT_COUNT = 6;

struct TextLook {
    float size = 10;  // how high a capital letter is
    DrawColor color;
    DrawFont font = DrawFont::SHARP;
    bool has_shadow = false;  // a black copy below, as the original has it. SHARP always has a dark edge instead
};

struct DrawnBox {
    DrawRect rect;
    DrawColor color;
};
struct DrawnText {
    std::string text;
    float x = 0, y = 0;  // the top left corner of a capital letter
    TextLook look;
};
struct DrawnPicture {
    TextId picture;
    DrawRect rect;
    float turn = 0;                                  // around its middle, in radians, clockwise
    float left = 0, top = 0, right = 1, bottom = 1;  // the part of the picture; swapped ones mirror it
    DrawColor color;                                 // times the picture's
    int rider = 0;                                   // who sits on it, if it is a bike: from 1, as in the menus; 0: nobody
};
struct DrawnCorner {
    float x = 0, y = 0;
    float u = 0, v = 0;  // in the picture, 0 to 1
    DrawColor color;
};
struct DrawnTriangles {
    std::optional<TextId> picture;
    std::vector<DrawnCorner> corners;  // three for each
};
// From here on only what is inside is drawn; nothing: all of the view.
struct DrawnClip {
    std::optional<DrawRect> rect;
};

using DrawList = std::vector<std::variant<DrawnBox, DrawnText, DrawnPicture, DrawnTriangles, DrawnClip>>;

// What a script may ask about before it draws.
class DrawKnowledge {
public:
    virtual ~DrawKnowledge() = default;
    virtual float textWidth(const std::string& text, const TextLook& look) const = 0;
    // How high a font's capital letters are in the original's pixels. SHARP has no size of its own: 0.
    virtual float fontSize(DrawFont font) const = 0;
    // The pictures come from the ROM: there are none before the main menu has been open.
    virtual bool hasPictures() const = 0;
    struct Size {
        float width = 0, height = 0;
    };
    virtual std::optional<Size> pictureSize(const TextId& picture) const = 0;  // in the original's pixels
    virtual bool hasModel(const TextId&) const { return false; }  // to be drawn in the world: only during a race
};
