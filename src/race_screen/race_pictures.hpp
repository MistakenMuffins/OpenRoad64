// The ROM's pictures and letters, for what scripts draw over a race.
#pragma once

#include <array>

#include "menu/menu_painter.hpp"
#include "program/drawing.hpp"

class RacePictures : public ScreenKnowledge {
public:
    explicit RacePictures(const Drawing& drawing);  // has to stay

    float textWidth(const std::string& text, const TextLook& look) const override;
    float fontSize(DrawFont font) const override;
    bool hasPictures() const override { return true; }
    std::optional<Size> pictureSize(const TextId& picture) const override;

    TextureId texture(const TextId& picture) const;  // nothing if there is none
    struct OriginalFont {
        BitmapFont letters;
        float capital_top = 0, capital_height = 1;  // in the original's pixels
    };
    const OriginalFont& font(const TextLook& look) const;  // not for SHARP or GAME

private:
    const Drawing& m_drawing;
    std::array<OriginalFont, 3> m_fonts;  // small, medium, large
};
