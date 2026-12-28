#include "game_look.hpp"

#include <algorithm>
#include <cmath>

#include "core/lang.hpp"
#include "menu_style.hpp"

namespace {

// All in units: 240 are the window's height.
constexpr float LEFT = 40, RIGHT = 288, TOP = 54, BOTTOM = 199;
constexpr float SIZE = 16, ROW_SPACE = 4;
constexpr float BRACKET_ROOM = MENU_ARROW_WIDTH * VIEW_HEIGHT / SCREEN_HEIGHT;  // left of a value; a click there goes back
constexpr float VALUE_GAP = 6;       // from a label to that room
constexpr float SMALL_SIZE = 7.5f;   // the help, the status and what stands small at the right end
constexpr float HELP_LINE = 11.5f, HELP_INSET = 4;
constexpr int HELP_LINES = 3;
constexpr float SLIDE = 120;  // so far left the rows come from

constexpr DrawColor GREY = {0.7f, 0.7f, 0.7f};
constexpr DrawColor YELLOW = {1, 1, 0};
constexpr DrawColor GREEN = {0.5f, 1, 0.5f};
constexpr DrawColor HEADING = {1, 0.886f, 0.44f};
constexpr DrawColor DARK = {0.42f, 0.42f, 0.42f};  // can't be used
constexpr DrawColor BLACK = {0, 0, 0};
constexpr DrawColor HINT = {0.6f, 0.6f, 0.6f};
constexpr DrawColor HINT_BACK = {0.1f, 0.8f, 0.1f}, HINT_CONFIRM = {0.3f, 0.3f, 1};
constexpr SDL_FColor SHADE = {0, 0, 0, 0.45f};

DrawColor toDrawColor(SDL_FColor color) { return {color.r, color.g, color.b, color.a}; }

// As the original: from grey to yellow and back, ten radians a second.
DrawColor pulseColor(double seconds) {
    const auto part = static_cast<float>(std::cos(seconds * 10) * 0.5 + 0.5);
    const auto mix = [part](float yellow, float grey) { return yellow * part + grey * (1 - part); };
    return {mix(YELLOW.red, GREY.red), mix(YELLOW.green, GREY.green), mix(YELLOW.blue, GREY.blue)};
}

bool isDark(const DrawColor& color) { return color.red + color.green + color.blue < 0.6f; }

bool hasValue(const MenuRow& row) { return !row.value.empty() || row.kind == RowKind::CHOICE || row.kind == RowKind::SLIDER || row.kind == RowKind::TEXT; }

// "Level:", as there is something to its right.
std::string labelOf(const MenuRow& row) { return row.label.empty() || !hasValue(row) || row.kind == RowKind::INFO ? row.label : row.label + ":"; }

}  // namespace

float slideLeft(double seconds) {
    // The original goes a fifth of what is left in each picture, at least 0.005, thirty times a second.
    constexpr double PICTURES = 30;
    constexpr int LAST = 40;
    const double pictures = std::max(seconds, 0.0) * PICTURES;
    if (pictures >= LAST) {
        return 0;
    }
    const auto step = [](float left) { return std::max(left - std::max(left * 0.2f, 0.005f), 0.0f); };
    float left = 1;
    for (int i = 0; i < static_cast<int>(pictures); i++) {
        left = step(left);
    }
    const auto part = static_cast<float>(pictures - std::floor(pictures));
    return left + (step(left) - left) * part;
}

GameLook::GameLook(const UiMenu& menu, const DrawKnowledge& knowledge, const MenuArt* art, float width)
    : m_menu(menu), m_knowledge(knowledge), m_width(width), m_left((width - 320 * UNIT) / 2) {
    const std::optional<TextId> background = TextId::parse(menu.background);
    if (menu.background.empty()) {
        // Nothing is behind it that has places for words.
    } else if (art != nullptr && background) {
        m_places = art->places(*background, width);
    } else {
        m_places = {DrawRect{166, 22, 127, 26}, DrawRect{208, 203, 88, 23}};
    }
    placeHints();
}

