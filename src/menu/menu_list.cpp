#include "menu_list.hpp"

#include <cmath>

#include "menu_style.hpp"

namespace {

constexpr float TEXT_INSET = 34;
constexpr float SLIDER_WIDTH = 300, SLIDER_NUMBER_WIDTH = 150;

}  // namespace

SDL_FRect sliderRect(const SDL_FRect& value) {
    // With room for the number after it.
    const float width = std::clamp(value.w - MENU_ARROW_WIDTH - SLIDER_NUMBER_WIDTH, 40.0f, SLIDER_WIDTH);
    return {value.x + MENU_ARROW_WIDTH, value.y + value.h / 2 - 9, width, 18};
}

std::string endThatFits(const std::string& text, float width, const std::function<float(const std::string&)>& widthOf) {
    const char* begin = text.c_str();
    while (*begin != '\0' && widthOf(begin) > width) {
        SDL_StepUTF8(&begin, nullptr);
    }
    return begin;
}

void drawMenuRow(MenuPainter& painter, const MenuRow& row, const SDL_FRect& rect, const SDL_FRect& value, bool is_selected, TextStyle style) {
    constexpr float NOTE_SIZE = 0.62f;
    constexpr float NOTE_INSET = 24;
    if (is_selected) {
        painter.highlight(rect);
    }
    style.color = row.kind == RowKind::UNUSABLE ? UNUSABLE
                  : row.color                   ? *row.color
                  : row.kind == RowKind::HEADING ? RED
                  : is_selected                  ? CREAM
                                                 : DIM;
    const float text_top = rect.y + (rect.h - style.height) / 2;
    const bool has_value = !row.value.empty() || row.kind == RowKind::CHOICE || row.kind == RowKind::SLIDER;
    painter.text(has_value ? fitText(row.label, value.x + MENU_ARROW_WIDTH - rect.x - TEXT_INSET - 10, style) : row.label, rect.x + TEXT_INSET, text_top, style);
    float right = rect.x + rect.w - NOTE_INSET;
    if (!row.right.empty()) {
        painter.textRight(row.right, right, text_top, style);
        right -= textWidth(row.right, style) + NOTE_INSET;
    }
    if (row.kind == RowKind::SLIDER) {
        const SDL_FRect bar = sliderRect(value);
        painter.box(bar, {DIM.r, DIM.g, DIM.b, 0.35f});
        painter.box({bar.x, bar.y, bar.w * row.part, bar.h}, style.color);
        const float number_left = bar.x + bar.w + 24;
        painter.text(fitText(row.value, right + NOTE_INSET - number_left, style), number_left, text_top, style);
        return;
    }
    const float arrows = row.kind == RowKind::INFO || row.kind == RowKind::ACTION ? MENU_ARROW_WIDTH : MENU_ARROW_WIDTH * 2;
    const float room = right - value.x - arrows + NOTE_INSET;
    const std::string text = is_selected && row.kind == RowKind::TEXT ? endThatFits(row.value, room, [&style](const std::string& end) { return textWidth(end, style); }) : fitText(row.value, room, style);
    if (!text.empty()) {
        painter.text(text, value.x + MENU_ARROW_WIDTH, text_top, style);
    }
    if (is_selected && row.kind == RowKind::CHOICE) {
        painter.text("<", value.x + 14, text_top, style);
        painter.text(">", value.x + MENU_ARROW_WIDTH + textWidth(text, style) + 22, text_top, style);
    }
    if (is_selected && row.kind == RowKind::TEXT) {
        painter.box({value.x + MENU_ARROW_WIDTH + textWidth(text, style) + 6, text_top - 4, 3, style.height + 8}, CREAM);
    }
    if (!row.note.empty()) {
        const TextStyle small = {style.height * NOTE_SIZE, style.thickness * NOTE_SIZE, 0, RED};
        painter.textRight(row.note, rect.x + rect.w - NOTE_INSET, rect.y + (rect.h - small.height) / 2, small);
    }
}

int findRow(const std::vector<MenuRow>& rows, const std::string& label) {
    for (int row = 0; row < static_cast<int>(rows.size()); row++) {
        if (rows[row].label == label) {
            return row;
        }
    }
    return -1;
}

float MenuList::heightOf(int row) const {
    const auto number = static_cast<std::size_t>(row);
    return number < m_place.rows.size() ? m_place.rows[number].gap + m_place.rows[number].height : m_place.row_height;
}

