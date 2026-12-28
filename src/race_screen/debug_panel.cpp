#include "debug_panel.hpp"

#include <algorithm>
#include <cmath>

#include "core/lang.hpp"
#include "menu/menu_style.hpp"
#include "race_input.hpp"

namespace {

constexpr const char* TAB_KEYS[DEBUG_TAB_COUNT] = {"debug.tab.sky",          "debug.tab.road",      "debug.tab.riders",   "debug.tab.race",
                                                   "settings.tabs.graphics", "settings.tabs.audio", "settings.tabs.bugs", "settings.tabs.gameplay"};

constexpr SDL_FRect PANEL = {16, 16, 700, 1048};
constexpr float INSET = 14;
constexpr float BUTTON_HEIGHT = 40, GAP = 4;
constexpr float TABS_TOP = PANEL.y + 60;
constexpr int TABS_IN_ROW = 4;
constexpr float NUMBERS_TOP = TABS_TOP + 2 * (BUTTON_HEIGHT + GAP) + 8;
constexpr float NUMBERS_LINE = 22;
constexpr float ROWS_TOP = NUMBERS_TOP + 3 * NUMBERS_LINE + 8;
constexpr float ROW_HEIGHT = 44;
constexpr float HELP_HEIGHT = 128, HELP_LINE = 22;
constexpr float ROWS_BOTTOM = PANEL.y + PANEL.h - HELP_HEIGHT;
constexpr float SCROLL_BAR = 10;
constexpr float CONTROL_WIDTH = 360;  // of a row: what one clicks
constexpr float SLIDER_WIDTH = 230;
constexpr float ARROW = 38;

// Seen through a little, as what changes is behind it.
constexpr SDL_FColor BEHIND = {PLATE.r, PLATE.g, PLATE.b, 0.80f};
constexpr TextStyle TITLE = {26, 4.4f, 0, CREAM};
constexpr TextStyle NUMBERS = {15, 2.4f, 0, CREAM, false};
constexpr TextStyle ROW_TEXT = {18, 3, 0, DIM, false};
constexpr TextStyle HEADING_TEXT = {16, 2.7f, 0, ORANGE, false};
constexpr TextStyle HELP_TEXT = {16, 2.5f, 0, CREAM, false};

bool isIn(const SDL_FRect& rect, SDL_FPoint point) { return SDL_PointInRectFloat(&point, &rect); }

// Null if there is none with that number.
const MenuRow* rowAt(const std::vector<MenuRow>& rows, int number) {
    return number >= 0 && number < static_cast<int>(rows.size()) ? &rows[static_cast<std::size_t>(number)] : nullptr;
}

// Here a volume is a slider like all others.
MenuRow asSlider(const MenuRow& volume) {
    MenuRow row = volume;
    row.kind = RowKind::SLIDER;
    row.part = static_cast<float>(volume.level) / VOLUME_MAX;
    row.value = std::to_string(volume.level);
    row.slide = [set = volume.set_level](float part) { set(static_cast<int>(std::lround(part * VOLUME_MAX))); };
    return row;
}

}  // namespace

DebugPanel::DebugPanel(MenuPlace& place, RaceDriver& driver, Settings& settings, const std::string& settings_path, RaceChoices& next, const RaceChoices& now, int player)
    : m_place(place), m_driver(driver), m_rows(driver, settings, now, player), m_settings_menu(place, settings, settings_path, next), m_player(player) {}

std::vector<MenuRow> DebugPanel::rows() {
    std::vector<MenuRow> rows;
    switch (m_tab) {
        case DEBUG_SKY: return m_rows.skyRows();
        case DEBUG_ROAD: return m_rows.roadRows();
        case DEBUG_RIDERS: return m_rows.riderRows();
        case DEBUG_RACE: return m_rows.raceRows();
        case DEBUG_GRAPHICS: rows = m_settings_menu.rowsOf(TAB_GRAPHICS); break;
        case DEBUG_SOUND: rows = m_settings_menu.rowsOf(TAB_AUDIO); break;
        case DEBUG_BUGS: rows = m_settings_menu.rowsOf(TAB_BUGS); break;
        default: rows = m_settings_menu.rowsOf(TAB_GAMEPLAY); break;
    }
    for (MenuRow& row : rows) {
        if (row.kind == RowKind::VOLUME) {
            row = asSlider(row);
        }
    }
    return rows;
}

