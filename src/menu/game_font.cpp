#include "game_font.hpp"

#include <algorithm>
#include <cmath>
#include <optional>
#include <utility>

#include "debug/log.hpp"

namespace {

constexpr float SPACING = 0.02f;  // more room between the letters, of their height
constexpr std::size_t MOST_PICTURES = 1500;

constexpr std::pair<const char*, float> FILES[] = {{"OSP-DIN.ttf", 1.0f}, {"DINishCondensed-SemiBold.ttf", 0.8f}};

char32_t upperCaseOf(char32_t letter) {
    const bool is_latin = letter >= 0xE0 && letter <= 0xFE && letter != 0xF7;
    const bool is_greek = letter >= 0x3B1 && letter <= 0x3C9 && letter != 0x3C2;
    if ((letter >= 'a' && letter <= 'z') || is_latin || is_greek || (letter >= 0x430 && letter <= 0x44F)) {
        return letter - 32;
    }
    if (letter >= 0x450 && letter <= 0x45F) {
        return letter - 80;
    }
    // In these the capital comes right before the small letter.
    const bool begins_even = (letter >= 0x100 && letter <= 0x137) || (letter >= 0x14A && letter <= 0x177) || (letter >= 0x460 && letter <= 0x4FF);
    const bool begins_odd = (letter >= 0x139 && letter <= 0x148) || (letter >= 0x179 && letter <= 0x17E);
    if ((begins_even && letter % 2 == 1 && letter != 0x131) || (begins_odd && letter % 2 == 0)) {
        return letter - 1;
    }
    return letter == 0xFF ? 0x178 : letter;
}

template <typename Use>
void forEachLetter(std::string_view text, Use use) {
    const char* at = text.data();
    std::size_t left = text.size();
    while (left > 0) {
        const char32_t letter = SDL_StepUTF8(&at, &left);
        if (letter == 0) {
            return;
        }
        use(upperCaseOf(letter));
    }
}

}  // namespace

std::string upperCase(std::string_view text) {
    std::string result;
    forEachLetter(text, [&result](char32_t letter) {
        char bytes[4];
        const char* const end = SDL_UCS4ToUTF8(letter, bytes);
        result.append(bytes, static_cast<std::size_t>(end - bytes));
    });
    return result;
}

GameFont::GameFont(const std::string& folder) {
    for (const auto& [name, stretch] : FILES) {
        std::size_t size = 0;
        auto* const loaded = static_cast<std::uint8_t*>(SDL_LoadFile((folder + "/" + name).c_str(), &size));
        std::optional<TrueTypeFont> font = loaded != nullptr ? TrueTypeFont::read({loaded, loaded + size}) : std::nullopt;
        SDL_free(loaded);
        if (font) {
            m_fonts.push_back({std::move(*font), stretch});
        } else {
            LOG_WARNING("menu", "couldn't use the font {}", name);
        }
    }
}

GameFont::Letter GameFont::find(char32_t letter) const {
    for (const Source& source : m_fonts) {
        if (const int glyph = source.font.glyphOf(letter); glyph != 0) {
            return {&source, glyph};
        }
    }
    return {m_fonts.data(), 0};  // the font's own sign for a letter that it lacks
}

float GameFont::advance(const Letter& letter, float size) const {
    return (letter.source->font.advance(letter.glyph) * letter.source->stretch + SPACING) * size;
}

float GameFont::width(std::string_view text, float size) const {
    float width = 0;
    if (isThere()) {
        forEachLetter(text, [&](char32_t letter) { width += advance(find(letter), size); });
    }
    return width > 0 ? width - SPACING * size : 0;
}

void GameFont::forLetters(std::string_view text, float size, const std::function<void(const Letter& letter, float x)>& use) const {
    if (!isThere()) {
        return;
    }
    float pen = 0;
    forEachLetter(text, [&](char32_t code) {
        const Letter letter = find(code);
        use(letter, pen);
        pen += advance(letter, size);
    });
}

LetterShape GameFont::shape(const Letter& letter, float size) { return letter.source->font.shape(letter.glyph, size, letter.source->stretch); }

const GameFont::Picture& GameFont::picture(SDL_Renderer* renderer, const Letter& letter, int size) {
    const Key key = {letter, size};
    if (const auto found = m_pictures.find(key); found != m_pictures.end()) {
        return found->second;
    }
    const LetterShape shape = GameFont::shape(letter, static_cast<float>(size) / 4);
    Picture picture = {nullptr, shape.left, shape.top};
    if (!shape.cover.empty()) {
        if (SDL_Surface* const surface = SDL_CreateSurface(shape.width, shape.height, SDL_PIXELFORMAT_RGBA32)) {
            for (int y = 0; y < shape.height; y++) {
                auto* const row = static_cast<std::uint8_t*>(surface->pixels) + static_cast<std::ptrdiff_t>(y) * surface->pitch;
                for (int x = 0; x < shape.width; x++) {
                    std::fill_n(row + 4 * x, 3, std::uint8_t{255});
                    row[4 * x + 3] = shape.cover[static_cast<std::size_t>(y) * static_cast<std::size_t>(shape.width) + static_cast<std::size_t>(x)];
                }
            }
            picture.texture = SDL_CreateTextureFromSurface(renderer, surface);
            SDL_DestroySurface(surface);
        }
        SDL_SetTextureBlendMode(picture.texture, SDL_BLENDMODE_BLEND);
    }
    return m_pictures.emplace(key, picture).first->second;
}

void GameFont::draw(SDL_Renderer* renderer, std::string_view text, float x, float y, float size, SDL_FColor color) {
    if (m_pictures.size() > MOST_PICTURES) {
        dropPictures();  // from other sizes of the window
    }
    const int quarters = std::max(static_cast<int>(std::lround(size * 4)), 4);
    const float base = std::round(y + size);
    forLetters(text, size, [&](const Letter& letter, float letter_x) {
        const Picture& shown = picture(renderer, letter, quarters);
        if (shown.texture != nullptr) {
            const SDL_FRect place = {std::round(x + letter_x) + static_cast<float>(shown.left), base + static_cast<float>(shown.top), static_cast<float>(shown.texture->w),
                                     static_cast<float>(shown.texture->h)};
            SDL_SetTextureColorModFloat(shown.texture, color.r, color.g, color.b);
            SDL_SetTextureAlphaModFloat(shown.texture, color.a);
            SDL_RenderTexture(renderer, shown.texture, nullptr, &place);
        }
    });
}

void GameFont::dropPictures() {
    for (const auto& [key, picture] : m_pictures) {
        SDL_DestroyTexture(picture.texture);
    }
    m_pictures.clear();
}