SDL_FRect MenuList::rowRect(int row) const {
    if (const auto number = static_cast<std::size_t>(row); row >= 0 && number < m_place.rows.size()) {
        float top = m_place.top;
        for (int above = std::min(m_scroll, row); above < std::max(m_scroll, row); above++) {
            top += row > m_scroll ? heightOf(above) : -heightOf(above);
        }
        const RowPlace& own = m_place.rows[number];
        if (own.rect) {
            return *own.rect;
        }
        return {m_place.left + own.left, top + own.gap, m_place.width - own.left, own.height};
    }
    return {m_place.left, m_place.top + static_cast<float>(row - m_scroll) * m_place.row_height, m_place.width, m_place.row_height};
}

SDL_FRect MenuList::valueRect(int row) const {
    const SDL_FRect rect = rowRect(row);
    const auto number = static_cast<std::size_t>(row);
    const float left = row >= 0 && number < m_place.rows.size() ? m_place.rows[number].value_left : m_place.value_left;
    return {rect.x + left, rect.y, rect.w - left, rect.h};
}

SDL_FRect MenuList::noteRect(int row) const {
    constexpr float WIDTH = 180;
    const SDL_FRect rect = rowRect(row);
    return {rect.x + rect.w - WIDTH, rect.y, WIDTH, rect.h};
}

int MenuList::shownRows() const {
    if (m_place.rows.empty()) {
        return std::max(static_cast<int>(m_place.height / m_place.row_height + 0.01f), 1);
    }
    constexpr float ROUNDING = 0.01f;
    float height = 0;
    int count = 0;
    for (int row = m_scroll; row < static_cast<int>(m_place.rows.size()) && height + heightOf(row) <= m_place.height + ROUNDING; row++) {
        height += heightOf(row);
        count++;
    }
    return std::max(count, 1);
}

// The first of the rows that are shown when it is scrolled as far as it goes.
int MenuList::scrollEnd(const std::vector<MenuRow>& rows) const {
    const int count = static_cast<int>(rows.size());
    if (m_place.rows.empty()) {
        return std::max(count - shownRows(), 0);
    }
    constexpr float ROUNDING = 0.01f;
    float height = 0;
    int first = count;
    while (first > 0 && height + heightOf(first - 1) <= m_place.height + ROUNDING) {
        first--;
        height += heightOf(first);
    }
    return std::min(first, std::max(count - 1, 0));
}

bool MenuList::isShown(int row) const {
    const RowPlace* const own = placeOf(row);
    return (own != nullptr && own->rect) || (row >= m_scroll && row < m_scroll + shownRows());
}

SDL_FRect MenuList::listRect(const std::vector<MenuRow>& rows) const {
    if (!m_place.rows.empty()) {
        const SDL_FRect last = rowRect(std::min(m_scroll + shownRows(), static_cast<int>(rows.size())) - 1);
        return {m_place.left, m_place.top, m_place.width, last.y + last.h - m_place.top};
    }
    return {m_place.left, m_place.top, m_place.width, static_cast<float>(std::min(shownRows(), static_cast<int>(rows.size()))) * m_place.row_height};
}

SDL_FRect MenuList::scrollBarRect() const {
    const float height = m_place.rows.empty() ? static_cast<float>(shownRows()) * m_place.row_height : m_place.height;
    return {m_place.left + m_place.width - MENU_SCROLL_BAR_WIDTH, m_place.top, MENU_SCROLL_BAR_WIDTH, height};
}

bool MenuList::scroll(const std::vector<MenuRow>& rows, int count) {
    m_scroll = std::clamp(m_scroll + count, 0, scrollEnd(rows));
    return scrollEnd(rows) > 0;
}

// With the row before it, which can be a heading.
void MenuList::scrollToSelected(const std::vector<MenuRow>& rows) {
    m_scroll = std::min(m_scroll, std::max(m_selected - 1, 0));
    while (m_scroll < m_selected && !isShown(m_selected)) {
        m_scroll++;
    }
    m_scroll = std::clamp(m_scroll, 0, scrollEnd(rows));
}

void MenuList::scrollWithMouse(const std::vector<MenuRow>& rows, SDL_FPoint mouse) {
    const SDL_FRect bar = scrollBarRect();
    const float row = (mouse.y - bar.y) / bar.h * static_cast<float>(rows.size()) - static_cast<float>(shownRows()) / 2;
    m_scroll = std::clamp(static_cast<int>(std::lround(row)), 0, scrollEnd(rows));
}

