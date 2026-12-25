// One window of a race, which shows one player or a split screen. It is either a new one, or the program's own.
#pragma once
#include <SDL3/SDL.h>

#include <optional>
#include <string>

#include "menu/menu_painter.hpp"
#include "overlay_painter.hpp"
#include "render/renderer.hpp"

class RaceWindow : public MenuPlace {
public:
    struct Options {
        std::string title;
        std::optional<SDL_Rect> place;  // without one the program's window stays where it is
        bool vsync = true;
    };
    // With `existing` it draws in that window, and afterwards gives it back as it was. Nothing else may draw in it.
    RaceWindow(Renderer& renderer, LetterPictures& letters, const RacePictures& pictures, const Options& options, SDL_Window* existing = nullptr);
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
    void moveExisting(const SDL_Rect& place);

    // How the program's window was before it was moved.
    struct Before {
        std::string title;
        SDL_Rect place;
        bool is_fullscreen;
        bool is_maximized;
    };

    Renderer& m_renderer;
    LetterPictures& m_letters;
    const RacePictures& m_pictures;
    SDL_Window* m_window = nullptr;
    bool m_is_new = true;
    std::optional<Before> m_before;
    WindowId m_id;
    Overlay m_overlay;
    float m_width = 1440;  // of the last picture, in layout units
};
