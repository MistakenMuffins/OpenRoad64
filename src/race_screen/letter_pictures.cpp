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
    std::erase_if(m_sizes, [this](const auto& entry) {
        const bool is_old = entry.second.used + KEPT_FRAMES < m_frame;
        if (is_old) {
            m_renderer.remove(entry.second.texture);
        }
        return is_old;
    });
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