void DebugPanel::giveKeys(bool has_keys) {
    m_has_keys = has_keys;
    if (has_keys) {
        m_input.ignorePushedSticks();
        if (m_row < 0) {
            moveRow(1);
        }
    }
}

// --- Changing something ---

void DebugPanel::openTab(int tab) {
    m_tab = (tab + DEBUG_TAB_COUNT) % DEBUG_TAB_COUNT;
    m_row = -1;
    m_scroll = 0;
    if (m_has_keys) {
        moveRow(1);
    }
}

// The settings are saved with each change, the race's own rows aren't settings.
void DebugPanel::change(const MenuRow& row, int direction) {
    if (!row.change) {
        return;
    }
    if (m_tab >= DEBUG_GRAPHICS) {
        m_settings_menu.change(row, direction);
    } else {
        row.change(direction);
    }
}

void DebugPanel::slide(const MenuRow& row, float across) {
    row.slide(std::clamp(across, 0.0f, 1.0f));
    if (m_tab >= DEBUG_GRAPHICS) {
        change(row, 0);  // which only saves it
    }
}

// --- Input ---

bool DebugPanel::handleEvent(const SDL_Event& event) {
    if (!isMouse(event) && !m_has_keys) {
        const bool is_escape = event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_ESCAPE;
        m_wants_close |= is_escape;
        return is_escape;
    }
    const MenuPress press = m_input.read(event);
    if (m_has_keys && MenuInput::isTremble(event)) {
        return true;
    }
    if (!isMouse(event)) {
        act(press.action);
        return true;
    }
    if (event.type == SDL_EVENT_MOUSE_BUTTON_UP) {
        m_dragged = Dragged::NOTHING;
        return false;
    }
    float x = event.motion.x, y = event.motion.y;
    if (event.type == SDL_EVENT_MOUSE_WHEEL) {
        x = event.wheel.mouse_x;
        y = event.wheel.mouse_y;
    } else if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
        x = event.button.x;
        y = event.button.y;
    }
    const SDL_FPoint mouse = m_place.toLayout(x, y);
    if (m_dragged != Dragged::NOTHING && event.type == SDL_EVENT_MOUSE_MOTION) {
        drag(mouse);
        return true;
    }
    point(mouse);
    if (!isIn(PANEL, mouse)) {
        return false;
    }
    if (event.type == SDL_EVENT_MOUSE_WHEEL) {
        scroll(event.wheel.y > 0 ? -2 : event.wheel.y < 0 ? 2 : 0);
        point(mouse);
    } else if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN && event.button.button == SDL_BUTTON_LEFT) {
        click(mouse);
    } else if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN && event.button.button == SDL_BUTTON_RIGHT) {
        m_wants_close = true;
    }
    return true;
}

void DebugPanel::act(MenuAction action) {
    m_pointed = Pointed::NOTHING;
    const std::vector<MenuRow> all = rows();
    const MenuRow* const row = rowAt(all, m_row);
    switch (action) {
        case MenuAction::UP: moveRow(-1); break;
        case MenuAction::DOWN: moveRow(1); break;
        case MenuAction::PREVIOUS_TAB: openTab(m_tab - 1); break;
        case MenuAction::NEXT_TAB: openTab(m_tab + 1); break;
        case MenuAction::LEFT:
        case MenuAction::RIGHT:
            if (row != nullptr && (row->kind == RowKind::CHOICE || row->kind == RowKind::SLIDER)) {
                change(*row, action == MenuAction::LEFT ? -1 : 1);
            }
            break;
        case MenuAction::CONFIRM:
            if (row != nullptr) {
                change(*row, 1);
            }
            break;
        case MenuAction::BACK: m_wants_close = true; break;
        default: break;
    }
}

void DebugPanel::moveRow(int direction) {
    const std::vector<MenuRow> all = rows();
    const int count = static_cast<int>(all.size());
    int row = m_row < 0 && direction < 0 ? 0 : m_row;
    for (int tries = 0; tries < count; tries++) {
        row = (row + direction + count) % count;
        if (canBeSelected(all[static_cast<std::size_t>(row)])) {
            m_row = row;
            m_pointed_choice = -1;
            scrollTo(row);
            return;
        }
    }
}

