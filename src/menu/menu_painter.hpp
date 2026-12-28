// What menus and the HUD are drawn with, in layout units: on the launcher's own window or over a race.
#pragma once
#include <SDL3/SDL.h>

#include <string>
#include <vector>

#include "mods/draw_list.hpp"
#include "vector_font.hpp"

enum class ButtonLook { PLAIN, POINTED, CHOSEN, WAITING };

struct Hint {
    std::vector<std::string> keys;  // or buttons: any of them does it
    std::string text;
};

class MenuPainter {
public:
    virtual ~MenuPainter() = default;

    virtual void box(const SDL_FRect& rect, SDL_FColor color) = 0;
    // Text with a dark outline, so it reads over any background, unless the style has none.
    virtual void text(const std::string& text, float x, float y, const TextStyle& style) = 0;

    // Until clipToAll() only what is in there is drawn.
    virtual void clipTo(const SDL_FRect& rect) = 0;
    virtual void clipToAll() = 0;
    virtual void triangles(const DrawnTriangles& triangles) = 0;
    // Without the ROM's pictures there is none, and our own letters stand in for the original's.
    virtual void picture(const DrawnPicture& /*picture*/) {}
    virtual void originalText(const DrawnText& drawn);
    // The letters of the main game's menus, with a shadow if wanted. Its size and place are in layout units.
    virtual void gameText(const DrawnText& drawn);
    // The picture behind a page of the main game. Without pictures the page is just dark.
    virtual void backdrop(const TextId& picture, float width);

    // --- Made of these ---
    // What a script drew, for a view that fills `area`.
    void drawList(const DrawList& list, const SDL_FRect& area);
    void textCentered(const std::string& text, const SDL_FRect& place, const TextStyle& style);
    void textRight(const std::string& text, float right, float y, const TextStyle& style);
    // Goes on in the next line, between words. Returns the height.
    float lines(const std::string& text, float x, float y, float width, float line_height, const TextStyle& style);
    // Behind the selected row.
    void highlight(const SDL_FRect& rect);
    // A plate whose right edge is slanted: its top reaches `slant` further than its bottom.
    void sign(const SDL_FRect& rect, float slant, SDL_FColor color);
    // Inside the place: smaller if it has to be, then in two lines, and cut off only after that.
    void textInside(const std::string& text, const SDL_FRect& place, const TextStyle& style, bool is_centered);
    // A flat button with its text in the middle.
    void choiceButton(const std::string& label, const SDL_FRect& rect, ButtonLook look);
    // What the keys or buttons do now, one after the other from the left.
    void hintLine(const std::vector<Hint>& hints, const SDL_FRect& rect);
};

float hintWidth(const Hint& hint);  // in a hintLine, with the gap behind it

// Where the buttons of all choices go, side by side, up to the right end of `row`.
std::vector<SDL_FRect> choiceRects(const std::vector<std::string>& choices, const SDL_FRect& row);

TextStyle sharpStyle(const TextLook& look);  // DrawFont::SHARP for a script

// What a script gets to know on the launcher.
class ScreenKnowledge : public DrawKnowledge {
public:
    float textWidth(const std::string& text, const TextLook& look) const override { return ::textWidth(text, sharpStyle(look)); }
    float fontSize(DrawFont) const override { return 0; }
    bool hasPictures() const override { return false; }
    std::optional<Size> pictureSize(const TextId&) const override { return std::nullopt; }
};

// Cuts a long text into lines, between words.
std::vector<std::string> linesOf(const std::string& text, const TextStyle& style, float width);
// Smaller letters for a text that is too long, but not so small that nobody can read them.
TextStyle styleThatFits(const std::string& text, float width, TextStyle style);
void removeLastLetter(std::string& text);  // which can be several bytes
// Cuts off the end of a text that is too long, such as a sound device's name.
std::string fitText(std::string text, float width, const TextStyle& style);

class MenuArt;

// With SDL's own drawing. `scale` turns layout units into pixels. Without `art` there are no pictures.
class ScreenPainter : public MenuPainter {
public:
    ScreenPainter(SDL_Renderer* renderer, float scale, MenuArt* art = nullptr) : m_renderer(renderer), m_scale(scale), m_art(art) {}
    void box(const SDL_FRect& rect, SDL_FColor color) override;
    void text(const std::string& text, float x, float y, const TextStyle& style) override;
    void clipTo(const SDL_FRect& rect) override;
    void clipToAll() override { SDL_SetRenderClipRect(m_renderer, nullptr); }
    void triangles(const DrawnTriangles& triangles) override;
    void picture(const DrawnPicture& picture) override;
    void gameText(const DrawnText& drawn) override;
    void backdrop(const TextId& picture, float width) override;

private:
    SDL_Renderer* m_renderer;
    float m_scale;
    MenuArt* m_art;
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
    void useRenderer(SDL_Renderer* renderer) { m_renderer = renderer; }
    SDL_Window* window() const override { return m_window; }
    float width() const override;
    SDL_FPoint toLayout(float mouse_x, float mouse_y) const override;
    bool setVsync(bool vsync) override { return SDL_SetRenderVSync(m_renderer, vsync ? 1 : 0); }

private:
    SDL_Window* m_window;
    SDL_Renderer* m_renderer;
};