// Round from one end to the other. What has no row to select just scrolls.
void MenuList::move(const std::vector<MenuRow>& rows, int direction) {
    if (std::ranges::none_of(rows, canBeSelected)) {
        scroll(rows, direction);
        return;
    }
    // Before it goes round, whatever can only be read at that end comes into sight.
    const int step = direction > 0 ? 1 : -1;
    int next = m_selected + step;
    while (next >= 0 && next < static_cast<int>(rows.size()) && !canBeSelected(rows[next])) {
        next += step;
    }
    const bool is_at_end = next < 0 || next >= static_cast<int>(rows.size());
    if (is_at_end && (step > 0 ? m_scroll < scrollEnd(rows) : m_scroll > 0)) {
        scroll(rows, step);
        return;
    }
    const int count = static_cast<int>(rows.size());
    do {
        m_selected = (m_selected + direction + count) % count;
    } while (!canBeSelected(rows[m_selected]));
    scrollToSelected(rows);
}

// To the nearest row on that side, rather one straight ahead. Without any it goes round, to the farthest one on the other side.
void MenuList::moveTowards(const std::vector<MenuRow>& rows, int right, int down) {
    constexpr float BESIDE = 3;  // so much worse is a row beside the way than one as far along it
    const SDL_FRect from = rowRect(m_selected);
    int best = -1;
    bool is_ahead = false;
    float least = 0;
    for (int row = 0; row < static_cast<int>(rows.size()); row++) {
        if (row == m_selected || !canBeSelected(rows[static_cast<std::size_t>(row)])) {
            continue;
        }
        const SDL_FRect to = rowRect(row);
        const float across = to.x + to.w / 2 - from.x - from.w / 2;
        const float below = to.y + to.h / 2 - from.y - from.h / 2;
        const float ahead = right != 0 ? across * static_cast<float>(right) : below * static_cast<float>(down);
        // Rows that lie over each other are straight ahead, however long they are.
        const float gap = right != 0 ? std::max({from.y - to.y - to.h, to.y - from.y - from.h, 0.0f}) : std::max({from.x - to.x - to.w, to.x - from.x - from.w, 0.0f});
        const float beside = gap + std::abs(right != 0 ? below : across) / 100;
        const bool is_this_ahead = ahead > 1;
        const bool is_behind = ahead < -1;
        if (!is_this_ahead && !is_behind) {
            continue;
        }
        const float distance = ahead + BESIDE * beside;
        if (best < 0 || is_this_ahead > is_ahead || (is_this_ahead == is_ahead && distance < least)) {
            best = row;
            is_ahead = is_this_ahead;
            least = distance;
        }
    }
    if (best >= 0) {
        m_selected = best;
        scrollToSelected(rows);
    }
}

int MenuList::bracketAt(const MenuRow& row, SDL_FPoint mouse) const {
    if (row.kind != RowKind::CHOICE) {
        return 0;
    }
    const RowPlace* const own = placeOf(m_selected);
    if (own != nullptr && own->is_button) {
        const SDL_FRect rect = rowRect(m_selected);
        const bool is_between = mouse.x >= rect.x + rect.w / 4 && mouse.x < rect.x + rect.w * 3 / 4;
        return is_between && row.up_down ? 0 : mouse.x < rect.x + rect.w / 4 ? -1 : 1;
    }
    const float value_left = valueRect(m_selected).x;
    return mouse.x >= value_left && mouse.x < value_left + MENU_ARROW_WIDTH ? -1 : 1;
}

bool MenuList::act(const std::vector<MenuRow>& rows, const MenuPress& press) {
    if (rows.empty()) {
        return false;
    }
    m_selected = std::min(m_selected, static_cast<int>(rows.size()) - 1);
    const MenuRow& row = rows[m_selected];
    if (press.action != MenuAction::NONE) {
        m_bracket = 0;
    }
    switch (press.action) {
        case MenuAction::UP:
        case MenuAction::DOWN: {
            const int down = press.action == MenuAction::DOWN ? 1 : -1;
            row.up_down ? row.up_down(down) : hasPlacedRows() ? moveTowards(rows, 0, down) : move(rows, down);
            return true;
        }
        case MenuAction::LEFT:
        case MenuAction::RIGHT:
            if ((row.kind == RowKind::CHOICE || row.kind == RowKind::SLIDER) && row.change && (press.action == MenuAction::LEFT ? row.has_left : row.has_right)) {
                row.change(press.action == MenuAction::LEFT ? -1 : 1);
            } else if (row.kind != RowKind::CHOICE && row.kind != RowKind::SLIDER && hasPlacedRows()) {
                moveTowards(rows, press.action == MenuAction::LEFT ? -1 : 1, 0);
            }
            return true;
        case MenuAction::CONFIRM:
            if (!canBeSelected(row)) {
                return false;
            }
            if (row.use) {
                if (!press.repeat) {
                    row.use();
                }
                return true;
            }
            if (!press.repeat && row.change && row.kind != RowKind::SLIDER) {
                row.change(1);
            }
            return true;
        default: return false;
    }
}

