#include "letter_pictures.hpp"

#include <algorithm>
#include <cmath>

#include "debug/log.hpp"

namespace {

constexpr int SMOOTHING = 4;  // drawn that many times larger, and shrunk
constexpr int ACROSS = 10;    // letters in a row of the texture
constexpr float HIGHEST = 1.12f, LOWEST = 1.2f;  // some letters reach a little above and below the capitals

struct SurfaceDeleter {
    void operator()(SDL_Surface* surface) const { SDL_DestroySurface(surface); }
};

// How much of each small pixel the large ones cover.
std::vector<std::uint8_t> shrink(const SDL_Surface& large, int width, int height) {
    std::vector<std::uint8_t> pixels;
    pixels.reserve(static_cast<std::size_t>(width) * height * 4);
    const auto* const bytes = static_cast<const std::uint8_t*>(large.pixels);
    for (int y = 0; y < height; y++) {
        for (int x = 0; x < width; x++) {
            int sum = 0;
            for (int row = 0; row < SMOOTHING; row++) {
                for (int column = 0; column < SMOOTHING; column++) {
                    sum += bytes[(y * SMOOTHING + row) * large.pitch + (x * SMOOTHING + column) * 4];
                }
            }
            pixels.insert(pixels.end(), {255, 255, 255, static_cast<std::uint8_t>(sum / (SMOOTHING * SMOOTHING))});
        }
    }
    return pixels;
}

}  // namespace

LetterPictures::~LetterPictures() {
    for (const auto& [key, size] : m_sizes) {
        m_renderer.remove(size.texture);
    }
    for (const auto& [key, size] : m_font_sizes) {
        m_renderer.remove(size.texture);
    }
    for (const Replaced& replaced : m_replaced) {
        m_renderer.remove(replaced.texture);
    }
}

const LetterPictures::Size& LetterPictures::get(const TextStyle& style, float scale) {
    const auto key = [&](float units) { return static_cast<int>(std::lround(units * scale * 16)); };
    const auto [found, is_new] = m_sizes.try_emplace({key(style.height), key(style.thickness)});
    if (is_new) {
        found->second = make(style, scale);
    }
    found->second.used = m_frame;
    return found->second;
}

void LetterPictures::nextFrame() {
    constexpr std::uint64_t KEPT_FRAMES = 300;
    m_frame++;
    const auto forget = [this](std::uint64_t used, TextureId texture) {
        const bool is_old = used + KEPT_FRAMES < m_frame;
        if (is_old) {
            m_renderer.remove(texture);
        }
        return is_old;
    };
    std::erase_if(m_sizes, [&](const auto& entry) { return forget(entry.second.used, entry.second.texture); });
    std::erase_if(m_font_sizes, [&](const auto& entry) { return forget(entry.second.used, entry.second.texture); });
    std::erase_if(m_replaced, [&](const Replaced& replaced) { return forget(replaced.since, replaced.texture); });
}

const LetterPictures::FontSize& LetterPictures::get(const GameFont& font, std::string_view text, float size) {
    // Most texts need no others, so the texture is seldom made again.
    constexpr std::string_view USUAL = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 .,:;!?'\"/%$+-()[]#";
    const int quarters = std::max(static_cast<int>(std::lround(size * 4)), 4);
    FontSize& made = m_font_sizes[{&font, quarters}];
    made.used = m_frame;
    bool lacks_one = !made.texture;
    font.forLetters(text, size, [&](const GameFont::Letter& letter, float) { lacks_one = lacks_one || !made.letters.contains(letter); });
    if (lacks_one) {
        std::set<GameFont::Letter> letters;
        for (const auto& [letter, picture] : made.letters) {
            letters.insert(letter);
        }
        for (const std::string_view needed : {USUAL, text}) {
            font.forLetters(needed, size, [&](const GameFont::Letter& letter, float) { letters.insert(letter); });
        }
        if (made.texture) {
            m_replaced.push_back({made.texture, m_frame});
        }
        make(made, letters, static_cast<float>(quarters) / 4);
    }
    return made;
}

