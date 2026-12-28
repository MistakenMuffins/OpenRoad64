// The letters of the main game's menus: OSP-DIN, and DINish for what that lacks. Always capitals. draw() is for an SDL renderer,
// which its pictures of the letters belong to; everything else needs none.
#pragma once
#include <SDL3/SDL.h>

#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "true_type.hpp"

class GameFont {
public:
    // Files that aren't there are fine: then isThere() is false and the menus use our own lettering.
    explicit GameFont(const std::string& folder);
    ~GameFont() { dropPictures(); }
    GameFont(const GameFont&) = delete;
    GameFont& operator=(const GameFont&) = delete;

    bool isThere() const { return !m_fonts.empty(); }
    // `size` is the height of a capital letter, here and below.
    float width(std::string_view text, float size) const;
    // In pixels; x, y is the top left corner of a capital letter.
    void draw(SDL_Renderer* renderer, std::string_view text, float x, float y, float size, SDL_FColor color);
    void dropPictures();  // before the renderer goes

    // For drawing the letters some other way.
    struct Source {
        TrueTypeFont font;
        float stretch = 1;
    };
    struct Letter {
        const Source* source = nullptr;
        int glyph = 0;
        auto operator<=>(const Letter&) const = default;
    };
    // `x`: from the text's left end to where the letter begins.
    void forLetters(std::string_view text, float size, const std::function<void(const Letter& letter, float x)>& use) const;
    static LetterShape shape(const Letter& letter, float size);

private:
    struct Picture {
        SDL_Texture* texture = nullptr;  // null for a space
        int left = 0, top = 0;
    };
    Letter find(char32_t letter) const;
    float advance(const Letter& letter, float size) const;
    const Picture& picture(SDL_Renderer* renderer, const Letter& letter, int size);

    std::vector<Source> m_fonts;  // the first one that has a letter gives it
    struct Key {
        Letter letter;
        int size;  // in quarters of a pixel
        auto operator<=>(const Key&) const = default;
    };
    std::map<Key, Picture> m_pictures;
};

std::string upperCase(std::string_view text);  // of European letters
