// What menus are drawn with: boxes and text in layout units, on the launcher's own window or over a race.
#pragma once
#include <SDL3/SDL.h>

#include <string>
#include <vector>

#include "vector_font.hpp"

class MenuPainter {
public:
    virtual ~MenuPainter() = default;

    virtual void box(const SDL_FRect& rect, SDL_FColor color) = 0;
    // Text with a dark outline, so it reads over any background.
    virtual void text(const std::string& text, float x, float y, const TextStyle& style) = 0;

    // --- Made of these ---
    void textCentered(const std::string& text, const SDL_FRect& place, const TextStyle& style);
    void textRight(const std::string& text, float right, float y, const TextStyle& style);
    // Goes on in the next line, between words. Returns the height.
    float lines(const std::string& text, float x, float y, float width, float line_height, const TextStyle& style);
    // Behind the selected row.
    void highlight(const SDL_FRect& rect);
};

// Cuts a long text into lines, between words.
std::vector<std::string> linesOf(const std::string& text, const TextStyle& style, float width);
// Cuts off the end of a text that is too long, such as a sound device's name.
std::string fitText(std::string text, float width, const TextStyle& style);

// With SDL's own drawing. `scale` turns layout units into pixels.
class ScreenPainter : public MenuPainter {
public:
    ScreenPainter(SDL_Renderer* renderer, float scale) : m_renderer(renderer), m_scale(scale) {}
    void box(const SDL_FRect& rect, SDL_FColor color) override;
    void text(const std::string& text, float x, float y, const TextStyle& style) override;

private:
    SDL_Renderer* m_renderer;
    float m_scale;
};

// Where a menu is shown.
class MenuPlace {
public:
    virtual ~MenuPlace() = default;
    virtual SDL_Window* window() const = 0;
    virtual float width() const = 0;  // in layout units; the height is SCREEN_HEIGHT
    // Mouse positions come in window coordinates, not pixels.
    virtual SDL_FPoint toLayout(float mouse_x, float mouse_y) const = 0;
    virtual bool setVsync(bool vsync) = 0;  // false if that can't be changed here
};

// All of a window that SDL draws.
class WindowPlace : public MenuPlace {
public:
    WindowPlace(SDL_Window* window, SDL_Renderer* renderer) : m_window(window), m_renderer(renderer) {}
    SDL_Window* window() const override { return m_window; }
    float width() const override;
    SDL_FPoint toLayout(float mouse_x, float mouse_y) const override;
    bool setVsync(bool vsync) override { return SDL_SetRenderVSync(m_renderer, vsync ? 1 : 0); }

private:
    SDL_Window* m_window;
    SDL_Renderer* m_renderer;
};
