#include "overlay_painter.hpp"

#include <algorithm>
#include <cmath>

#include "menu/menu_style.hpp"

namespace {
Rgba toRgba(SDL_FColor color) { return {color.r, color.g, color.b, color.a}; }
Rgba toRgba(const DrawColor& color) { return {color.red, color.green, color.blue, color.alpha}; }
}  // namespace

constexpr float SHADOW = SCREEN_HEIGHT / Overlay::ORIGINAL_ROWS;  // one of the original's pixels, whatever the text's size

void OverlayPainter::box(const SDL_FRect& rect, SDL_FColor color) { m_overlay.addRectangle(rect.x, rect.y, rect.w, rect.h, toRgba(color)); }

void OverlayPainter::picture(const DrawnPicture& drawn) {
    OverlayPicture picture;
    picture.texture = m_pictures.texture(drawn.picture);
    if (!picture.texture) {
        return;  // without one it would be a box
    }
    picture.x = drawn.rect.x;
    picture.y = drawn.rect.y;
    picture.width = drawn.rect.width;
    picture.height = drawn.rect.height;
    picture.turn = drawn.turn;
    picture.left = drawn.left;
    picture.top = drawn.top;
    picture.right = drawn.right;
    picture.bottom = drawn.bottom;
    picture.color = toRgba(drawn.color);
    m_overlay.add(picture);
}

void OverlayPainter::triangles(const DrawnTriangles& triangles) {
    const TextureId texture = triangles.picture ? m_pictures.texture(*triangles.picture) : TextureId();
    if (triangles.picture && !texture) {
        return;
    }
    std::vector<OverlayVertex> corners;
    for (const DrawnCorner& corner : triangles.corners) {
        corners.push_back({corner.x, corner.y, corner.u, corner.v, toRgba(corner.color)});
    }
    m_overlay.addTriangles(texture, corners);
}

void OverlayPainter::originalText(const DrawnText& drawn) {
    TextLook look = drawn.look;
    look.size /= SHADOW;  // fonts are chosen by the original's pixels, as when a text is measured
    const RacePictures::OriginalFont& font = m_pictures.font(look);
    const float scale = drawn.look.size / font.capital_height;
    const float top = drawn.y - font.capital_top * scale;
    tellTextWatcher(drawn.text, {drawn.x, drawn.y, textWidth(font.letters, drawn.text, scale), drawn.look.size});
    if (drawn.look.has_shadow) {
        m_overlay.addText(font.letters, drawn.text, drawn.x + SHADOW, top + SHADOW, scale, {0, 0, 0, drawn.look.color.alpha});
    }
    m_overlay.addText(font.letters, drawn.text, drawn.x, top, scale, toRgba(drawn.look.color));
}

void OverlayPainter::gameText(const DrawnText& drawn) {
    const GameFont* const font = m_pictures.newFont();
    if (font == nullptr) {
        originalText(drawn);
        return;
    }
    const float size = drawn.look.size * m_scale;
    const LetterPictures::FontSize& pictures = m_letters.get(*font, drawn.text, size);
    tellTextWatcher(drawn.text, {drawn.x, drawn.y, font->width(drawn.text, drawn.look.size), drawn.look.size});
    // As with the other letters, every one starts at a whole pixel.
    const auto draw = [&](float shift, const Rgba& color) {
        const float left = (drawn.x + shift) * m_scale, base = std::round((drawn.y + shift) * m_scale + size);
        font->forLetters(drawn.text, size, [&](const GameFont::Letter& letter, float x) {
            const LetterPictures::FontLetter& shape = pictures.letters.at(letter);
            if (shape.picture.width == 0) {
                return;  // a space
            }
            OverlayPicture picture;
            picture.texture = pictures.texture;
            picture.x = (std::round(left + x) + shape.x) / m_scale;
            picture.y = (base + shape.y) / m_scale;
            picture.width = shape.picture.width / m_scale;
            picture.height = shape.picture.height / m_scale;
            picture.left = shape.picture.left;
            picture.top = shape.picture.top;
            picture.right = shape.picture.right;
            picture.bottom = shape.picture.bottom;
            picture.color = color;
            picture.colors = PictureColors::SHAPE;
            m_overlay.add(picture);
        });
    };
    if (drawn.look.has_shadow) {
        draw(SHADOW, {0, 0, 0, drawn.look.color.alpha});
    }
    draw(0, toRgba(drawn.look.color));
}

void OverlayPainter::text(const std::string& text, float x, float y, const TextStyle& style) {
    tellTextWatcher(text, x, y, style);
    const std::vector<char> shown = lettersOf(text);
    if (style.has_outline) {
        TextStyle outline = style;
        outline.thickness += OUTLINE_WIDTH * std::min(style.height / 19, 1.0f);  // the HUD of a quarter has small letters
        outline.color = OUTLINE;
        outline.color.a = style.color.a;
        letters(shown, x, y, outline, style);
    }
    letters(shown, x, y, style, style);
}

// Every letter starts at a whole pixel: then the texture's pixels are the screen's.
void OverlayPainter::letters(const std::vector<char>& letters, float x, float y, const TextStyle& style, const TextStyle& spacing) {
    const LetterPictures::Size& size = m_letters.get(style, m_scale);
    float pen = x;
    for (const char letter : letters) {
        if (letter != ' ') {
            const LetterPictures::Letter& shape = size.letters[static_cast<unsigned char>(letter)];
            OverlayPicture picture;
            picture.texture = size.texture;
            picture.x = (std::round(pen * m_scale) - size.margin) / m_scale;
            picture.y = (std::round(y * m_scale) - size.margin) / m_scale;
            picture.width = shape.width / m_scale;
            picture.height = shape.height / m_scale;
            picture.left = shape.left;
            picture.top = shape.top;
            picture.right = shape.right;
            picture.bottom = shape.bottom;
            picture.color = toRgba(style.color);
            picture.colors = PictureColors::SHAPE;
            m_overlay.add(picture);
        }
        pen += letterAdvance(letter, spacing);
    }
}
