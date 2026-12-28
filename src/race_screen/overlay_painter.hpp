// Draws menus and the HUD over a race: a MenuPainter for the renderer's overlay, whose rows are the menus' layout
// units.
#pragma once

#include "letter_pictures.hpp"
#include "menu/menu_painter.hpp"
#include "race_pictures.hpp"
#include "render/overlay.hpp"

class OverlayPainter : public MenuPainter {
public:
    // `scale`: pixels for each layout unit. The overlay has to have SCREEN_HEIGHT rows.
    OverlayPainter(Overlay& overlay, LetterPictures& letters, const RacePictures& pictures, float scale)
        : m_overlay(overlay), m_letters(letters), m_pictures(pictures), m_scale(scale) {}

    void box(const SDL_FRect& rect, SDL_FColor color) override;
    void text(const std::string& text, float x, float y, const TextStyle& style) override;
    void clipTo(const SDL_FRect& rect) override { m_overlay.clipTo(rect.x, rect.y, rect.w, rect.h); }
    void clipToAll() override { m_overlay.clipToAll(); }
    void triangles(const DrawnTriangles& triangles) override;
    void picture(const DrawnPicture& drawn) override;
    void originalText(const DrawnText& drawn) override;
    void gameText(const DrawnText& drawn) override { originalText(drawn); }  // over a race the original's own letters

private:
    void letters(const std::vector<char>& letters, float x, float y, const TextStyle& style, const TextStyle& spacing);

    Overlay& m_overlay;
    LetterPictures& m_letters;
    const RacePictures& m_pictures;
    float m_scale;
};
