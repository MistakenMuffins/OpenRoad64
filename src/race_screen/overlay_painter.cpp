#include "overlay_painter.hpp"

#include <cmath>

#include "menu_style.hpp"

namespace {
Rgba toRgba(SDL_FColor color) { return {color.r, color.g, color.b, color.a}; }
}  // namespace

void OverlayPainter::box(const SDL_FRect& rect, SDL_FColor color) { m_overlay.addRectangle(rect.x, rect.y, rect.w, rect.h, toRgba(color)); }

void OverlayPainter::picture(TextureId texture, const SDL_FRect& rect) {
    OverlayPicture picture;
    picture.texture = texture;
    picture.x = rect.x;
    picture.y = rect.y;
    picture.width = rect.w;
    picture.height = rect.h;
    m_overlay.add(picture);
}

void OverlayPainter::text(const std::string& text, float x, float y, const TextStyle& style) {
    tellTextWatcher(text, x, y, style);
    const std::vector<char> shown = lettersOf(text);
    TextStyle outline = style;
    outline.thickness += OUTLINE_WIDTH * std::min(style.height / 19, 1.0f);  // the HUD of a quarter has small letters
    outline.color = OUTLINE;
    outline.color.a = style.color.a;
    letters(shown, x, y, outline, style);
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