void DebugPanel::point(SDL_FPoint mouse) {
    m_pointed = isIn(closeRect(), mouse) ? Pointed::CLOSE : isIn(keysRect(), mouse) ? Pointed::KEYS : Pointed::NOTHING;
    for (int tab = 0; tab < DEBUG_TAB_COUNT; tab++) {
        if (isIn(tabRect(tab), mouse)) {
            m_pointed = Pointed::TAB;
            m_pointed_tab = tab;
        }
    }
    const std::vector<MenuRow> all = rows();
    for (int i = m_scroll; i < static_cast<int>(all.size()) && isShown(i); i++) {
        const MenuRow& row = all[static_cast<std::size_t>(i)];
        if (!isIn(rowRect(i), mouse) || !canBeSelected(row)) {
            continue;
        }
        m_pointed = Pointed::ROW;
        m_row = i;
        m_pointed_choice = -1;
        if (row.kind == RowKind::CHOICE) {
            const std::vector<SDL_FRect> buttons = choiceRectsOf(row, rowRect(i));
            const auto button = std::ranges::find_if(buttons, [&](const SDL_FRect& rect) { return isIn(rect, mouse); });
            m_pointed_choice = button == buttons.end() ? -1 : static_cast<int>(button - buttons.begin());
        }
    }
}

void DebugPanel::click(SDL_FPoint mouse) {
    switch (m_pointed) {
        case Pointed::CLOSE: m_wants_close = true; break;
        case Pointed::KEYS: giveKeys(!m_has_keys); break;
        case Pointed::TAB: openTab(m_pointed_tab); break;
        case Pointed::ROW: clickRow(mouse); break;
        case Pointed::NOTHING:
            if (scrollEnd() > 0 && mouse.x >= scrollBarRect().x - GAP && mouse.y >= ROWS_TOP && mouse.y < ROWS_BOTTOM) {
                m_dragged = Dragged::SCROLL_BAR;
                drag(mouse);
            }
            break;
    }
}

void DebugPanel::clickRow(SDL_FPoint mouse) {
    const MenuRow row = rows()[static_cast<std::size_t>(m_row)];
    if (row.kind == RowKind::SLIDER) {
        const SDL_FRect bar = barRect(rowRect(m_row));
        if (mouse.x >= bar.x - INSET && mouse.x <= bar.x + bar.w + INSET) {
            m_dragged = Dragged::SLIDER;
            drag(mouse);
        }
    } else if (row.kind == RowKind::CHOICE) {
        const std::vector<SDL_FRect> buttons = choiceRectsOf(row, rowRect(m_row));
        const bool shows_all = showsAll(row, rowRect(m_row));
        if (m_pointed_choice < 0) {
            if (mouse.x < buttons[0].x) {
                change(row, 1);  // on its name; between the buttons it is just a miss
            }
        } else if (!shows_all) {
            change(row, m_pointed_choice == 0 ? -1 : 1);
        } else if (m_pointed_choice != row.chosen) {
            change(row, m_pointed_choice - row.chosen);
        }
    } else {
        change(row, 1);
    }
}

void DebugPanel::drag(SDL_FPoint mouse) {
    if (m_dragged == Dragged::SCROLL_BAR) {
        const SDL_FRect bar = scrollBarRect();
        const float across = std::clamp((mouse.y - bar.y) / bar.h, 0.0f, 1.0f);
        m_scroll = static_cast<int>(std::lround(across * static_cast<float>(scrollEnd())));
        return;
    }
    const std::vector<MenuRow> all = rows();
    if (const MenuRow* const row = rowAt(all, m_row); row != nullptr && row->kind == RowKind::SLIDER) {
        const SDL_FRect bar = barRect(rowRect(m_row));
        slide(*row, (mouse.x - bar.x) / bar.w);
    }
}

// --- Where everything is ---

int DebugPanel::rowsShown() { return static_cast<int>((ROWS_BOTTOM - ROWS_TOP) / ROW_HEIGHT); }

int DebugPanel::scrollEnd() { return std::max(static_cast<int>(rows().size()) - rowsShown(), 0); }

void DebugPanel::scroll(int rows) { m_scroll = std::clamp(m_scroll + rows, 0, scrollEnd()); }

// With the heading above it, if that is the row before.
void DebugPanel::scrollTo(int row) { m_scroll = std::clamp(m_scroll, std::max(row - rowsShown() + 1, 0), std::max(row - 1, 0)); }