float GameLook::wide(const std::string& text, float size) const {
    TextLook look;
    look.size = size;
    look.font = DrawFont::GAME;
    return m_knowledge.textWidth(text, look);
}

ListPlace GameLook::place(const std::vector<MenuRow>& rows, const std::vector<UiRow>& script_rows) const {
    const auto textSize = [&](std::size_t i) { return i < script_rows.size() && script_rows[i].size ? *script_rows[i].size : m_menu.size.value_or(SIZE); };
    const auto indentOf = [&](std::size_t i) { return i < script_rows.size() ? script_rows[i].indent : 0; };
    const float left = m_menu.left.value_or(LEFT);
    const float top = m_menu.top.value_or(TOP);
    const bool has_help = !m_menu.help.empty() || std::ranges::any_of(rows, [](const MenuRow& row) { return !row.help.empty(); });
    const float bottom = m_menu.bottom.value_or(has_help ? BOTTOM - HELP_LINES * HELP_LINE - 2 * HELP_INSET : BOTTOM);

    ListPlace place;
    place.left = layoutX(left - BRACKET_ROOM);
    place.top = top * UNIT;
    place.width = (m_menu.width.value_or(RIGHT - left) + BRACKET_ROOM) * UNIT;
    place.height = std::max(bottom - top, SIZE) * UNIT;
    place.row_height = (SIZE + ROW_SPACE) * UNIT;
    // Rows with the same indent and size have their values below each other.
    const auto areAlike = [&](std::size_t a, std::size_t b) { return indentOf(a) == indentOf(b) && textSize(a) == textSize(b); };
    for (std::size_t i = 0; i < rows.size(); i++) {
        const float size = textSize(i);
        float label = 0;
        for (std::size_t other = 0; other < rows.size(); other++) {
            if (areAlike(i, other) && hasValue(rows[other]) && !rows[other].label.empty()) {
                label = std::max(label, wide(labelOf(rows[other]), size) + VALUE_GAP);
            }
        }
        const float value_left = rows[i].label.empty() && rows[i].kind != RowKind::INFO ? 0 : m_menu.value_left.value_or(label + BRACKET_ROOM);
        RowPlace own;
        if (i < script_rows.size() && script_rows[i].x && script_rows[i].y) {
            place.rows.push_back(placeAlone(rows[i], script_rows[i], size));
            continue;
        }
        own.gap = i < script_rows.size() ? script_rows[i].gap * UNIT : 0;
        own.left = indentOf(i) * UNIT;
        own.height = (script_rows.size() > i && script_rows[i].size ? size + ROW_SPACE : m_menu.row_height.value_or(size + ROW_SPACE)) * UNIT;
        own.value_left = value_left * UNIT;
        own.text_size = size;
        place.rows.push_back(own);
    }
    return place;
}

// A row that stands where the script wants it.
RowPlace GameLook::placeAlone(const MenuRow& row, const UiRow& script_row, float size) const {
    RowPlace own;
    own.text_size = size;
    const float height = script_row.height.value_or(size + ROW_SPACE);
    if (script_row.width) {
        own.is_button = true;
        own.bracket_width = wide("[", size) * UNIT;
        own.rect = layoutRect({*script_row.x, *script_row.y, *script_row.width, height});
        return own;
    }
    const float label = row.label.empty() ? 0 : wide(labelOf(row), size) + (hasValue(row) ? VALUE_GAP + BRACKET_ROOM : 0);
    own.value_left = m_menu.value_left.value_or(label) * UNIT;
    float width = label + BRACKET_ROOM;
    if (hasValue(row)) {
        width = own.value_left / UNIT + 2 * BRACKET_ROOM + (row.kind == RowKind::SLIDER ? m_menu.width.value_or(RIGHT - LEFT) : wide(row.value, size));
    }
    own.rect = layoutRect({*script_row.x - BRACKET_ROOM, *script_row.y - (height - size) / 2, width, height});
    return own;
}

