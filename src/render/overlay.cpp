#include "overlay.hpp"

#include <algorithm>
#include <cmath>

#include "debug/check.hpp"

namespace {

constexpr char32_t DAMAGED = 0xFFFD;

// The next letter of UTF-8 text, which gets shorter by it. Damaged text gives DAMAGED.
char32_t nextLetter(std::string_view& text) {
    const auto first = static_cast<unsigned char>(text.front());
    text.remove_prefix(1);
    if (first < 0x80) {
        return first;
    }
    const int more = first >= 0xF0 ? 3 : first >= 0xE0 ? 2 : first >= 0xC0 ? 1 : 0;
    char32_t letter = first & (0x3F >> more);
    for (int i = 0; i < more; i++) {
        if (text.empty() || (static_cast<unsigned char>(text.front()) & 0xC0) != 0x80) {
            return DAMAGED;
        }
        letter = letter << 6 | (static_cast<unsigned char>(text.front()) & 0x3F);
        text.remove_prefix(1);
    }
    return more > 0 ? letter : DAMAGED;
}

const BitmapFont::Letter* findLetter(const BitmapFont& font, char32_t letter) {
    auto found = font.letters.find(letter);
    if (found == font.letters.end()) {
        found = font.letters.find(font.unknown);
    }
    return found == font.letters.end() ? nullptr : &found->second;
}

}  // namespace

void Overlay::clear() {
    m_corners.clear();
    m_indices.clear();
    m_batches.clear();
    m_clip = {};
}

Overlay::Batch& Overlay::batchFor(TextureId texture) {
    const auto continues = [&](const Batch& b) {
        return b.texture == texture && b.is_clipped == m_clip.is_clipped && b.clip_x == m_clip.clip_x && b.clip_y == m_clip.clip_y &&
               b.clip_width == m_clip.clip_width && b.clip_height == m_clip.clip_height;
    };
    if (m_batches.empty() || !continues(m_batches.back())) {
        Batch batch = m_clip;
        batch.texture = texture;
        batch.first_index = static_cast<std::uint32_t>(m_indices.size());
        batch.index_count = 0;
        m_batches.push_back(batch);
    }
    return m_batches.back();
}

void Overlay::add(const OverlayPicture& picture) {
    const auto first = static_cast<std::uint32_t>(m_corners.size());
    const float middle_x = picture.x + picture.width / 2;
    const float middle_y = picture.y + picture.height / 2;
    const float cosine = std::cos(picture.turn);
    const float sine = std::sin(picture.turn);
    for (int i = 0; i < 4; i++) {
        const bool is_right = i == 1 || i == 2;
        const bool is_low = i >= 2;
        const float x = is_right ? picture.width / 2 : -picture.width / 2;
        const float y = is_low ? picture.height / 2 : -picture.height / 2;
        m_corners.push_back({middle_x + x * cosine - y * sine, middle_y + x * sine + y * cosine, is_right ? picture.right : picture.left,
                             is_low ? picture.bottom : picture.top, picture.color, picture.second_color, picture.colors});
    }
    Batch& batch = batchFor(picture.texture);
    for (const std::uint32_t corner : {0u, 1u, 2u, 0u, 2u, 3u}) {
        m_indices.push_back(first + corner);
    }
    batch.index_count += 6;
}

void Overlay::addRectangle(float x, float y, float width, float height, Rgba color) {
    OverlayPicture picture;
    picture.x = x;
    picture.y = y;
    picture.width = width;
    picture.height = height;
    picture.color = color;
    add(picture);
}

void Overlay::addTriangles(TextureId texture, const std::vector<OverlayVertex>& corners) {
    CHECK(corners.size() % 3 == 0, "a triangle without all its corners", corners.size());
    const std::size_t count = corners.size() / 3 * 3;
    batchFor(texture).index_count += static_cast<std::uint32_t>(count);
    for (std::size_t i = 0; i < count; i++) {
        const OverlayVertex& corner = corners[i];
        m_indices.push_back(static_cast<std::uint32_t>(m_corners.size()));
        m_corners.push_back({corner.x, corner.y, corner.u, corner.v, corner.color, {}, PictureColors::TINTED});
    }
}

void Overlay::addText(const BitmapFont& font, std::string_view text, float x, float y, float scale, Rgba color) {
    float pen = x;
    while (!text.empty()) {
        const char32_t letter = nextLetter(text);
        if (letter == U'\n') {
            pen = x;
            y += font.line_height * scale;
            continue;
        }
        const BitmapFont::Letter* const shape = findLetter(font, letter);
        if (shape == nullptr) {
            continue;
        }
        if (shape->texture) {
            OverlayPicture picture;
            picture.texture = shape->texture;
            picture.x = pen + shape->x * scale;
            picture.y = y + shape->y * scale;
            picture.width = shape->width * scale;
            picture.height = shape->height * scale;
            picture.left = shape->left;
            picture.top = shape->top;
            picture.right = shape->right;
            picture.bottom = shape->bottom;
            picture.color = color;
            picture.colors = PictureColors::SHAPE;
            add(picture);
        }
        pen += shape->advance * scale;
    }
}

void Overlay::clipTo(float x, float y, float width, float height) {
    m_clip = {};
    m_clip.is_clipped = true;
    m_clip.clip_x = x;
    m_clip.clip_y = y;
    m_clip.clip_width = width;
    m_clip.clip_height = height;
}

void Overlay::clipToAll() { m_clip = {}; }

BitmapFont withoutEdges(BitmapFont font) {
    for (auto& [character, letter] : font.letters) {
        if (letter.width <= 1 || letter.height <= 1) {
            continue;
        }
        const float across = (letter.right - letter.left) / letter.width / 2;
        const float down = (letter.bottom - letter.top) / letter.height / 2;
        letter.left += across;
        letter.right -= across;
        letter.top += down;
        letter.bottom -= down;
        letter.x += 0.5f;
        letter.y += 0.5f;
        letter.width -= 1;
        letter.height -= 1;
    }
    return font;
}

BitmapFont withLettersOf(BitmapFont font, const BitmapFont& other) {
    const float shrink = font.line_height / other.line_height;
    for (const auto& [character, letter] : other.letters) {
        BitmapFont::Letter smaller = letter;
        for (float* const length : {&smaller.width, &smaller.height, &smaller.x, &smaller.y, &smaller.advance}) {
            *length *= shrink;
        }
        font.letters.emplace(character, smaller);  // changes nothing if it is there
    }
    return font;
}

float textWidth(const BitmapFont& font, std::string_view text, float scale) {
    float widest = 0;
    float width = 0;
    while (!text.empty()) {
        const char32_t letter = nextLetter(text);
        if (letter == U'\n') {
            width = 0;
        } else if (const BitmapFont::Letter* const shape = findLetter(font, letter)) {
            width += shape->advance * scale;
            widest = std::max(widest, width);
        }
    }
    return widest;
}
