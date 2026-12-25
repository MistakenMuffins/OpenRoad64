// The launcher's lettering for the Vulkan renderer: each size that is needed becomes a texture, exactly as large as
// it is shown, so that it is sharp everywhere.
#pragma once

#include <array>
#include <map>
#include <memory>
#include <tuple>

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
    // Once for each frame: forgets the sizes that nobody has used for a while.
    void nextFrame();

private:
    Size make(const TextStyle& style, float scale);

    Renderer& m_renderer;
    std::map<std::pair<int, int>, Size> m_sizes;  // by height and thickness, in 1/16 pixels
    std::uint64_t m_frame = 0;
};
