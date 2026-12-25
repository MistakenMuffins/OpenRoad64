// Draws menus and the HUD over a race: a MenuPainter for the renderer's overlay, whose rows are the menus' layout
// units.
#pragma once

#include "letter_pictures.hpp"
#include "menu_painter.hpp"
#include "render/overlay.hpp"

class OverlayPainter : public MenuPainter {
public:
    // `scale`: pixels for each layout unit. The overlay has to have SCREEN_HEIGHT rows.
    OverlayPainter(Overlay& overlay, LetterPictures& letters, float scale) : m_overlay(overlay), m_letters(letters), m_scale(scale) {}

    void box(const SDL_FRect& rect, SDL_FColor color) override;
    void text(const std::string& text, float x, float y, const TextStyle& style) override;
    void picture(TextureId texture, const SDL_FRect& rect);

private:
    void letters(const std::vector<char>& letters, float x, float y, const TextStyle& style, const TextStyle& spacing);

    Overlay& m_overlay;
    LetterPictures& m_letters;
    float m_scale;
};
