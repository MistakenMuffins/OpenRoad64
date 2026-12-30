#include "script_menu.hpp"

#include <algorithm>
#include <optional>

#include "core/lang.hpp"
#include "debug/log.hpp"
#include "menu_style.hpp"

namespace {

constexpr float UNITS = SCREEN_HEIGHT / VIEW_HEIGHT;  // layout units for each of a script's
constexpr float ROW_HEIGHT = 74, LOWEST_ROW = 49;     // many rows are less high, and then they scroll
constexpr float TEXT_INSET = 34;
constexpr float HELP_LINE_HEIGHT = 32;
constexpr SDL_FColor PANEL = {0.03f, 0.015f, 0.015f, 0.80f};
constexpr TextStyle TITLE_TEXT = {44, 7.5f, 0, CREAM};
constexpr TextStyle STATUS_TEXT = {21, 3.2f, 0, CREAM};
constexpr float STATUS_HEIGHT = 40;

// A page, which fills the window.
constexpr float PAGE_WIDTH = 1248, PAGE_VALUE_LEFT = 460;
constexpr float TITLE_TOP = 60, STATUS_TOP = 128;
constexpr float ROWS_TOP = 168, ROWS_HEIGHT = 785;
constexpr float HELP_BOTTOM = 1024;
// A panel in the middle or at the bottom.
constexpr float PANEL_WIDTH = 760, PANEL_VALUE_LEFT = 480, WIDE_VALUE_LEFT = 300;  // for sliders and what is typed
constexpr float PANEL_TITLE_HEIGHT = 120, PANEL_TITLE_TOP = 36;
constexpr float PANEL_MARGIN = 70, PANEL_BOTTOM = 30;

constexpr int WHEEL_ROWS = 3;
constexpr double SECOND = 1e9;  // in nanoseconds

// Of a panel.
float titleHeight(const UiMenu& menu) { return (menu.title.empty() ? 0 : PANEL_TITLE_HEIGHT) + (menu.status.empty() ? 0 : STATUS_HEIGHT); }

MenuRow toMenuRow(const UiRow& row) {
    constexpr RowKind KINDS[] = {RowKind::ACTION, RowKind::CHOICE, RowKind::SLIDER, RowKind::TEXT, RowKind::HEADING, RowKind::INFO, RowKind::SPACE};
    static_assert(std::size(KINDS) == ROW_TYPE_COUNT);
    MenuRow result;
    result.kind = KINDS[static_cast<std::size_t>(row.type)];
    if (!row.is_enabled && canBeSelected(result)) {
        result.kind = RowKind::UNUSABLE;
    }
    result.label = row.label;
    result.value = row.value;
    result.help = row.help;
    result.note = row.note;
    result.key = row.key;
    result.right = row.right;
    result.has_left = row.has_left;
    result.has_right = row.has_right;
    if (row.color) {
        result.color = SDL_FColor{row.color->red, row.color->green, row.color->blue, row.color->alpha};
    }
    if (row.type == RowType::ACTION && row.use) {
        result.change = [use = row.use](int) { use(); };
    } else {
        result.change = row.change;
    }
    if (row.type == RowType::CHOICE) {
        result.use = row.use;
        result.up_down = row.up_down;
    }
    if (row.type == RowType::SLIDER) {
        const float range = row.most - row.least;
        result.part = std::clamp((row.number - row.least) / range, 0.0f, 1.0f);
        if (row.slide) {
            result.slide = [slide = row.slide, least = row.least, range](float part) { slide(least + part * range); };
        }
    }
    return result;
}

}  // namespace

ScriptMenu::~ScriptMenu() {
    if (SDL_TextInputActive(m_place.window())) {
        SDL_StopTextInput(m_place.window());
    }
}

void ScriptMenu::showMessage(const std::string& message) {
    look();  // a menu that has just opened has nothing to say yet
    m_message = message;
}

void ScriptMenu::select(const std::string& key) {
    if (isOpen()) {
        m_ui.scripts().openMenus().back().select = key;
    }
}

// --- What is shown ---