// Side by side, in the middle of their box.
void GameLook::placeHints() {
    constexpr float GAP = 9;
    if (!m_places.hints || !m_menu.has_hints) {
        return;
    }
    const DrawRect& box = *m_places.hints;
    const auto width = [this](const std::string& word) { return wide("B", 9) + 4 + wide(word, SMALL_SIZE); };
    const float back = m_menu.has_back ? width(m_menu.back.empty() ? langText("ui.back") : m_menu.back) : 0;
    const float confirm = m_menu.has_confirm ? width(m_menu.confirm.empty() ? langText("ui.ok") : m_menu.confirm) : 0;
    const float between = back > 0 && confirm > 0 ? GAP : 0;
    const float x = box.x + (box.width - back - between - confirm) / 2;
    if (back > 0) {
        m_back = layoutRect({x - 3, box.y, back + 6, box.height});
    }
    if (confirm > 0) {
        m_confirm = layoutRect({x + back + between - 3, box.y, confirm + 6, box.height});
    }
}

void GameLook::write(MenuPainter& painter, const std::string& text, float x, float y, float size, const DrawColor& color, bool has_shadow) const {
    DrawnText drawn;
    drawn.text = text;
    drawn.x = x;
    drawn.y = y;
    drawn.look = {size * UNIT, color, DrawFont::GAME, has_shadow};
    painter.gameText(drawn);
}

void GameLook::drawBackdrop(MenuPainter& painter) const {
    if (m_menu.background.empty()) {
        return;
    }
    painter.backdrop(TextId::parse(m_menu.background).value_or(TextId()), m_width);
    if (m_places.heading && !m_menu.title.empty()) {
        constexpr float LARGEST = 23;
        const DrawRect& box = *m_places.heading;
        const float size = std::min({LARGEST, box.height * 0.9f, box.width / std::max(wide(m_menu.title, 1), 0.01f)});
        write(painter, m_menu.title, layoutX(box.x + (box.width - wide(m_menu.title, size)) / 2), (box.y + (box.height - size) / 2) * UNIT, size, HEADING, false);
    }
    if (!m_menu.status.empty()) {
        const float room = (m_places.heading ? m_places.heading->x - 8 : RIGHT) - LEFT;
        const float size = std::min(SMALL_SIZE, SMALL_SIZE * room / std::max(wide(m_menu.status, SMALL_SIZE), 0.01f));
        write(painter, m_menu.status, layoutX(LEFT), 33 * UNIT, size, GREEN);
    }
}

