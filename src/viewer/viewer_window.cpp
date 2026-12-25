#include "viewer_window.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

#include "core/lang.hpp"
#include "debug/log.hpp"
#include "menu/menu_style.hpp"

namespace {

constexpr float TABS_TOP = 0;
constexpr float TABS_HEIGHT = 24;
constexpr float TAB_WIDTH = 80;
constexpr float ROWS_TOP = 28;
constexpr float TEXT_INSET = 8;
constexpr float VALUE_LEFT = 88;
constexpr float ARROW_WIDTH = 9;
constexpr SDL_FColor PANEL = {0.07f, 0.035f, 0.035f, 1};
constexpr float STICK_MIDDLE = 0.2f;  // pushed less than this, a stick is let go

// These steer the camera, by their place on the keyboard. The arrows move through the menu.
constexpr SDL_Scancode STEERING_KEYS[] = {SDL_SCANCODE_W, SDL_SCANCODE_A, SDL_SCANCODE_S, SDL_SCANCODE_D,
                                          SDL_SCANCODE_Q, SDL_SCANCODE_E, SDL_SCANCODE_LSHIFT, SDL_SCANCODE_RSHIFT};

// Letters and the space bar are no menu keys here, as they are in the launcher.
bool isMenuKey(SDL_Keycode key) { return (key < SDLK_A || key > SDLK_Z) && key != SDLK_SPACE; }

}  // namespace

void placeView(View& view, const SDL_FRect& rect, SDL_FPoint page_size) {
    view.left = rect.x / page_size.x;
    view.top = rect.y / page_size.y;
    view.right = (rect.x + rect.w) / page_size.x;
    view.bottom = (rect.y + rect.h) / page_size.y;
}