ScriptMenu::Shown ScriptMenu::look() {
    Shown shown;
    if (!isOpen()) {
        return shown;
    }
    UiScripts::OpenMenu open = m_ui.scripts().openMenus().back();
    shown.id = open.id;
    const std::optional<UiMenu> menu = m_ui.scripts().menu(open.id);
    std::optional<std::vector<UiRow>> script_rows = menu ? m_ui.scripts().rows(open.id) : std::nullopt;
    if (menu && script_rows) {
        shown.menu = *menu;
        shown.script_rows = std::move(*script_rows);
        for (const UiRow& row : shown.script_rows) {
            shown.rows.push_back(toMenuRow(row));
            if (row.type == RowType::TEXT) {
                shown.rows.back().change = [this, row](int) { paste(row); };
            }
        }
    } else {
        shown.menu.title = langText("ui.broken");
        const auto own = m_fallback.find(open.id);
        shown.rows = own != m_fallback.end() ? own->second : std::vector<MenuRow>{{RowKind::ACTION, langText("ui.back"), "", "", [this](int) { m_ui.scripts().openMenus().pop_back(); }}};
    }

    const auto rowWith = [&shown](const std::string& key) {
        const auto found = std::ranges::find(shown.rows, key, &MenuRow::key);
        return !key.empty() && found != shown.rows.end() && canBeSelected(*found) ? static_cast<int>(found - shown.rows.begin()) : -1;
    };
    if (m_number != open.number) {
        m_number = open.number;
        m_opened_ns = m_now_ns;
        m_message.clear();
        m_points_at_close = m_points_at_back = m_points_at_confirm = false;
        m_list.light();
        m_list.letGo();
        m_list.scrollToTop();
        // The first row, or the one that was selected before another menu opened over this one.
        const auto first = std::ranges::find_if(shown.rows, canBeSelected);
        const int remembered = rowWith(open.selected);
        const int before = remembered >= 0 ? remembered : rowWith(shown.menu.first);
        m_list.select(before >= 0 ? before : first != shown.rows.end() ? static_cast<int>(first - shown.rows.begin()) : 0);
        placeList(shown);
        m_list.scrollToSelected(shown.rows);
    } else if (const int same = rowWith(open.selected); same >= 0 && !(m_list.selected() < static_cast<int>(shown.rows.size()) && shown.rows[m_list.selected()].key == open.selected)) {
        m_list.select(same);  // there are other rows above it now
    }
    if (const int wanted = rowWith(open.select); wanted >= 0) {
        m_list.select(wanted);
        m_list.light();
        placeList(shown);
        m_list.scrollToSelected(shown.rows);
    }
    const int last = static_cast<int>(shown.rows.size()) - 1;
    if (m_list.selected() > last) {
        m_list.select(std::max(last, 0));
    }
    m_ui.scripts().openMenus().back().select.clear();
    placeList(shown);
    m_list.scroll(shown.rows, 0);  // there may be fewer rows now
    tellSelected(shown);
    return shown;
}

void ScriptMenu::tellSelected(const Shown& shown) {
    std::vector<UiScripts::OpenMenu>& open = m_ui.scripts().openMenus();
    if (!open.empty() && open.back().number == m_number && m_list.selected() < static_cast<int>(shown.rows.size())) {
        open.back().selected = shown.rows[m_list.selected()].key;
    }
}

float ScriptMenu::inset() const { return std::max((m_place.width() - PAGE_WIDTH) / 2, 0.0f); }

void ScriptMenu::placeList(const Shown& shown) {
    if (shown.menu.look == MenuLook::GAME) {
        m_list.place(GameLook(shown.menu, m_ui.knowledge(), m_art, m_place.width()).place(shown.rows, shown.script_rows));
        return;
    }
    const auto count = static_cast<float>(std::max<std::size_t>(shown.rows.size(), 1));
    const bool is_page = shown.menu.look == MenuLook::PAGE;
    const bool has_wide_values = std::ranges::any_of(shown.rows, [](const MenuRow& row) { return row.kind == RowKind::SLIDER || row.kind == RowKind::TEXT; });
    ListPlace place;
    place.width = std::min(shown.menu.width ? *shown.menu.width * UNITS : is_page ? PAGE_WIDTH : PANEL_WIDTH, std::max(m_place.width(), 1.0f));
    place.left = (m_place.width() - place.width) / 2;
    place.value_left = shown.menu.value_left ? *shown.menu.value_left * UNITS : is_page ? PAGE_VALUE_LEFT : has_wide_values ? WIDE_VALUE_LEFT : PANEL_VALUE_LEFT;
    if (is_page) {
        place.top = ROWS_TOP;
        place.height = ROWS_HEIGHT;
    } else {
        const float title = titleHeight(shown.menu);
        const float above = shown.menu.top ? std::max(*shown.menu.top * UNITS, 0.0f) : PANEL_MARGIN;
        place.height = std::max(SCREEN_HEIGHT - above - PANEL_MARGIN - title, LOWEST_ROW);
        const float height = std::min(count * std::clamp(place.height / count, LOWEST_ROW, ROW_HEIGHT), place.height);
        place.top = shown.menu.top                         ? above + title
                    : shown.menu.look == MenuLook::BOTTOM ? SCREEN_HEIGHT - height - PANEL_BOTTOM
                                                          : (SCREEN_HEIGHT - height + title) / 2;
    }
    place.row_height = std::clamp(place.height / count, LOWEST_ROW, ROW_HEIGHT);
    m_list.place(place);
}

