// One window of a race, which shows one player or a split screen.
#pragma once
#include <SDL3/SDL.h>

#include <string>

#include "menu_painter.hpp"
#include "overlay_painter.hpp"
#include "render/renderer.hpp"

class RaceWindow : public MenuPlace {
public:
    RaceWindow(Renderer& renderer, LetterPictures& letters, const std::string& title, const SDL_Rect& place, bool vsync);
    ~RaceWindow() override;
    RaceWindow(const RaceWindow&) = delete;
    RaceWindow& operator=(const RaceWindow&) = delete;

    bool isOpen() const { return m_id != WindowId{}; }
    WindowId id() const { return m_id; }

    // Begins a new picture of that size in pixels; without one, of the window's.
    OverlayPainter begin(int width = 0, int height = 0);
    const Overlay& overlay() const { return m_overlay; }

    // The menus' MenuPlace is the picture in the window, which has bars at its sides with 4:3.
    SDL_Window* window() const override { return m_window; }
    float width() const override { return m_width; }
    SDL_FPoint toLayout(float mouse_x, float mouse_y) const override;
    bool setVsync(bool vsync) override;

private:
    Renderer& m_renderer;
    LetterPictures& m_letters;
    SDL_Window* m_window = nullptr;
    WindowId m_id;
    Overlay m_overlay;
    float m_width = 1440;  // of the last picture, in layout units
};
