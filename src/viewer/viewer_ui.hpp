// What the viewer's pages are drawn with: text in the game's own letters, menu rows, and a box to
// type in. Positions are in the overlay's units: a page is 360 high, or higher if it is narrow.
#pragma once

#include <SDL3/SDL.h>

#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "program/drawing.hpp"
#include "render/overlay.hpp"

constexpr float PAGE_HEIGHT = 360;
constexpr float PAGE_MIN_WIDTH = 480;  // what 4:3 gives
constexpr float PANEL_WIDTH = 190;     // the menu on the left; right of it is the picture
constexpr float ROW_HEIGHT = 14;
constexpr float LINE_HEIGHT = 13;

// How large a page is in a window of this shape.
SDL_FPoint pageSize(int window_width, int window_height);

bool isIn(const SDL_FRect& rect, SDL_FPoint point);

// The game's fonts. They only have capitals.
class ViewerText {
public:
    explicit ViewerText(const Drawing& drawing);

    // With a shadow. Text wider than max_width is drawn smaller. Returns how wide it became.
    float add(Overlay& overlay, const BitmapFont& font, std::string_view text, float x, float y, SDL_FColor color, float max_width) const;
    void addCentered(Overlay& overlay, const BitmapFont& font, std::string_view text, const SDL_FRect& place, SDL_FColor color) const;
    // Goes on in the next line. Returns the height.
    float addLines(Overlay& overlay, std::string_view text, float x, float y, SDL_FColor color, float width) const;
    int countLines(std::string_view text, float width) const { return static_cast<int>(wrap(text, width).size()); }

    BitmapFont small;
    BitmapFont large;

private:
    std::vector<std::string> wrap(std::string_view text, float width) const;
};

void addBox(Overlay& overlay, const SDL_FRect& rect, SDL_FColor color);
void addFrame(Overlay& overlay, const SDL_FRect& rect, SDL_FColor color);  // only its edges

// One line of a page's menu, as in the settings.
struct ViewerRow {
    std::string label;
    std::string value;
    std::function<void(int direction)> change;  // -1 back, 1 on; none: it can't be used now
    bool has_choices = true;                    // else it is a button
};

// Typing with the keyboard, or with the letters on the screen by mouse and gamepad.
class TextEntry {
public:
    struct Options {
        std::string title;
        std::string text;     // to start with
        std::string letters;  // that can be typed; capitals only
        // Told after every change. Returns what is wrong with the text, or nothing.
        std::function<std::string(const std::string& text)> changed;
        std::function<void(const std::string& text)> save;  // only called if nothing is wrong
    };

    explicit TextEntry(Options options);

    void type(std::string_view text);
    void erase();
    void save();
    void cancel();
    void moveKey(int across, int down);  // the selected key on the screen
    void pressKey();
    bool pointAt(SDL_FPoint mouse, const SDL_FRect& area);  // whether that is a key

    bool isDone() const { return m_is_done; }
    const std::string& text() const { return m_text; }
    const std::string& problem() const { return m_problem; }
    void draw(Overlay& overlay, const ViewerText& font, const SDL_FRect& area, bool shows_selected) const;

    // Of the letters, then of DELETE, CANCEL and SAVE. `area` is the picture's part of the page.
    int keyCount() const { return static_cast<int>(m_options.letters.size()) + ACTION_COUNT; }
    SDL_FRect keyRect(int key, const SDL_FRect& area) const;

private:
    enum Action : int { DELETE_LETTER, CANCEL, SAVE, ACTION_COUNT };
    static constexpr int COLUMNS = 10;

    int letterCount() const { return static_cast<int>(m_options.letters.size()); }
    int letterRows() const { return (letterCount() + COLUMNS - 1) / COLUMNS; }
    SDL_FRect box(const SDL_FRect& area) const;
    void tellChange();

    Options m_options;
    std::string m_text;
    std::string m_problem;
    int m_key = 0;
    bool m_is_done = false;
};