std::vector<MenuRow> ScriptMenu::rows() { return look().rows; }

int ScriptMenu::selectedRow() {
    look();
    return m_list.selected();
}

SDL_FRect ScriptMenu::rowRect(int row) {
    look();
    return m_list.rowRect(row);
}

SDL_FRect ScriptMenu::valueRect(int row) {
    look();
    return m_list.valueRect(row);
}

SDL_FRect ScriptMenu::closeRect() const {
    constexpr float SIZE = 72;
    return {inset() + std::min(PAGE_WIDTH, m_place.width()) - SIZE, TITLE_TOP - (SIZE - TITLE_TEXT.height) / 2, SIZE, SIZE};
}

std::optional<SDL_FRect> ScriptMenu::hintRect(bool is_back) {
    const Shown shown = look();
    if (shown.menu.look != MenuLook::GAME) {
        return std::nullopt;
    }
    const GameLook game(shown.menu, m_ui.knowledge(), m_art, m_place.width());
    return is_back ? game.backHint() : game.confirmHint();
}

// --- Typing ---

void ScriptMenu::setText(const UiRow& row, std::string text) {
    while (SDL_utf8strlen(text.c_str()) > static_cast<std::size_t>(row.max_length)) {
        removeLastLetter(text);
    }
    m_message.clear();
    if (row.type_text) {
        row.type_text(text);
    }
}

void ScriptMenu::paste(const UiRow& row) {
    char* const copied = SDL_GetClipboardText();
    std::string wanted = copied != nullptr ? copied : "";
    SDL_free(copied);
    std::erase_if(wanted, [](char c) { return static_cast<unsigned char>(c) < ' '; });
    const auto first = wanted.find_first_not_of(' ');
    // Something much longer was meant for something else.
    if (first != std::string::npos && wanted.size() <= 4 * static_cast<std::size_t>(row.max_length)) {
        setText(row, wanted.substr(first, wanted.find_last_not_of(' ') + 1 - first));
    }
}

// Whether the event was for the text. Up, Down, Enter and Escape stay the menu's.
bool ScriptMenu::typeInto(const UiRow& row, const SDL_Event& event) {
    if (event.type == SDL_EVENT_TEXT_INPUT) {
        setText(row, row.text + event.text.text);
        return true;
    }
    if (event.type != SDL_EVENT_KEY_DOWN) {
        return false;
    }
    switch (event.key.key) {
        case SDLK_UP: case SDLK_DOWN: case SDLK_ESCAPE: return false;
        case SDLK_RETURN: case SDLK_KP_ENTER:
            if (!row.use) {
                return false;
            }
            if (!event.key.repeat) {
                row.use();
            }
            return true;
        case SDLK_BACKSPACE:
        case SDLK_DELETE: {
            std::string text = row.text;
            removeLastLetter(text);
            setText(row, text);
            return true;
        }
        case SDLK_V:
            if ((event.key.mod & SDL_KMOD_CTRL) != 0) {
                paste(row);
            }
            return true;
        default: return true;  // a letter: it comes as text, too
    }
}

// The same for a menu that takes all letters, whichever row is selected.
bool ScriptMenu::typeLetters(const Shown& shown, const SDL_Event& event) {
    UiScripts& scripts = m_ui.scripts();
    if (event.type == SDL_EVENT_TEXT_INPUT) {
        scripts.typeLetters(shown.id, event.text.text);
        return true;
    }
    if (event.type != SDL_EVENT_KEY_DOWN) {
        return false;
    }
    switch (event.key.key) {
        case SDLK_UP: case SDLK_DOWN: case SDLK_LEFT: case SDLK_RIGHT: case SDLK_ESCAPE: case SDLK_RETURN: case SDLK_KP_ENTER: return false;
        case SDLK_BACKSPACE:
        case SDLK_DELETE: scripts.eraseLetter(shown.id); return true;
        default: return true;  // it comes as text, too
    }
}

