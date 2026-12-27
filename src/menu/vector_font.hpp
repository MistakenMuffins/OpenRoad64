#pragma once
#include <SDL3/SDL.h>

#include <string_view>
#include <vector>

// Our own lettering: capitals, digits and a little punctuation, drawn as thick
// lines, so it is sharp at any size. Lower case is drawn as capitals. There are no letters with
// accents yet: they, and all else we have no shape for, show as a crossed box. Text is UTF-8.
struct TextStyle {
    float height;           // of a capital letter
    float thickness;        // of the lines
    float slant = 0.0f;     // 0 = upright, 0.2 = leaning forward
    SDL_FColor color = {1.0f, 1.0f, 1.0f, 1.0f};
    bool has_outline = true;  // a menu draws a dark one, which a plain background doesn't need
};

// Whether our lettering has every letter of it.
bool canDrawText(std::string_view text);

// x, y is the top left corner. `scale` turns layout units into pixels.
void drawText(SDL_Renderer* renderer, std::string_view text, float x, float y, const TextStyle& style, float scale);
float textWidth(std::string_view text, const TextStyle& style);

// For drawing the letters some other way: all of them one after the other, how far it is from one to the next, and
// how each is found again. Whatever has no shape becomes UNKNOWN_LETTER, a space becomes ' '.
constexpr char UNKNOWN_LETTER = '\x7F';
std::string_view allLetters();  // with UNKNOWN_LETTER, without the space
float letterAdvance(char letter, const TextStyle& style);
std::vector<char> lettersOf(std::string_view text);
void drawLetter(SDL_Renderer* renderer, char letter, float x, float y, const TextStyle& style, float scale);

// For the test: gets every text that is drawn, and where, in layout units. Null: nobody does.
using TextWatcher = void (*)(std::string_view text, const SDL_FRect& place);
void watchDrawnText(TextWatcher watcher);
void tellTextWatcher(std::string_view text, const SDL_FRect& place);
void tellTextWatcher(std::string_view text, float x, float y, const TextStyle& style);  // from whoever draws text