ViewerWindow::ViewerWindow(ViewerShared& shared, const Settings& settings, const ViewerWindow* like)
    : m_shared(shared),
      m_models(like != nullptr ? like->m_models : ModelPage(shared)),
      m_world(like != nullptr ? like->m_world : WorldPage(shared)),
      m_page(like != nullptr ? like->m_page : PAGE_MODELS) {
    m_window = SDL_CreateWindow(langText("viewer.title").c_str(), settings.window_width, settings.window_height,
                                SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
    if (m_window == nullptr) {
        LOG_ERROR("viewer", "no window: {}", SDL_GetError());
        return;
    }
    SDL_SetWindowMinimumSize(m_window, 640, 480);
    m_id = m_shared.drawing.renderer->addWindow(m_window, settings.vsync);
}

ViewerWindow::~ViewerWindow() {
    m_shared.drawing.renderer->remove(m_id);
    SDL_DestroyWindow(m_window);
}

bool ViewerWindow::takeWindowWish() { return std::exchange(m_wants_window, false); }

// --- Moving around ---

SDL_FRect ViewerWindow::tabRect(int tab) {
    const float left = static_cast<float>(tab) * TAB_WIDTH;
    return {left, TABS_TOP, tab == PAGE_COUNT ? PANEL_WIDTH - left : TAB_WIDTH, TABS_HEIGHT};
}

SDL_FRect ViewerWindow::rowRect(int row) { return {0, ROWS_TOP + static_cast<float>(row) * ROW_HEIGHT, PANEL_WIDTH, ROW_HEIGHT}; }

SDL_FRect ViewerWindow::pictureArea() const {
    int width = 0;
    int height = 0;
    SDL_GetWindowSize(m_window, &width, &height);
    const SDL_FPoint size = pageSize(width, height);
    return {PANEL_WIDTH, 0, size.x - PANEL_WIDTH, size.y};
}

SDL_FPoint ViewerWindow::toPage(float mouse_x, float mouse_y) const {
    int width = 0;
    int height = 0;
    SDL_GetWindowSize(m_window, &width, &height);
    const float scale = height > 0 ? pageSize(width, height).y / static_cast<float>(height) : 0;
    return {mouse_x * scale, mouse_y * scale};
}

int ViewerWindow::findRow(const std::string& label) {
    const std::vector<ViewerRow> rows = current().rows();
    const auto found = std::ranges::find(rows, label, &ViewerRow::label);
    return found == rows.end() ? -1 : static_cast<int>(found - rows.begin());
}

void ViewerWindow::openPage(int page) {
    m_page = static_cast<PageNumber>((page + PAGE_COUNT) % PAGE_COUNT);
    m_row = 0;
    m_message.clear();
}

void ViewerWindow::moveRow(int direction) {
    const int count = static_cast<int>(current().rows().size());
    m_row = (m_row + direction + count) % count;
    m_message.clear();
}

void ViewerWindow::changeRow(int direction) {
    const std::vector<ViewerRow> rows = current().rows();
    m_message.clear();
    if (rows[m_row].change) {
        rows[m_row].change(direction);
    }
}

void ViewerWindow::goBack() {
    if (m_typing) {
        m_typing->cancel();
    } else if (!m_message.empty()) {
        m_message.clear();
    } else {
        m_wants_close = true;
    }
}

void ViewerWindow::toggleFullscreen() {
    if (!SDL_SetWindowFullscreen(m_window, (SDL_GetWindowFlags(m_window) & SDL_WINDOW_FULLSCREEN) == 0)) {
        m_message = langText("settings.graphics.window_mode.failed");
    }
}

// Fetches what the page asked for while it handled something.
void ViewerWindow::takeWishes() {
    ViewerPage& page = current();
    if (m_typing && m_typing->isDone()) {
        m_typing.reset();
        SDL_StopTextInput(m_window);
    }
    if (page.typing) {
        m_typing = std::exchange(page.typing, std::nullopt);
        m_held.clear();
        SDL_StartTextInput(m_window);
    }
    if (!page.message.empty()) {
        m_message = std::exchange(page.message, "");
    }
    m_wants_window |= std::exchange(page.wants_window, false);
    m_wants_close |= std::exchange(page.wants_close, false);
}

// --- Input ---

void ViewerWindow::handleEvent(const SDL_Event& event) {
    switch (event.type) {
        case SDL_EVENT_WINDOW_CLOSE_REQUESTED: m_wants_close = true; break;
        case SDL_EVENT_WINDOW_FOCUS_LOST:
            // Nobody tells us any more when they are let go.
            m_held.clear();
            std::ranges::fill(m_axes, 0.0f);
            m_held_west = false;
            m_drag_button = 0;
            break;
        case SDL_EVENT_WINDOW_MOUSE_LEAVE: m_mouse = {-1, -1}; break;
        case SDL_EVENT_KEY_DOWN: pressKey(event); break;
        case SDL_EVENT_KEY_UP: m_held.erase(event.key.scancode); break;
        case SDL_EVENT_TEXT_INPUT:
            if (m_typing) {
                m_typing->type(event.text.text);
            }
            break;
        case SDL_EVENT_GAMEPAD_BUTTON_DOWN: pressButton(event); break;
        case SDL_EVENT_GAMEPAD_BUTTON_UP: m_held_west &= event.gbutton.button != SDL_GAMEPAD_BUTTON_WEST; break;
        case SDL_EVENT_GAMEPAD_AXIS_MOTION: moveAxis(event); break;
        case SDL_EVENT_MOUSE_MOTION:
            m_input.read(event);  // the cursor comes back
            moveMouse(event.motion);
            break;
        case SDL_EVENT_MOUSE_BUTTON_DOWN: pressMouse(event); break;
        case SDL_EVENT_MOUSE_BUTTON_UP:
            if (event.button.button == m_drag_button) {
                m_drag_button = 0;
            }
            break;
        case SDL_EVENT_MOUSE_WHEEL: turnWheel(event.wheel); break;
        default: break;
    }
    takeWishes();
}

void ViewerWindow::act(const MenuPress& press) {
    switch (press.action) {
        case MenuAction::UP: moveRow(-1); break;
        case MenuAction::DOWN: moveRow(1); break;
        case MenuAction::LEFT:
        case MenuAction::RIGHT:
            if (current().rows()[m_row].has_choices) {
                changeRow(press.action == MenuAction::LEFT ? -1 : 1);
            }
            break;
        case MenuAction::CONFIRM:
            if (!press.repeat) {
                changeRow(1);
            }
            break;
        case MenuAction::BACK:
            if (!press.repeat) {
                goBack();
            }
            break;
        case MenuAction::PREVIOUS_TAB: openPage(m_page - 1); break;
        case MenuAction::NEXT_TAB: openPage(m_page + 1); break;
        case MenuAction::NONE: break;
    }
}

void ViewerWindow::pressKey(const SDL_Event& event) {
    const SDL_KeyboardEvent& key = event.key;
    m_device = InputDevice::KEYBOARD;
    if (key.key == SDLK_F11) {
        if (!key.repeat) {
            toggleFullscreen();
        }
        return;
    }
    if (m_typing) {
        typeKey(key);
        return;
    }
    const bool has_ctrl = (key.mod & SDL_KMOD_CTRL) != 0;
    if (has_ctrl && !key.repeat && (key.key == SDLK_N || key.key == SDLK_W)) {
        (key.key == SDLK_N ? m_wants_window : m_wants_close) = true;
        return;
    }
    if (!has_ctrl && std::ranges::find(STEERING_KEYS, key.scancode) != std::end(STEERING_KEYS)) {
        SDL_HideCursor();
        m_held.insert(key.scancode);
        return;
    }
    if (key.key != SDLK_ESCAPE) {  // which takes the message away first, and only then closes the window
        m_message.clear();
    }
    const bool may_repeat = key.key == SDLK_PAGEUP || key.key == SDLK_PAGEDOWN || isMenuKey(key.key);
    if (key.repeat && !may_repeat) {
        return;
    }
    if (current().pressKey(key)) {
        SDL_HideCursor();
    } else if (isMenuKey(key.key)) {
        act(m_input.read(event));
    }
}

void ViewerWindow::typeKey(const SDL_KeyboardEvent& key) {
    switch (key.key) {
        case SDLK_BACKSPACE: m_typing->erase(); break;
        case SDLK_RETURN:
        case SDLK_KP_ENTER:
            if (!key.repeat) {
                m_typing->save();
            }
            break;
        case SDLK_ESCAPE: m_typing->cancel(); break;
        default: break;  // letters come as SDL_EVENT_TEXT_INPUT
    }
}

void ViewerWindow::pressButton(const SDL_Event& event) {
    m_device = InputDevice::GAMEPAD;
    const auto button = static_cast<SDL_GamepadButton>(event.gbutton.button);
    m_held_west |= button == SDL_GAMEPAD_BUTTON_WEST;
    const MenuPress press = m_input.read(event);
    if (!m_typing) {
        if (press.action == MenuAction::NONE) {
            SDL_HideCursor();
            m_message.clear();
            current().pressButton(button);
        } else {
            act(press);
        }
        return;
    }
    switch (press.action) {
        case MenuAction::UP: m_typing->moveKey(0, -1); break;
        case MenuAction::DOWN: m_typing->moveKey(0, 1); break;
        case MenuAction::LEFT: m_typing->moveKey(-1, 0); break;
        case MenuAction::RIGHT: m_typing->moveKey(1, 0); break;
        case MenuAction::CONFIRM:
            if (button == SDL_GAMEPAD_BUTTON_START) {
                m_typing->save();
            } else {
                m_typing->pressKey();
            }
            break;
        case MenuAction::BACK: m_typing->cancel(); break;
        default:
            if (button == SDL_GAMEPAD_BUTTON_WEST) {
                m_typing->erase();
            }
            break;
    }
}

void ViewerWindow::moveAxis(const SDL_Event& event) {
    if (event.gaxis.axis >= SDL_GAMEPAD_AXIS_COUNT) {
        return;
    }
    const float value = std::clamp(static_cast<float>(event.gaxis.value) / 32767, -1.0f, 1.0f);
    const float push = std::max((std::abs(value) - STICK_MIDDLE) / (1 - STICK_MIDDLE), 0.0f);
    m_axes[event.gaxis.axis] = value < 0 ? -push : push;
    if (push > 0) {
        m_device = InputDevice::GAMEPAD;
        SDL_HideCursor();
    }
    if (m_typing || !current().usesLeftStick()) {
        const MenuPress press = m_input.read(event);
        if (!m_typing) {
            act(press);
        } else if (press.action != MenuAction::NONE) {
            m_typing->moveKey(press.action == MenuAction::LEFT ? -1 : press.action == MenuAction::RIGHT ? 1 : 0,
                              press.action == MenuAction::UP ? -1 : press.action == MenuAction::DOWN ? 1 : 0);
        }
    }
}

void ViewerWindow::moveMouse(const SDL_MouseMotionEvent& motion) {
    m_device = InputDevice::MOUSE;
    const SDL_FPoint before = std::exchange(m_mouse, toPage(motion.x, motion.y));
    const SDL_FRect area = pictureArea();
    if (m_drag_button != 0) {
        const bool moves = m_drag_button == SDL_BUTTON_MIDDLE || (SDL_GetModState() & SDL_KMOD_SHIFT) != 0;
        current().drag((m_mouse.x - before.x) / area.h, (m_mouse.y - before.y) / area.h, moves);
        return;
    }
    if (m_typing) {
        m_typing->pointAt(m_mouse, area);
        return;
    }
    m_pointed_tab = -1;
    for (int tab = 0; tab <= PAGE_COUNT; tab++) {
        if (isIn(tabRect(tab), m_mouse)) {
            m_pointed_tab = tab;
        }
    }
    const int row_count = static_cast<int>(current().rows().size());
    for (int row = 0; row < row_count; row++) {
        if (row != m_row && isIn(rowRect(row), m_mouse)) {
            m_row = row;
            m_message.clear();
        }
    }
    current().pointInMenu(m_mouse, rowRect(row_count).y, area.h);
}

void ViewerWindow::pressMouse(const SDL_Event& event) {
    m_device = InputDevice::MOUSE;
    SDL_MouseMotionEvent there = {};
    there.x = event.button.x;
    there.y = event.button.y;
    m_drag_button = 0;
    moveMouse(there);
    if (m_input.read(event).action == MenuAction::BACK) {
        goBack();
        return;
    }
    const SDL_FRect area = pictureArea();
    const bool is_left = event.button.button == SDL_BUTTON_LEFT;
    if (m_typing) {
        if (is_left && m_typing->pointAt(m_mouse, area)) {
            m_typing->pressKey();
        }
        return;
    }
    m_message.clear();
    if (isIn(area, m_mouse)) {
        if (is_left || event.button.button == SDL_BUTTON_MIDDLE) {
            m_drag_button = event.button.button;
            current().click(m_mouse, area);
        }
        return;
    }
    if (!is_left) {
        return;
    }
    if (m_pointed_tab == PAGE_COUNT) {
        m_wants_close = true;
    } else if (m_pointed_tab >= 0) {
        openPage(m_pointed_tab);
    } else if (isIn(rowRect(m_row), m_mouse)) {
        const bool on_left_arrow = m_mouse.x >= VALUE_LEFT - ARROW_WIDTH && m_mouse.x < VALUE_LEFT + ARROW_WIDTH;
        changeRow(on_left_arrow && current().rows()[m_row].has_choices ? -1 : 1);
    } else {
        current().clickInMenu();
    }
}

void ViewerWindow::turnWheel(const SDL_MouseWheelEvent& wheel) {
    if (m_typing || wheel.y == 0) {
        return;
    }
    m_device = InputDevice::MOUSE;
    if (isIn(pictureArea(), toPage(wheel.mouse_x, wheel.mouse_y))) {
        current().wheel(wheel.y);
    } else {
        current().wheelInMenu(wheel.y > 0 ? -1 : 1);
    }
}

CameraPush ViewerWindow::cameraPush() const {
    const auto keys = [this](SDL_Scancode more, SDL_Scancode less) {
        return static_cast<float>(m_held.contains(more)) - static_cast<float>(m_held.contains(less));
    };
    CameraPush push;
    push.across = keys(SDL_SCANCODE_D, SDL_SCANCODE_A);
    push.ahead = keys(SDL_SCANCODE_W, SDL_SCANCODE_S);
    push.up = keys(SDL_SCANCODE_E, SDL_SCANCODE_Q) + m_axes[SDL_GAMEPAD_AXIS_RIGHT_TRIGGER] - m_axes[SDL_GAMEPAD_AXIS_LEFT_TRIGGER];
    push.is_fast = m_held.contains(SDL_SCANCODE_LSHIFT) || m_held.contains(SDL_SCANCODE_RSHIFT);
    if (m_page == PAGE_WORLD) {
        push.across += m_axes[SDL_GAMEPAD_AXIS_LEFTX];
        push.ahead -= m_axes[SDL_GAMEPAD_AXIS_LEFTY];
        push.turn = -m_axes[SDL_GAMEPAD_AXIS_RIGHTX];
        push.tilt = -m_axes[SDL_GAMEPAD_AXIS_RIGHTY];
    } else {
        push.across += m_axes[SDL_GAMEPAD_AXIS_RIGHTX];
        push.ahead -= m_axes[SDL_GAMEPAD_AXIS_RIGHTY];
    }
    return push;
}

void ViewerWindow::update(float seconds) {
    if (m_typing) {
        current().update(seconds, {}, false);
        return;
    }
    const CameraPush push = cameraPush();
    current().update(seconds, push, push.is_fast || m_held_west);
}

// --- Drawing ---

Frame ViewerWindow::frame() {
    int width = 0;
    int height = 0;
    SDL_GetWindowSizeInPixels(m_window, &width, &height);
    Frame result = frame(width, height);
    result.window = m_id;
    return result;
}

float ViewerWindow::helpHeight(const std::string& text, float width) const {
    return static_cast<float>(m_shared.text.countLines(text, width - 2 * TEXT_INSET)) * LINE_HEIGHT + 6;
}

Frame ViewerWindow::frame(int width, int height) {
    m_overlay.clear();
    m_views.clear();
    const SDL_FPoint size = pageSize(width, height);
    m_overlay.rows = size.y;
    m_overlay.seconds = m_shared.seconds;
    PageCanvas canvas = {m_overlay, m_views, size, {PANEL_WIDTH, 0, size.x - PANEL_WIDTH, size.y}, m_device};
    canvas.help_height = helpHeight(current().help(m_device), canvas.area.w);
    addBox(m_overlay, {0, 0, PANEL_WIDTH, size.y}, PANEL);
    drawMenu(canvas);
    Frame result;
    result.views = m_views;
    result.overlay = &m_overlay;
    return result;
}

void ViewerWindow::drawMenu(PageCanvas& canvas) {
    const ViewerText& text = m_shared.text;
    const std::string tabs[PAGE_COUNT + 1] = {langText("viewer.tabs.models"), langText("viewer.tabs.world"), "X"};
    const bool has_mouse = m_device == InputDevice::MOUSE;
    for (int tab = 0; tab <= PAGE_COUNT; tab++) {
        const SDL_FRect rect = tabRect(tab);
        const bool is_open = tab == m_page;
        const bool is_pointed = has_mouse && tab == m_pointed_tab;
        if (is_pointed) {
            addBox(m_overlay, rect, {RED.r, RED.g, RED.b, 0.24f});
        }
        if (is_open) {
            addBox(m_overlay, {rect.x, rect.y + rect.h - 2, rect.w, 2}, RED);
        }
        text.addCentered(m_overlay, text.large, tabs[tab], rect, is_open || is_pointed ? CREAM : DIM);
    }

    const std::vector<ViewerRow> rows = current().rows();
    m_row = std::min(m_row, static_cast<int>(rows.size()) - 1);
    for (int i = 0; i < static_cast<int>(rows.size()); i++) {
        const ViewerRow& row = rows[i];
        const SDL_FRect rect = rowRect(i);
        const bool is_selected = i == m_row;
        if (is_selected) {
            addBox(m_overlay, rect, {RED.r, RED.g, RED.b, 0.24f});
            addBox(m_overlay, {rect.x, rect.y, 2, rect.h}, RED);
        }
        const SDL_FColor color = !row.change ? UNUSABLE : is_selected ? CREAM : DIM;
        const float y = rect.y + 1;
        const float value_width = PANEL_WIDTH - VALUE_LEFT - ARROW_WIDTH - 3;
        const bool has_value = !row.value.empty();
        text.add(m_overlay, text.small, row.label, rect.x + TEXT_INSET, y, color, has_value ? VALUE_LEFT - TEXT_INSET - ARROW_WIDTH - 2 : PANEL_WIDTH - 2 * TEXT_INSET);
        const float width = text.add(m_overlay, text.small, row.value, VALUE_LEFT, y, color, value_width);
        if (is_selected && row.has_choices && row.change) {
            text.add(m_overlay, text.small, "<", VALUE_LEFT - ARROW_WIDTH, y, color, ARROW_WIDTH);
            text.add(m_overlay, text.small, ">", VALUE_LEFT + width + 3, y, color, ARROW_WIDTH);
        }
    }

    current().draw(canvas, rowRect(static_cast<int>(rows.size())).y);

    // The help, or what was just done, at the bottom of the picture.
    const std::string line = m_message.empty() ? current().help(m_device) : m_message;
    const float width = canvas.area.w - 2 * TEXT_INSET;
    const float height = helpHeight(line, canvas.area.w);
    addBox(m_overlay, {canvas.area.x, canvas.size.y - height, canvas.area.w, height}, {0, 0, 0, 0.55f});
    text.addLines(m_overlay, line, canvas.area.x + TEXT_INSET, canvas.size.y - height + 3, m_message.empty() ? DIM : CREAM, width);
    if (m_typing) {
        m_typing->draw(m_overlay, text, canvas.area, m_device != InputDevice::KEYBOARD);
    }
}