void ScriptMenu::listenForText() {
    const Shown shown = look();
    const bool is_text_row = !shown.rows.empty() && shown.rows[m_list.selected()].kind == RowKind::TEXT;
    const bool is_text = is_text_row || shown.menu.has_letters;
    if (is_text != SDL_TextInputActive(m_place.window())) {
        is_text ? SDL_StartTextInput(m_place.window()) : SDL_StopTextInput(m_place.window());
    }
}

// --- Input ---

void ScriptMenu::goBack(const std::string& id) { m_ui.scripts().goBack(id); }

void ScriptMenu::setTime(Uint64 now_ns) {
    constexpr Uint64 LONGEST_NS = 250'000'000, USUAL_NS = 16'000'000;  // from one picture to the next
    if (now_ns > m_now_ns + LONGEST_NS) {
        m_opened_ns += now_ns - m_now_ns - USUAL_NS;
    }
    m_now_ns = now_ns;
}

bool ScriptMenu::isWaiting(const UiMenu& menu) const {
    return m_now_ns < m_opened_ns + static_cast<Uint64>(std::max(menu.wait, 0.0f) * 1e9f);
}

void ScriptMenu::endIfOver(bool is_seen) {
    const Shown shown = look();
    if (!isOpen() || !shown.menu.lasts || m_ended == m_number) {
        return;
    }
    if (!is_seen) {
        m_opened_ns = m_now_ns;
    } else if (m_now_ns >= m_opened_ns + static_cast<Uint64>(std::max(*shown.menu.lasts, 0.0f) * 1e9f)) {
        m_ended = m_number;
        m_ui.scripts().end(shown.id);
    }
}

// Whether it is on the cross, which then is all that is highlighted.
bool ScriptMenu::pointAtClose(const Shown& shown, SDL_FPoint mouse) {
    const SDL_FRect close = closeRect();
    m_points_at_close = shown.menu.look == MenuLook::PAGE && SDL_PointInRectFloat(&mouse, &close);
    if (m_points_at_close) {
        m_list.dim();
    }
    return m_points_at_close;
}

// Whether it is on what goes back or confirms. The row that is meant stays highlighted.
bool ScriptMenu::pointAtHints(const Shown& shown, SDL_FPoint mouse) {
    m_points_at_back = m_points_at_confirm = false;
    if (shown.menu.look == MenuLook::GAME) {
        const GameLook game(shown.menu, m_ui.knowledge(), m_art, m_place.width());
        const auto isOn = [&mouse](const std::optional<SDL_FRect>& hint) { return hint && SDL_PointInRectFloat(&mouse, &*hint); };
        m_points_at_back = isOn(game.backHint());
        m_points_at_confirm = isOn(game.confirmHint());
    }
    return m_points_at_back || m_points_at_confirm;
}

// As Enter does it.
void ScriptMenu::confirm(const Shown& shown) {
    const auto row = static_cast<std::size_t>(m_list.selected());
    if (row < shown.script_rows.size() && shown.rows[row].kind == RowKind::TEXT) {
        if (shown.script_rows[row].use) {
            shown.script_rows[row].use();
        }
    } else if (!m_list.act(shown.rows, {MenuAction::CONFIRM}) && shown.menu.has_click) {
        m_ui.scripts().click(shown.id, 0, 0);
    }
}

// After the mouse was on the cross the first press only shows again which row is selected, but Enter and A use the cross.
// Returns whether that was all.
bool ScriptMenu::goOnFromMouse(const Shown& shown, const MenuPress& press, const SDL_Event& event) {
    const bool is_confirm = press.action == MenuAction::CONFIRM;
    const bool is_arrow = press.action == MenuAction::UP || press.action == MenuAction::DOWN || press.action == MenuAction::LEFT || press.action == MenuAction::RIGHT;
    if (m_list.isLit()) {
        return false;
    }
    if (is_confirm && m_points_at_close) {
        if (!press.repeat) {
            goBack(shown.id);
        }
        return true;
    }
    if (is_confirm || is_arrow || event.type == SDL_EVENT_KEY_DOWN) {
        m_points_at_close = false;
        m_list.light();
    }
    return is_confirm || is_arrow;
}