SDL_FRect DebugPanel::closeRect() { return {PANEL.x + PANEL.w - INSET - BUTTON_HEIGHT, PANEL.y + 10, BUTTON_HEIGHT, BUTTON_HEIGHT}; }

SDL_FRect DebugPanel::keysRect() {
    constexpr float WIDTH = 270;
    const SDL_FRect close = closeRect();
    return {close.x - GAP - WIDTH, close.y, WIDTH, BUTTON_HEIGHT};
}

SDL_FRect DebugPanel::tabRect(int tab) {
    constexpr float WIDTH = (PANEL.w - 2 * INSET - (TABS_IN_ROW - 1) * GAP) / TABS_IN_ROW;
    return {PANEL.x + INSET + static_cast<float>(tab % TABS_IN_ROW) * (WIDTH + GAP), TABS_TOP + static_cast<float>(tab / TABS_IN_ROW) * (BUTTON_HEIGHT + GAP), WIDTH, BUTTON_HEIGHT};
}

SDL_FRect DebugPanel::rowRect(int row) const {
    return {PANEL.x + GAP, ROWS_TOP + static_cast<float>(row - m_scroll) * ROW_HEIGHT, PANEL.w - 4 * GAP - SCROLL_BAR, ROW_HEIGHT};
}

SDL_FRect DebugPanel::scrollBarRect() {
    return {PANEL.x + PANEL.w - GAP - SCROLL_BAR, ROWS_TOP, SCROLL_BAR, static_cast<float>(rowsShown()) * ROW_HEIGHT};
}

SDL_FRect DebugPanel::barRect(const SDL_FRect& row) {
    constexpr float HEIGHT = 18;
    return {row.x + row.w - CONTROL_WIDTH, row.y + (row.h - HEIGHT) / 2, SLIDER_WIDTH, HEIGHT};
}

bool DebugPanel::showsAll(const MenuRow& row, const SDL_FRect& rect) {
    const std::vector<SDL_FRect> all = choiceRects(row.choices, {rect.x, rect.y, rect.w - INSET, rect.h});
    return !all.empty() && all[0].x >= rect.x + rect.w - CONTROL_WIDTH;
}

std::vector<SDL_FRect> DebugPanel::choiceRectsOf(const MenuRow& row, const SDL_FRect& rect) {
    if (showsAll(row, rect)) {
        return choiceRects(row.choices, {rect.x, rect.y, rect.w - INSET, rect.h});
    }
    const float right = rect.x + rect.w - INSET, left = rect.x + rect.w - CONTROL_WIDTH;
    const float top = rect.y + (rect.h - ARROW) / 2;
    return {{left, top, ARROW, ARROW}, {right - ARROW, top, ARROW, ARROW}};
}

// --- Drawing ---

void DebugPanel::draw(MenuPainter& painter, int frame_rate) {
    const std::vector<MenuRow> all = rows();
    m_scroll = std::clamp(m_scroll, 0, scrollEnd());
    painter.box(PANEL, BEHIND);
    painter.text(langText("debug.title"), PANEL.x + INSET, PANEL.y + 17, TITLE);
    const char* const keys_text = m_driver.canStop() ? (m_has_keys ? "debug.go_on" : "debug.stand_still") : (m_has_keys ? "debug.keys.ride" : "debug.keys.here");
    painter.choiceButton(langText(keys_text), keysRect(), m_has_keys ? ButtonLook::CHOSEN : m_pointed == Pointed::KEYS ? ButtonLook::POINTED : ButtonLook::PLAIN);
    painter.choiceButton("X", closeRect(), m_pointed == Pointed::CLOSE ? ButtonLook::POINTED : ButtonLook::PLAIN);
    for (int tab = 0; tab < DEBUG_TAB_COUNT; tab++) {
        const bool is_pointed = m_pointed == Pointed::TAB && m_pointed_tab == tab;
        painter.choiceButton(langText(TAB_KEYS[tab]), tabRect(tab), tab == m_tab ? ButtonLook::CHOSEN : is_pointed ? ButtonLook::POINTED : ButtonLook::PLAIN);
    }
    float top = NUMBERS_TOP;
    for (const std::string& line : m_rows.numbers(frame_rate)) {
        painter.text(line, PANEL.x + INSET, top, NUMBERS);
        top += NUMBERS_LINE;
    }
    for (int i = m_scroll; i < static_cast<int>(all.size()) && isShown(i); i++) {
        drawRow(painter, all[static_cast<std::size_t>(i)], i);
    }
    if (const int end = scrollEnd(); end > 0) {
        const SDL_FRect bar = scrollBarRect();
        const float shown = bar.h * static_cast<float>(rowsShown()) / static_cast<float>(all.size());
        painter.box(bar, BUTTON);
        painter.box({bar.x, bar.y + (bar.h - shown) * static_cast<float>(m_scroll) / static_cast<float>(end), bar.w, shown}, RED);
    }
    const MenuRow* const used = rowAt(all, m_row);
    const std::string help = used != nullptr ? used->help : langText("debug.help");
    const SDL_FRect help_place = {PANEL.x, ROWS_BOTTOM, PANEL.w, HELP_HEIGHT};
    painter.box(help_place, PLATE_LIGHT);
    painter.clipTo(help_place);
    painter.lines(help, PANEL.x + INSET, ROWS_BOTTOM + 10, PANEL.w - 2 * INSET, HELP_LINE, HELP_TEXT);
    painter.clipToAll();
}

