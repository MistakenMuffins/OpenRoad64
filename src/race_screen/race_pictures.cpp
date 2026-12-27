#include "race_pictures.hpp"

#include <algorithm>
#include <cmath>

#include "assets/asset_names.hpp"

namespace {

BitmapFont fontOf(const Drawing& drawing, FontNumber number) {
    const auto found = drawing.uploaded.fonts.find(baseId(number));
    return found != drawing.uploaded.fonts.end() ? withoutEdges(found->second) : BitmapFont();
}

}  // namespace

RacePictures::RacePictures(const Drawing& drawing) : m_drawing(drawing) {
    const BitmapFont large = fontOf(drawing, FONT_LARGE);
    m_fonts[0].letters = withLettersOf(fontOf(drawing, FONT_SMALL), large);  // it lacks some signs
    m_fonts[1].letters = withLettersOf(fontOf(drawing, FONT_MEDIUM), large);
    m_fonts[2].letters = large;
    for (OriginalFont& font : m_fonts) {
        const auto capital = font.letters.letters.find(U'H');
        if (capital != font.letters.letters.end() && capital->second.height > 0) {
            // With the half pixels that withoutEdges() took away.
            font.capital_top = capital->second.y - 0.5f;
            font.capital_height = capital->second.height + 1;
        }
    }
}

const RacePictures::OriginalFont& RacePictures::font(const TextLook& look) const {
    switch (look.font) {
        case DrawFont::ORIGINAL_SMALL: return m_fonts[0];
        case DrawFont::ORIGINAL_MEDIUM: return m_fonts[1];
        case DrawFont::ORIGINAL_LARGE: return m_fonts[2];
        default: return *std::ranges::min_element(m_fonts, {}, [&look](const OriginalFont& font) { return std::abs(font.capital_height - look.size); });
    }
}

float RacePictures::textWidth(const std::string& text, const TextLook& look) const {
    if (look.font == DrawFont::SHARP || look.font == DrawFont::GAME) {
        return ScreenKnowledge::textWidth(text, look);
    }
    const OriginalFont& used = font(look);
    return ::textWidth(used.letters, text, look.size / used.capital_height);
}

float RacePictures::fontSize(DrawFont wanted) const {
    TextLook look;
    look.font = wanted;
    return wanted == DrawFont::SHARP || wanted == DrawFont::GAME ? 0 : font(look).capital_height;
}

std::optional<DrawKnowledge::Size> RacePictures::pictureSize(const TextId& picture) const {
    const Texture* found = m_drawing.assets.sprites.find(picture);
    if (found == nullptr) {
        found = m_drawing.assets.textures.find(picture);
    }
    return found != nullptr ? std::optional(Size{static_cast<float>(found->width), static_cast<float>(found->height)}) : std::nullopt;
}

TextureId RacePictures::texture(const TextId& picture) const {
    const TextureId sprite = m_drawing.uploaded.sprite(picture);
    return sprite ? sprite : m_drawing.uploaded.texture(picture);
}