void ScriptMenu::handleMouse(const Shown& shown, const SDL_Event& event) {
    if (event.type == SDL_EVENT_MOUSE_BUTTON_UP) {
        if (event.button.button == SDL_BUTTON_LEFT) {
            m_list.letGo();
        }
    } else if (event.type == SDL_EVENT_MOUSE_WHEEL) {
        if (event.wheel.y == 0) {
            return;
        }
        if (shown.menu.has_wheel) {
            m_ui.scripts().turnWheel(shown.id, event.wheel.y > 0 ? -1 : 1);
        } else if (m_list.scroll(shown.rows, event.wheel.y > 0 ? -WHEEL_ROWS : WHEEL_ROWS)) {
            m_list.pointAt(shown.rows, m_place.toLayout(event.wheel.mouse_x, event.wheel.mouse_y));
        }
    } else if (event.type == SDL_EVENT_MOUSE_MOTION) {
        const SDL_FPoint mouse = m_place.toLayout(event.motion.x, event.motion.y);
        m_list.leave();
        if (!m_list.drag(shown.rows, mouse) && !pointAtClose(shown, mouse) && !pointAtHints(shown, mouse)) {
            m_list.pointAt(shown.rows, mouse);
        }
    } else if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN && event.button.button == SDL_BUTTON_LEFT) {
        const SDL_FPoint mouse = m_place.toLayout(event.button.x, event.button.y);
        m_message.clear();
        if (pointAtClose(shown, mouse) || (pointAtHints(shown, mouse) && m_points_at_back)) {
            goBack(shown.id);
        } else if (m_points_at_confirm) {
            confirm(shown);
        } else if (m_list.pointAt(shown.rows, mouse)) {
            tellSelected(shown);  // the script may ask which one it is
            m_list.click(shown.rows, mouse);
        } else if (!m_list.click(shown.rows, mouse) && shown.menu.has_click) {
            m_ui.scripts().click(shown.id, mouse.x / UNITS, mouse.y / UNITS);
        }
    }
}

void ScriptMenu::handleEvent(const SDL_Event& event) {
    const Shown shown = look();
    if (!isOpen()) {
        return;
    }
    const std::vector<UiScripts::OpenMenu>& open = m_ui.scripts().openMenus();
    const int from = open.back().number;
    const std::string selected = open.back().selected;
    useEvent(shown, event);
    // So that the log shows how somebody has got to a page.
    if (open.empty() || open.back().number != from) {
        const char* const with = event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN ? SDL_GetGamepadStringForButton(static_cast<SDL_GamepadButton>(event.gbutton.button))
                                 : event.type == SDL_EVENT_KEY_DOWN          ? SDL_GetKeyName(event.key.key)
                                 : event.type == SDL_EVENT_MOUSE_BUTTON_DOWN ? (event.button.button == SDL_BUTTON_RIGHT ? "right click" : "click")
                                                                            : "something else";
        LOG_INFO("menu", "{} on '{}', {}: now {}", shown.id, selected, with != nullptr ? with : "?", open.empty() ? "closed" : open.back().id);
    }
}

void ScriptMenu::useEvent(const Shown& shown, const SDL_Event& event) {
    const MenuPress press = m_input.read(event);
    if (MenuInput::isTremble(event) || isWaiting(shown.menu)) {
        return;
    }
    const bool is_up_or_down = press.action == MenuAction::UP || press.action == MenuAction::DOWN;
    const int before = m_list.selected();
    const auto row = static_cast<std::size_t>(before);
    const bool is_text = row < shown.rows.size() && row < shown.script_rows.size() && shown.rows[row].kind == RowKind::TEXT;
    if (goOnFromMouse(shown, press, event)) {
        // It only moved the highlight, or used the cross.
    } else if (is_text && typeInto(shown.script_rows[row], event)) {
        // It was for the text.
    } else if (shown.menu.has_letters && typeLetters(shown, event)) {
        m_message.clear();
    } else if (shown.menu.has_start && event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && event.gbutton.button == SDL_GAMEPAD_BUTTON_START) {
        m_ui.scripts().pressStart(shown.id);
    } else if (shown.menu.has_shoulders && (press.action == MenuAction::PREVIOUS_TAB || press.action == MenuAction::NEXT_TAB)) {
        m_ui.scripts().pressShoulder(shown.id, press.action == MenuAction::PREVIOUS_TAB ? -1 : 1);
    } else if (press.action == MenuAction::BACK) {
        m_message.clear();
        goBack(shown.id);
    } else if (m_list.act(shown.rows, press)) {
        m_message.clear();
    } else if (is_up_or_down && shown.rows.empty() && shown.menu.has_wheel) {
        m_ui.scripts().turnWheel(shown.id, press.action == MenuAction::UP ? -1 : 1);
    } else if (press.action == MenuAction::CONFIRM && shown.menu.has_click && !press.repeat) {
        m_ui.scripts().click(shown.id, 0, 0);
    } else {
        handleMouse(shown, event);
    }
    if (m_list.selected() != before) {
        m_message.clear();
    }
    tellSelected(shown);
    if (std::string message = m_ui.scripts().takeMessage(); !message.empty()) {
        showMessage(message);
    }
    listenForText();
}

