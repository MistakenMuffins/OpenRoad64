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

RacePictures::RacePictures(const Drawing& drawing, const Settings& settings) : m_drawing(drawing), m_settings(settings), m_new_font(artFolder() + "/fonts") {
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
    if (look.font == DrawFont::SHARP) {
        return ScreenKnowledge::textWidth(text, look);
    }
    if (const GameFont* const new_font = look.font == DrawFont::GAME ? newFont() : nullptr) {
        return new_font->width(text, look.size);
    }
    const OriginalFont& used = font(look);
    return ::textWidth(used.letters, text, look.size / used.capital_height);
}

float RacePictures::fontSize(DrawFont wanted) const {
    TextLook look;
    look.font = wanted == DrawFont::GAME ? DrawFont::ORIGINAL_LARGE : wanted;
    return wanted == DrawFont::SHARP ? 0 : font(look).capital_height;
}

const HudPicture* RacePictures::newPicture(const TextId& picture) const {
    const auto found = m_drawing.hud_pictures.find(picture);
    return hasNewGraphics() && found != m_drawing.hud_pictures.end() ? &found->second : nullptr;
}

// A new picture is as large as the one it replaces, however many pixels it has.
std::optional<DrawKnowledge::Size> RacePictures::pictureSize(const TextId& picture) const {
    const Texture* found = m_drawing.assets.sprites.find(picture);
    if (found == nullptr) {
        found = m_drawing.assets.textures.find(picture);
    }
    if (found != nullptr) {
        return Size{static_cast<float>(found->width), static_cast<float>(found->height)};
    }
    if (const HudPicture* const added = newPicture(picture)) {
        return Size{added->width, added->height};
    }
    const ModModels::Picture* const own = m_mods_own != nullptr ? m_mods_own->picture(picture) : nullptr;
    return own != nullptr ? std::optional(Size{own->width, own->height}) : std::nullopt;
}

bool RacePictures::hasModel(const TextId& model) const {
    return m_drawing.assets.models.find(model) != nullptr || (m_mods_own != nullptr && m_mods_own->hasModel(model));
}

TextureId RacePictures::texture(const TextId& picture) const {
    if (const HudPicture* const found = newPicture(picture)) {
        return found->texture;
    }
    const TextureId sprite = m_drawing.uploaded.sprite(picture);
    if (const TextureId found = sprite ? sprite : m_drawing.uploaded.texture(picture)) {
        return found;
    }
    const ModModels::Picture* const own = m_mods_own != nullptr ? m_mods_own->picture(picture) : nullptr;
    return own != nullptr ? own->texture : TextureId();
}