bool MenuList::pointAt(const std::vector<MenuRow>& rows, SDL_FPoint mouse) {
    for (int row = 0; row < static_cast<int>(rows.size()); row++) {
        SDL_FRect rect = rowRect(row);
        if (const RowPlace* const own = placeOf(row); own != nullptr && own->is_button) {
            rect = {rect.x - own->bracket_width / 2, rect.y, rect.w + own->bracket_width, rect.h};
        }
        if (isShown(row) && canBeSelected(rows[row]) && SDL_PointInRectFloat(&mouse, &rect)) {
            m_selected = row;
            m_is_lit = true;
            m_bracket = bracketAt(rows[row], mouse);
            return true;
        }
    }
    return false;
}

bool MenuList::drag(const std::vector<MenuRow>& rows, SDL_FPoint mouse) {
    if (m_held == Held::SCROLL_BAR) {
        scrollWithMouse(rows, mouse);
    } else if (m_held == Held::SLIDER && m_selected < static_cast<int>(rows.size()) && rows[m_selected].slide) {
        SDL_FRect value = valueRect(m_selected);
        value.w -= scrollEnd(rows) > 0 ? MENU_SCROLL_BAR_WIDTH : 0;
        const SDL_FRect bar = sliderRect(value);
        rows[m_selected].slide(std::clamp((mouse.x - bar.x) / bar.w, 0.0f, 1.0f));
    }
    return m_held != Held::NOTHING;
}

bool MenuList::click(const std::vector<MenuRow>& rows, SDL_FPoint mouse) {
    if (const SDL_FRect bar = scrollBarRect(); scrollEnd(rows) > 0 && SDL_PointInRectFloat(&mouse, &bar)) {
        m_held = Held::SCROLL_BAR;
        return drag(rows, mouse);
    }
    if (!pointAt(rows, mouse)) {
        return false;
    }
    const MenuRow& row = rows[m_selected];
    const float value_left = valueRect(m_selected).x;
    if (row.kind == RowKind::SLIDER) {
        if (mouse.x >= value_left) {
            m_held = Held::SLIDER;
            drag(rows, mouse);
        }
        return true;
    }
    if (const RowPlace* const own = placeOf(m_selected); own != nullptr && own->is_button && row.kind == RowKind::CHOICE) {
        if (m_bracket == 0) {
            row.up_down(1);
        } else if (row.change) {
            row.change(m_bracket);
        }
        return true;
    }
    const bool on_left_arrow = m_bracket < 0;
    const bool is_text = row.kind == RowKind::TEXT && mouse.x < noteRect(m_selected).x;
    // At its last choice a click goes round to the first, so that the mouse gets at all of them.
    if (row.change && !is_text && (!on_left_arrow || row.has_left)) {
        row.change(on_left_arrow ? -1 : 1);
    }
    return true;
}

void MenuList::draw(MenuPainter& painter, const std::vector<MenuRow>& rows) const {
    const bool has_scroll_bar = scrollEnd(rows) > 0;
    const float bar_width = has_scroll_bar ? MENU_SCROLL_BAR_WIDTH : 0;
    for (int row = 0; row < static_cast<int>(rows.size()); row++) {
        if (isShown(row)) {
            SDL_FRect rect = rowRect(row);
            SDL_FRect value = valueRect(row);
            rect.w -= bar_width;
            value.w -= bar_width;
            drawMenuRow(painter, rows[row], rect, value, row == m_selected && isLit() && canBeSelected(rows[row]), m_place.style);
        }
    }
    drawScrollBar(painter, rows, RED);
}

void MenuList::drawScrollBar(MenuPainter& painter, const std::vector<MenuRow>& rows, const SDL_FColor& color) const {
    if (scrollEnd(rows) > 0) {
        const SDL_FRect bar = scrollBarRect();
        const float row_height = bar.h / static_cast<float>(rows.size());
        painter.box(bar, {DIM.r, DIM.g, DIM.b, 0.25f});
        painter.box({bar.x, bar.y + static_cast<float>(m_scroll) * row_height, bar.w, static_cast<float>(shownRows()) * row_height},
                    m_held == Held::SCROLL_BAR ? CREAM : color);
    }
}