// Side by side in rows, each letter with an empty pixel around it.
void LetterPictures::make(FontSize& made, const std::set<GameFont::Letter>& letters, float size) {
    std::vector<std::pair<GameFont::Letter, LetterShape>> shapes;
    int cell_width = 1, cell_height = 1;
    for (const GameFont::Letter& letter : letters) {
        shapes.emplace_back(letter, GameFont::shape(letter, size));
        cell_width = std::max(cell_width, shapes.back().second.width + 2);
        cell_height = std::max(cell_height, shapes.back().second.height + 2);
    }
    const int rows = (static_cast<int>(shapes.size()) + ACROSS - 1) / ACROSS;
    Texture texture;
    texture.width = cell_width * ACROSS;
    texture.height = cell_height * std::max(rows, 1);
    texture.draw_mode = DrawMode::SEE_THROUGH;
    texture.repeats = false;
    texture.pixels.assign(static_cast<std::size_t>(texture.width) * static_cast<std::size_t>(texture.height) * 4, 255);
    for (std::size_t i = 3; i < texture.pixels.size(); i += 4) {
        texture.pixels[i] = 0;
    }
    made.letters.clear();
    for (std::size_t i = 0; i < shapes.size(); i++) {
        const auto& [letter, shape] = shapes[i];
        const int left = static_cast<int>(i) % ACROSS * cell_width + 1;
        const int top = static_cast<int>(i) / ACROSS * cell_height + 1;
        for (int y = 0; y < shape.height; y++) {
            for (int x = 0; x < shape.width; x++) {
                const std::size_t pixel = static_cast<std::size_t>(top + y) * static_cast<std::size_t>(texture.width) + static_cast<std::size_t>(left + x);
                texture.pixels[pixel * 4 + 3] = shape.cover[static_cast<std::size_t>(y) * static_cast<std::size_t>(shape.width) + static_cast<std::size_t>(x)];
            }
        }
        const auto across = static_cast<float>(texture.width), down = static_cast<float>(texture.height);
        const auto width = static_cast<float>(shape.width), height = static_cast<float>(shape.height);
        const auto from_left = static_cast<float>(left), from_top = static_cast<float>(top);
        made.letters[letter] = {{from_left / across, from_top / down, (from_left + width) / across, (from_top + height) / down, width, height},
                                static_cast<float>(shape.left), static_cast<float>(shape.top)};
    }
    made.texture = m_renderer.addTexture(texture, "letters of the menus");
}

LetterPictures::Size LetterPictures::make(const TextStyle& style, float scale) {
    Size size;
    const std::string_view letters = allLetters();
    const float height = style.height * scale;
    const int margin = static_cast<int>(std::ceil(style.thickness * scale / 2 + height * (LOWEST - 1))) + 2;
    const int cell = static_cast<int>(std::ceil(height * HIGHEST)) + 2 * margin;  // the widest is as wide as high
    const int width = cell * ACROSS;
    const int rows = (static_cast<int>(letters.size()) + ACROSS - 1) / ACROSS;
    size.margin = static_cast<float>(margin);

    const std::unique_ptr<SDL_Surface, SurfaceDeleter> surface(
        SDL_CreateSurface(width * SMOOTHING, cell * rows * SMOOTHING, SDL_PIXELFORMAT_RGBA32));
    SDL_Renderer* const drawer = surface ? SDL_CreateSoftwareRenderer(surface.get()) : nullptr;
    if (drawer == nullptr) {
        LOG_ERROR("text", "no letters: {}", SDL_GetError());
        return size;
    }
    SDL_SetRenderDrawColor(drawer, 0, 0, 0, 255);
    SDL_RenderClear(drawer);
    TextStyle white = {style.height, style.thickness};
    for (std::size_t i = 0; i < letters.size(); i++) {
        const int left = static_cast<int>(i) % ACROSS * cell;
        const int top = static_cast<int>(i) / ACROSS * cell;
        drawLetter(drawer, letters[i], static_cast<float>(left + margin) / scale, static_cast<float>(top + margin) / scale, white,
                   scale * SMOOTHING);
        const float total = static_cast<float>(cell * rows);
        size.letters[static_cast<unsigned char>(letters[i])] = {
            static_cast<float>(left) / static_cast<float>(width),          static_cast<float>(top) / total,
            static_cast<float>(left + cell) / static_cast<float>(width),   static_cast<float>(top + cell) / total,
            static_cast<float>(cell),                                      static_cast<float>(cell)};
    }
    SDL_RenderPresent(drawer);
    SDL_DestroyRenderer(drawer);

    Texture texture;
    texture.width = width;
    texture.height = cell * rows;
    texture.draw_mode = DrawMode::SEE_THROUGH;
    texture.repeats = false;
    texture.pixels = shrink(*surface, texture.width, texture.height);
    size.texture = m_renderer.addTexture(texture, "letters");
    return size;
}