void GameLook::drawRow(MenuPainter& painter, const MenuRow& row, const SDL_FRect& rect, const SDL_FRect& value, bool is_selected, int bracket, float size,
                       const State& state) const {
    const float inset = BRACKET_ROOM * UNIT;
    const float y = rect.y + (rect.h - size * UNIT) / 2;
    const DrawColor plain = row.kind == RowKind::UNUSABLE  ? DARK
                            : row.color                    ? toDrawColor(*row.color)
                            : row.kind == RowKind::HEADING ? HEADING
                                                           : GREY;
    const DrawColor color = is_selected && row.kind != RowKind::UNUSABLE ? pulseColor(state.pulse) : plain;
    const std::string label = labelOf(row);
    const float x = rect.x + inset;
    if (is_selected && m_places.marks_selected) {
        painter.box({x - 5 * UNIT, rect.y, (wide(label, size) + 10) * UNIT, rect.h}, {0, 0, 0, 1});
    } else if (is_selected && isDark(plain)) {
        // Yellow alone is hard to read where black is easy to.
        constexpr SDL_FPoint EDGE[] = {{-0.7f, 0}, {0.7f, 0}, {0, -0.7f}, {0, 0.7f}, {1.5f, 1.5f}};
        for (const SDL_FPoint& shift : EDGE) {
            write(painter, label, x + shift.x * UNIT, y + shift.y * UNIT, size, BLACK, false);
        }
    }
    const bool has_shadow = !isDark(plain);
    float right = rect.x + rect.w;
    if (!row.note.empty()) {
        right -= wide(row.note, SMALL_SIZE) * UNIT;
        write(painter, row.note, right, rect.y + (rect.h - SMALL_SIZE * UNIT) / 2, SMALL_SIZE, GREEN);
        right -= 6 * UNIT;
    }
    if (!row.right.empty()) {
        right -= wide(row.right, size) * UNIT;
        write(painter, row.right, right, y, size, color, has_shadow);
        right -= 6 * UNIT;
    }
    // What is too long gets smaller, and is cut off only after that.
    const auto writeWithin = [&](const std::string& text, float left, float end) {
        constexpr float SMALLEST = 0.7f;
        const float room = std::max((end - left) / UNIT, 1.0f);
        const float smaller = size * std::clamp(room / std::max(wide(text, size), 0.01f), SMALLEST, 1.0f);
        std::string shown = text;
        while (!shown.empty() && wide(shown, smaller) > room + 0.5f) {
            removeLastLetter(shown);
        }
        write(painter, shown, left, y + (size - smaller) / 2 * UNIT, smaller, color, has_shadow);
        return left + wide(shown, smaller) * UNIT;
    };
    if (!hasValue(row)) {
        writeWithin(label, x, right);
        return;
    }
    const float value_x = value.x + inset;
    writeWithin(label, x, std::max(value.x, x + UNIT));
    if (row.kind == RowKind::SLIDER) {
        const SDL_FRect bar = sliderRect(value);
        painter.box({bar.x + UNIT, bar.y + UNIT, bar.w, bar.h}, {0, 0, 0, 1});
        painter.box(bar, {0.25f, 0.25f, 0.25f, 1});
        painter.box({bar.x, bar.y, bar.w * row.part, bar.h}, {color.red, color.green, color.blue, 1});
        writeWithin(row.value, bar.x + bar.w + 5 * UNIT, right);
        return;
    }
    const bool is_typed = is_selected && row.kind == RowKind::TEXT;
    const std::string text = is_typed ? endThatFits(row.value, (right - value_x) / UNIT - 4, [&](const std::string& end) { return wide(end, size); }) : row.value;
    const float end = writeWithin(text, value_x, right);
    if (is_typed && std::fmod(state.pulse, 1.0) < 0.6) {
        painter.box({end + UNIT, y, 1.5f * UNIT, size * UNIT}, {YELLOW.red, YELLOW.green, YELLOW.blue, 1});
    }
    if (is_selected && row.kind == RowKind::CHOICE) {
        if (row.has_left) {
            write(painter, "[", value_x - (wide("[", size) + 3) * UNIT, y, size, bracket < 0 ? YELLOW : GREEN);
        }
        if (row.has_right) {
            write(painter, "]", end + 3 * UNIT, y, size, bracket > 0 ? YELLOW : GREEN);
        }
    }
}

// Its text in the middle and its brackets at both ends. A choice always has them, as there is nothing else to click on.
void GameLook::drawButton(MenuPainter& painter, const MenuRow& row, bool has_brackets, const SDL_FRect& rect, bool is_selected, int bracket, float size,
                          const State& state) const {
    const bool is_choice = row.kind == RowKind::CHOICE;
    const bool can_be_used = row.kind != RowKind::UNUSABLE;
    const float y = rect.y + (rect.h - size * UNIT) / 2;
    if (!is_choice && (is_selected || has_brackets)) {
        painter.box(rect, {0, 0, 0, is_selected ? 0.6f : 0.3f});
    }
    const std::string& text = is_choice ? row.value : row.label;
    const DrawColor plain = !can_be_used ? DARK : row.color ? toDrawColor(*row.color) : GREY;
    const float room = rect.w / UNIT - (has_brackets ? 2 * wide("[ ", size) : 0);
    const float smaller = size * std::min(room / std::max(wide(text, size), 0.01f), 1.0f);
    write(painter, text, rect.x + (rect.w - wide(text, smaller) * UNIT) / 2, y + (size - smaller) / 2 * UNIT, smaller, is_selected && can_be_used ? pulseColor(state.pulse) : plain);
    if (is_selected || is_choice || has_brackets) {
        const DrawColor color = is_selected || is_choice ? GREEN : plain;
        const float half = wide("[", size) / 2 * UNIT;
        if (!is_choice || row.has_left) {
            write(painter, "[", rect.x - half, y, size, bracket < 0 ? YELLOW : color);
        }
        if (!is_choice || row.has_right) {
            write(painter, "]", rect.x + rect.w - half, y, size, bracket > 0 ? YELLOW : color);
        }
    }
}

