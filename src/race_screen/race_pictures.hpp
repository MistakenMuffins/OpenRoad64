// The pictures and letters for what scripts draw over a race: the ROM's, or those of art/hud if the player wants the new graphics, and the mods' own.
#pragma once

#include <array>

#include "menu/game_font.hpp"
#include "menu/menu_painter.hpp"
#include "program/drawing.hpp"
#include "program/mod_models.hpp"

class RacePictures : public ScreenKnowledge {
public:
    RacePictures(const Drawing& drawing, const Settings& settings);  // both have to stay

    float textWidth(const std::string& text, const TextLook& look) const override;
    float fontSize(DrawFont font) const override;
    bool hasPictures() const override { return true; }
    std::optional<Size> pictureSize(const TextId& picture) const override;
    bool hasModel(const TextId& model) const override;
    void useModsOwn(ModModels* models) { m_mods_own = models; }  // null: there are none

    TextureId texture(const TextId& picture) const;  // nothing if there is none
    struct OriginalFont {
        BitmapFont letters;
        float capital_top = 0, capital_height = 1;  // in the original's pixels
    };
    const OriginalFont& font(const TextLook& look) const;  // not for SHARP; GAME is as ORIGINAL
    // The font of the main game's menus, for GAME. Null if the player wants the original's graphics, or it isn't there.
    const GameFont* newFont() const { return hasNewGraphics() && m_new_font.isThere() ? &m_new_font : nullptr; }

private:
    bool hasNewGraphics() const { return static_cast<GraphicsStyle>(m_settings.graphics_style) == GraphicsStyle::NEW; }
    const HudPicture* newPicture(const TextId& picture) const;  // null: the original's

    const Drawing& m_drawing;
    const Settings& m_settings;
    ModModels* m_mods_own = nullptr;
    std::array<OriginalFont, 3> m_fonts;  // small, medium, large
    GameFont m_new_font;
};