void DebugPanel::drawRow(MenuPainter& painter, const MenuRow& row, int index) {
    const SDL_FRect rect = rowRect(index);
    if (row.kind == RowKind::HEADING) {
        painter.text(row.label, rect.x + GAP, rect.y + rect.h - HEADING_TEXT.height - 8, HEADING_TEXT);
        return;
    }
    const bool is_used = index == m_row && (m_has_keys || m_pointed == Pointed::ROW || m_dragged == Dragged::SLIDER);
    if (is_used) {
        painter.box(rect, ROW_IN_USE);
    }
    TextStyle style = ROW_TEXT;
    style.color = row.kind == RowKind::UNUSABLE ? UNUSABLE : CREAM;
    const float left = rect.x + INSET, right = rect.x + rect.w - INSET;
    const float text_top = rect.y + (rect.h - style.height) / 2;
    float label_right = right;
    if (row.kind == RowKind::CHOICE) {
        drawChoices(painter, row, rect, is_used && m_pointed == Pointed::ROW ? m_pointed_choice : -1);
        label_right = choiceRectsOf(row, rect)[0].x;
    } else if (row.kind == RowKind::SLIDER) {
        const SDL_FRect bar = barRect(rect);
        painter.box(bar, BUTTON_POINTED);
        painter.box({bar.x, bar.y, bar.w * row.part, bar.h}, is_used ? RED : DIM);
        painter.box({bar.x + bar.w * row.part - 5, bar.y - 6, 10, bar.h + 12}, CREAM);
        painter.textInside(row.value, {bar.x + bar.w + INSET, rect.y, right - bar.x - bar.w - INSET, rect.h}, style, false);
        label_right = bar.x;
    } else if (row.kind == RowKind::ACTION) {
        painter.box({rect.x + GAP, rect.y + 3, rect.w - 2 * GAP, rect.h - 6}, is_used ? BUTTON_POINTED : BUTTON);
    } else if (!row.value.empty()) {
        painter.textRight(row.value, right, text_top, style);
        label_right = right - textWidth(row.value, style);
    }
    painter.textInside(row.label, {left, rect.y, label_right - INSET - left, rect.h}, style, false);
}

void DebugPanel::drawChoices(MenuPainter& painter, const MenuRow& row, const SDL_FRect& rect, int pointed) {
    const std::vector<SDL_FRect> buttons = choiceRectsOf(row, rect);
    const bool shows_all = showsAll(row, rect);
    for (int i = 0; i < static_cast<int>(buttons.size()); i++) {
        const std::string label = shows_all ? row.choices[static_cast<std::size_t>(i)] : i == 0 ? "<" : ">";
        painter.choiceButton(label, buttons[static_cast<std::size_t>(i)], shows_all && i == row.chosen ? ButtonLook::CHOSEN : i == pointed ? ButtonLook::POINTED : ButtonLook::PLAIN);
    }
    if (!shows_all) {
        TextStyle style = ROW_TEXT;
        style.color = CREAM;
        const float left = buttons[0].x + buttons[0].w + GAP;
        painter.textInside(row.value, {left, rect.y, buttons[1].x - GAP - left, rect.h}, style, true);
    }
}