// --- Drawing ---

// What there is to say, or the help.
std::string ScriptMenu::shownText(const Shown& shown) const {
    const std::string own_help = shown.rows.empty() || !m_list.isLit() ? "" : shown.rows[m_list.selected()].help;
    return !m_message.empty() ? m_message : !own_help.empty() ? own_help : shown.menu.help;
}

void ScriptMenu::drawGame(MenuPainter& painter, const Shown& shown) {
    const float width = m_place.width();
    const GameLook game(shown.menu, m_ui.knowledge(), m_art, width);
    game.drawBackdrop(painter);
    UiView view;
    view.width = width / UNITS;
    view.seconds = static_cast<double>(m_now_ns - m_opened_ns) / SECOND;
    painter.drawList(m_ui.scripts().drawMenu(shown.id, view), {0, 0, width, SCREEN_HEIGHT});
    game.draw(painter, m_list, shown.rows, shown.script_rows,
              {view.seconds, static_cast<double>(m_now_ns) / SECOND, shownText(shown), !m_message.empty(), m_points_at_back, m_points_at_confirm});
}

void ScriptMenu::draw(MenuPainter& painter, const std::function<void()>& draw_behind) {
    const Shown shown = look();
    if (!isOpen()) {
        return;
    }
    if (draw_behind && (shown.menu.look != MenuLook::GAME || shown.menu.background.empty())) {
        draw_behind();
    }
    if (shown.menu.look == MenuLook::GAME) {
        drawGame(painter, shown);
        return;
    }
    const UiMenu& menu = shown.menu;
    const bool is_page = menu.look == MenuLook::PAGE;
    const float width = m_place.width();
    const SDL_FRect list = m_list.listRect(shown.rows);
    const float title = titleHeight(menu);
    painter.box(is_page ? SDL_FRect{0, 0, width, SCREEN_HEIGHT} : SDL_FRect{list.x, list.y - title, list.w, list.h + title}, PANEL);

    UiView view;
    view.width = width / UNITS;
    view.seconds = static_cast<double>(m_now_ns - m_opened_ns) / SECOND;
    painter.drawList(m_ui.scripts().drawMenu(shown.id, view), {0, 0, width, SCREEN_HEIGHT});

    const float left = list.x + TEXT_INSET;
    const float text_width = list.w - 2 * TEXT_INSET;
    painter.text(fitText(menu.title, text_width, TITLE_TEXT), left, is_page ? TITLE_TOP : list.y - title + PANEL_TITLE_TOP, TITLE_TEXT);
    if (!menu.status.empty()) {
        painter.text(fitText(menu.status, text_width, STATUS_TEXT), left, is_page ? STATUS_TOP : list.y - STATUS_HEIGHT, STATUS_TEXT);
    }
    if (is_page) {
        const SDL_FRect close = closeRect();
        if (m_points_at_close) {
            painter.box(close, {RED.r, RED.g, RED.b, 0.24f});
        }
        painter.textCentered("X", close, {23, 4, 0, m_points_at_close ? CREAM : DIM});
    }
    m_list.draw(painter, shown.rows);

    // The help, or what there is to say.
    const std::string text = shownText(shown);
    if (text.empty()) {
        return;
    }
    const TextStyle style = {19, 2.8f, 0, m_message.empty() ? DIM : CREAM};
    const float height = static_cast<float>(linesOf(text, style, text_width).size()) * HELP_LINE_HEIGHT;
    if (is_page) {
        painter.lines(text, left, HELP_BOTTOM - height, text_width, HELP_LINE_HEIGHT, style);
        return;
    }
    // Below the panel, or above it if there is no room.
    constexpr float PADDING = 18;
    const float below = list.y + list.h;
    const float top = below + height + 2 * PADDING <= SCREEN_HEIGHT ? below : list.y - title - height - 2 * PADDING + 10;
    painter.box({list.x, top, list.w, height + 2 * PADDING - 10}, PANEL);
    painter.lines(text, left, top + PADDING, text_width, HELP_LINE_HEIGHT, style);
}
