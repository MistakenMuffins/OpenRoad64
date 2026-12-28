// The launcher's lettering and the menus' font for the Vulkan renderer: each size that is needed becomes a texture, exactly as
// large as it is shown, so that it is sharp everywhere.
#pragma once

#include <array>
#include <map>
#include <memory>
#include <set>
#include <string_view>
#include <tuple>
#include <vector>

#include "menu/game_font.hpp"
#include "menu/vector_font.hpp"
#include "render/renderer.hpp"

class LetterPictures {
public:
    explicit LetterPictures(Renderer& renderer) : m_renderer(renderer) {}
    ~LetterPictures();
    LetterPictures(const LetterPictures&) = delete;
    LetterPictures& operator=(const LetterPictures&) = delete;

    // Sizes in pixels.
    struct Letter {
        float left = 0, top = 0, right = 0, bottom = 0;  // in the texture, 0 to 1
        float width = 0, height = 0;
    };
    struct Size {
        TextureId texture;
        float margin = 0;  // around each letter, for its thick lines
        std::array<Letter, 128> letters;
        std::uint64_t used = 0;  // the frame
    };
    // `scale` turns the style's units into pixels.
    const Size& get(const TextStyle& style, float scale);

    // The menus' font in one size, with every letter that it has been asked for so far.
    struct FontLetter {
        Letter picture;
        float x = 0, y = 0;  // from the pen on the baseline to its top left corner
    };
    struct FontSize {
        TextureId texture;
        std::map<GameFont::Letter, FontLetter> letters;
        std::uint64_t used = 0;  // the frame
    };
    // `size` is the height of a capital letter in pixels. Has at least the letters of `text`. `font` has to stay.
    const FontSize& get(const GameFont& font, std::string_view text, float size);
    // Once for each frame: forgets the sizes that nobody has used for a while.
    void nextFrame();

private:
    Size make(const TextStyle& style, float scale);
    void make(FontSize& made, const std::set<GameFont::Letter>& letters, float size);

    Renderer& m_renderer;
    std::map<std::pair<int, int>, Size> m_sizes;  // by height and thickness, in 1/16 pixels
    std::map<std::pair<const GameFont*, int>, FontSize> m_font_sizes;  // by size, in quarters of a pixel
    struct Replaced {
        TextureId texture;
        std::uint64_t since = 0;  // the frame, which may still show it
    };
    std::vector<Replaced> m_replaced;
    std::uint64_t m_frame = 0;
};
