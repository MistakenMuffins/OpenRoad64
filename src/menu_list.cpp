#include "menu_list.hpp"

#include "menu_style.hpp"

namespace {

constexpr float TEXT_INSET = 34;

bool canBeSelected(const MenuRow& row) { return row.kind != RowKind::HEADING; }

}  // namespace

void drawMenuRow(MenuPainter& painter, const MenuRow& row, const SDL_FRect& rect, const SDL_FRect& value, bool is_selected, TextStyle style) {
    constexpr float NOTE_SIZE = 0.62f;
    constexpr float NOTE_INSET = 24;
    if (is_selected) {
        painter.highlight(rect);
    }
    style.color = row.kind == RowKind::UNUSABLE ? UNUSABLE : row.kind == RowKind::HEADING ? RED : is_selected ? CREAM : DIM;
    const float text_top = rect.y + (rect.h - style.height) / 2;
    painter.text(row.label, rect.x + TEXT_INSET, text_top, style);
    const std::string text = fitText(row.value, value.w - MENU_ARROW_WIDTH * 2, style);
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

SDL_FRect MenuList::rowRect(int row) const {
    return {m_place.left, m_place.top + static_cast<float>(row) * m_place.row_height, m_place.width, m_place.row_height};
}

SDL_FRect MenuList::valueRect(int row) const {
    const SDL_FRect rect = rowRect(row);
    return {rect.x + m_place.value_left, rect.y, rect.w - m_place.value_left, rect.h};
}

SDL_FRect MenuList::noteRect(int row) const {
    constexpr float WIDTH = 180;
    const SDL_FRect rect = rowRect(row);
    return {rect.x + rect.w - WIDTH, rect.y, WIDTH, rect.h};
}

void MenuList::move(const std::vector<MenuRow>& rows, int direction) {
    const int count = static_cast<int>(rows.size());
    do {
        m_selected = (m_selected + direction + count) % count;
    } while (!canBeSelected(rows[m_selected]));
}

bool MenuList::act(const std::vector<MenuRow>& rows, const MenuPress& press) {
    const MenuRow& row = rows[m_selected];
    switch (press.action) {
        case MenuAction::UP: move(rows, -1); return true;
        case MenuAction::DOWN: move(rows, 1); return true;
        case MenuAction::LEFT:
        case MenuAction::RIGHT:
            if (row.kind == RowKind::CHOICE) {
                row.change(press.action == MenuAction::LEFT ? -1 : 1);
            }
            return true;
        case MenuAction::CONFIRM:
            if (!press.repeat && row.change) {
                row.change(1);
            }
            return true;
        default: return false;
    }
}

bool MenuList::pointAt(const std::vector<MenuRow>& rows, SDL_FPoint mouse) {
    for (int row = 0; row < static_cast<int>(rows.size()); row++) {
        const SDL_FRect rect = rowRect(row);
        if (canBeSelected(rows[row]) && SDL_PointInRectFloat(&mouse, &rect)) {
            m_selected = row;
            return true;
        }
    }
    return false;
}

bool MenuList::click(const std::vector<MenuRow>& rows, SDL_FPoint mouse) {
    if (!pointAt(rows, mouse)) {
        return false;
    }
    const MenuRow& row = rows[m_selected];
    const float value_left = valueRect(m_selected).x;
    const bool on_left_arrow = row.kind == RowKind::CHOICE && mouse.x >= value_left && mouse.x < value_left + MENU_ARROW_WIDTH;
    const bool is_text = row.kind == RowKind::TEXT && mouse.x < noteRect(m_selected).x;
    if (row.change && !is_text) {
        row.change(on_left_arrow ? -1 : 1);
    }
    return true;
}

void MenuList::draw(MenuPainter& painter, const std::vector<MenuRow>& rows) const {
    for (int row = 0; row < static_cast<int>(rows.size()); row++) {
        drawMenuRow(painter, rows[row], rowRect(row), valueRect(row), row == m_selected, m_place.style);
    }
}
