#include "viewer_ui.hpp"

#include <algorithm>
#include <utility>

#include "core/lang.hpp"
#include "menu_style.hpp"

namespace {

constexpr SDL_FColor SHADOW = {0, 0, 0, 0.8f};
constexpr SDL_FColor BOX = {0.10f, 0.05f, 0.05f, 0.94f};
constexpr float KEY_WIDTH = 25;
constexpr float KEY_HEIGHT = 17;
constexpr float BOX_EDGE = 8;
constexpr float KEYS_TOP = 58;  // in the box, below the title, the text and what is wrong with it

Rgba toRgba(SDL_FColor color) { return {color.r, color.g, color.b, color.a}; }

}  // namespace

SDL_FPoint pageSize(int window_width, int window_height) {
    const float shape = static_cast<float>(std::max(window_width, 1)) / static_cast<float>(std::max(window_height, 1));
    const float height = std::max(PAGE_HEIGHT, PAGE_MIN_WIDTH / shape);
    return {height * shape, height};
}

bool isIn(const SDL_FRect& rect, SDL_FPoint point) { return SDL_PointInRectFloat(&point, &rect); }

// --- Text ---

ViewerText::ViewerText(const Drawing& drawing) {
    const auto font = [&](FontNumber number) {
        const auto found = drawing.uploaded.fonts.find(baseId(number));
        return found == drawing.uploaded.fonts.end() ? BitmapFont() : found->second;
    };
    small = font(FONT_SMALL);
    large = font(FONT_LARGE);
    // The letters stand side by side in their pictures. Made larger, each would show the edge of its
    // neighbour, so half a pixel is left off all around; there is nothing in it.
    const auto trim = [&](BitmapFont& trimmed, FontNumber number) {
        const Font* const source = drawing.assets.fonts.find(baseId(number));
        for (auto& [character, letter] : trimmed.letters) {
            const Glyph* const glyph = source != nullptr ? source->find(character) : nullptr;
            if (glyph == nullptr || glyph->width <= 1 || glyph->height <= 1) {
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
    };
    trim(small, FONT_SMALL);
    trim(large, FONT_LARGE);
    // The small font lacks signs that the large one has, such as the _ of names.
    const float shrink = small.line_height / large.line_height;
    for (const auto& [character, letter] : large.letters) {
        BitmapFont::Letter smaller = letter;
        for (float* const length : {&smaller.width, &smaller.height, &smaller.x, &smaller.y, &smaller.advance}) {
            *length *= shrink;
        }
        small.letters.emplace(character, smaller);  // changes nothing if it is there
    }
}

float ViewerText::add(Overlay& overlay, const BitmapFont& font, std::string_view text, float x, float y, SDL_FColor color, float max_width) const {
    const float width = textWidth(font, text, 1);
    const float scale = width > max_width ? max_width / width : 1;
    y += font.line_height * (1 - scale) / 2;
    overlay.addText(font, text, x + scale, y + scale, scale, toRgba(SHADOW));
    overlay.addText(font, text, x, y, scale, toRgba(color));
    return width * scale;
}

void ViewerText::addCentered(Overlay& overlay, const BitmapFont& font, std::string_view text, const SDL_FRect& place, SDL_FColor color) const {
    const float width = std::min(textWidth(font, text, 1), place.w);
    add(overlay, font, text, place.x + (place.w - width) / 2, place.y + (place.h - font.line_height) / 2, color, place.w);
}

std::vector<std::string> ViewerText::wrap(std::string_view text, float width) const {
    std::vector<std::string> lines;
    std::string line;
    while (!text.empty()) {
        const std::size_t end = std::min(text.find(' '), text.size());
        const std::string longer = line.empty() ? std::string(text.substr(0, end)) : line + " " + std::string(text.substr(0, end));
        if (!line.empty() && textWidth(small, longer, 1) > width) {
            lines.push_back(std::exchange(line, std::string(text.substr(0, end))));
        } else {
            line = longer;
        }
        text.remove_prefix(std::min(end + 1, text.size()));
    }
    if (!line.empty()) {
        lines.push_back(line);
    }
    return lines;
}

float ViewerText::addLines(Overlay& overlay, std::string_view text, float x, float y, SDL_FColor color, float width) const {
    float height = 0;
    for (const std::string& line : wrap(text, width)) {
        add(overlay, small, line, x, y + height, color, width);
        height += LINE_HEIGHT;
    }
    return height;
}

void addBox(Overlay& overlay, const SDL_FRect& rect, SDL_FColor color) {
    overlay.addRectangle(rect.x, rect.y, rect.w, rect.h, toRgba(color));
}

void addFrame(Overlay& overlay, const SDL_FRect& rect, SDL_FColor color) {
    addBox(overlay, {rect.x, rect.y, rect.w, 1}, color);
    addBox(overlay, {rect.x, rect.y + rect.h - 1, rect.w, 1}, color);
    addBox(overlay, {rect.x, rect.y + 1, 1, rect.h - 2}, color);
    addBox(overlay, {rect.x + rect.w - 1, rect.y + 1, 1, rect.h - 2}, color);
}

// --- Typing ---

TextEntry::TextEntry(Options options) : m_options(std::move(options)), m_text(m_options.text) {}

void TextEntry::tellChange() { m_problem = m_options.changed ? m_options.changed(m_text) : ""; }

void TextEntry::type(std::string_view text) {
    constexpr std::size_t LONGEST = 40;
    for (char c : text) {
        c = c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c;
        if (m_text.size() < LONGEST && m_options.letters.find(c) != std::string::npos) {
            m_text += c;
        }
    }
    tellChange();
}

void TextEntry::erase() {
    if (!m_text.empty()) {
        m_text.pop_back();
        tellChange();
    }
}

void TextEntry::save() {
    tellChange();
    if (m_problem.empty()) {
        m_is_done = true;
        m_options.save(m_text);
    }
}

void TextEntry::cancel() {
    m_text = m_options.text;
    tellChange();
    m_is_done = true;
}

void TextEntry::moveKey(int across, int down) {
    const int letters = letterCount();
    // The last row has only the three actions, each as wide as a third.
    const bool on_actions = m_key >= letters;
    int row = on_actions ? letterRows() : m_key / COLUMNS;
    const int in_row = on_actions ? int(ACTION_COUNT) : std::min(COLUMNS, letters - row * COLUMNS);
    int column = on_actions ? m_key - letters : m_key % COLUMNS;
    column = (column + across + in_row) % in_row;
    if (down != 0) {
        const float place = (static_cast<float>(column) + 0.5f) / static_cast<float>(on_actions ? int(ACTION_COUNT) : COLUMNS);
        row = (row + down + letterRows() + 1) % (letterRows() + 1);
        const bool to_actions = row == letterRows();
        column = static_cast<int>(place * static_cast<float>(to_actions ? int(ACTION_COUNT) : COLUMNS));
        if (!to_actions) {
            column = std::min(column, letters - row * COLUMNS - 1);
        }
    }
    m_key = row == letterRows() ? letters + column : row * COLUMNS + column;
}

void TextEntry::pressKey() {
    if (m_key < letterCount()) {
        type(std::string_view(m_options.letters).substr(m_key, 1));
        return;
    }
    switch (m_key - letterCount()) {
        case DELETE_LETTER: erase(); break;
        case CANCEL: cancel(); break;
        case SAVE: save(); break;
    }
}

SDL_FRect TextEntry::box(const SDL_FRect& area) const {
    const float width = COLUMNS * KEY_WIDTH + 2 * BOX_EDGE;
    const float height = KEYS_TOP + static_cast<float>(letterRows() + 1) * KEY_HEIGHT + BOX_EDGE;
    return {area.x + (area.w - width) / 2, area.y + (area.h - height) / 2, width, height};
}

SDL_FRect TextEntry::keyRect(int key, const SDL_FRect& area) const {
    const SDL_FRect all = box(area);
    const float left = all.x + BOX_EDGE;
    const float top = all.y + KEYS_TOP;
    if (key < letterCount()) {
        return {left + static_cast<float>(key % COLUMNS) * KEY_WIDTH, top + static_cast<float>(key / COLUMNS) * KEY_HEIGHT, KEY_WIDTH, KEY_HEIGHT};
    }
    const float width = COLUMNS * KEY_WIDTH / static_cast<float>(ACTION_COUNT);
    return {left + static_cast<float>(key - letterCount()) * width, top + static_cast<float>(letterRows()) * KEY_HEIGHT, width, KEY_HEIGHT};
}

bool TextEntry::pointAt(SDL_FPoint mouse, const SDL_FRect& area) {
    for (int key = 0; key < keyCount(); key++) {
        if (isIn(keyRect(key, area), mouse)) {
            m_key = key;
            return true;
        }
    }
    return false;
}

void TextEntry::draw(Overlay& overlay, const ViewerText& font, const SDL_FRect& area, bool shows_selected) const {
    const SDL_FRect all = box(area);
    const float width = all.w - 2 * BOX_EDGE;
    addBox(overlay, all, BOX);
    addFrame(overlay, all, RED);
    font.add(overlay, font.small, m_options.title, all.x + BOX_EDGE, all.y + 5, DIM, width);
    font.add(overlay, font.large, m_text + "_", all.x + BOX_EDGE, all.y + 18, CREAM, width);
    font.add(overlay, font.small, m_problem, all.x + BOX_EDGE, all.y + 42, RED, width);
    const std::string actions[ACTION_COUNT] = {langText("viewer.typing.delete"), langText("viewer.typing.cancel"), langText("viewer.typing.save")};
    for (int key = 0; key < keyCount(); key++) {
        const SDL_FRect rect = keyRect(key, area);
        const bool is_selected = shows_selected && key == m_key;
        if (is_selected) {
            addBox(overlay, rect, {RED.r, RED.g, RED.b, 0.5f});
        }
        const bool is_letter = key < letterCount();
        const std::string label = !is_letter ? actions[key - letterCount()] : m_options.letters[key] == ' ' ? langText("viewer.typing.space") : m_options.letters.substr(key, 1);
        font.addCentered(overlay, font.small, label, rect, is_selected ? CREAM : DIM);
    }
}