void GameLook::drawHelp(MenuPainter& painter, const State& state) const {
    if (state.text.empty()) {
        return;
    }
    const float width = RIGHT - LEFT - 2 * HELP_INSET;
    float size = SMALL_SIZE;
    std::vector<std::string> lines;
    // A long text gets smaller letters rather than more room.
    for (;; size -= 0.5f) {
        lines.clear();
        std::string word;
        const auto addWord = [&] {
            if (!lines.empty() && wide(lines.back() + " " + word, size) <= width) {
                lines.back() += " " + word;
            } else if (!word.empty()) {
                lines.push_back(word);
            }
            word.clear();
        };
        for (const char letter : state.text) {
            letter == ' ' || letter == '\n' ? addWord() : word.push_back(letter);
        }
        addWord();
        if (static_cast<float>(lines.size()) * size * HELP_LINE / SMALL_SIZE <= HELP_LINES * HELP_LINE || size <= 5) {
            break;
        }
    }
    const float line = size * HELP_LINE / SMALL_SIZE;
    const float height = static_cast<float>(lines.size()) * line + 2 * HELP_INSET - (line - size) + 1;
    const float top = BOTTOM - height;
    painter.box(layoutRect({LEFT, top, RIGHT - LEFT, height}), SHADE);
    for (std::size_t i = 0; i < lines.size(); i++) {
        write(painter, lines[i], layoutX(LEFT + HELP_INSET), (top + HELP_INSET + static_cast<float>(i) * line) * UNIT, size, state.is_message ? GREEN : GREY);
    }
}

void GameLook::drawHints(MenuPainter& painter, const State& state) const {
    const auto draw = [&](const std::optional<SDL_FRect>& place, const char* button, const DrawColor& color, const std::string& word, bool is_pointed) {
        constexpr float BUTTON_SIZE = 9;
        if (place) {
            const float x = place->x + 3 * UNIT;
            const float middle = place->y + place->h / 2;
            write(painter, button, x, middle - BUTTON_SIZE / 2 * UNIT, BUTTON_SIZE, color);
            write(painter, word, x + (wide(button, BUTTON_SIZE) + 4) * UNIT, middle - SMALL_SIZE / 2 * UNIT, SMALL_SIZE, is_pointed ? YELLOW : HINT);
        }
    };
    draw(m_back, "B", HINT_BACK, m_menu.back.empty() ? langText("ui.back") : m_menu.back, state.points_at_back);
    draw(m_confirm, "A", HINT_CONFIRM, m_menu.confirm.empty() ? langText("ui.ok") : m_menu.confirm, state.points_at_confirm);
}

void GameLook::draw(MenuPainter& painter, const MenuList& list, const std::vector<MenuRow>& rows, const std::vector<UiRow>& script_rows, const State& state) const {
    const float slide = m_menu.background.empty() ? 0 : slideLeft(state.seconds) * SLIDE * UNIT;
    for (int i = 0; i < static_cast<int>(rows.size()); i++) {
        if (!list.isShown(i)) {
            continue;
        }
        const MenuRow& row = rows[static_cast<std::size_t>(i)];
        SDL_FRect rect = list.rowRect(i);
        SDL_FRect value = list.valueRect(i);
        rect.x -= slide;
        value.x -= slide;
        const RowPlace& place = list.placing().rows[static_cast<std::size_t>(i)];
        const bool is_selected = i == list.selected() && list.isLit() && canBeSelected(row);
        const int bracket = is_selected ? list.pointedBracket() : 0;
        if (place.is_button) {
            drawButton(painter, row, script_rows[static_cast<std::size_t>(i)].has_brackets, rect, is_selected, bracket, place.text_size, state);
        } else {
            drawRow(painter, row, rect, value, is_selected, bracket, place.text_size, state);
        }
    }
    list.drawScrollBar(painter, rows, {0.7f, 0.7f, 0.7f, 0.5f});
    drawHelp(painter, state);
    drawHints(painter, state);
}
