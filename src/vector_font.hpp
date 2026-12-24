#pragma once
#include <SDL3/SDL.h>

#include <string_view>

// Our own lettering: capitals, digits and a little punctuation, drawn as thick
// lines, so it is sharp at any size. Lower case is drawn as capitals. There are no letters with
// accents yet: they, and all else we have no shape for, show as a crossed box. Text is UTF-8.
struct TextStyle {
    float height;           // of a capital letter
    float thickness;        // of the lines
    float slant = 0.0f;     // 0 = upright, 0.2 = leaning forward
    SDL_FColor color = {1.0f, 1.0f, 1.0f, 1.0f};
};

// Whether our lettering has every letter of it.
bool canDrawText(std::string_view text);

// x, y is the top left corner. `scale` turns layout units into pixels.
void drawText(SDL_Renderer* renderer, std::string_view text, float x, float y, const TextStyle& style, float scale);
float textWidth(std::string_view text, const TextStyle& style);

// For the test: gets every text that is drawn, and where, in layout units. Null: nobody does.
using TextWatcher = void (*)(std::string_view text, const SDL_FRect& place);
void watchDrawnText(TextWatcher watcher);
