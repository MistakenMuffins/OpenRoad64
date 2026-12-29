#include "replay_bar.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <utility>

#include "core/lang.hpp"
#include "menu/menu_style.hpp"
#include "race_input.hpp"

namespace {

using Button = ReplayBar::Button;

constexpr Uint64 SHOWN_NS = 4 * SDL_NS_PER_SECOND;
constexpr float SKIPPED = 10;  // seconds
constexpr float LEFT = 40, TOP = 896, BOTTOM = 1064;
constexpr float TIME_WIDTH = 110;  // of the numbers at both ends of the line
constexpr float BUTTONS_TOP = TOP + 58, BUTTON_HEIGHT = 48, GAP = 8;
constexpr TextStyle NUMBERS = {22, 3.6f, 0, CREAM, false};

// The parts of the row, from the left. SPEED and NAME are only text.
enum Part { PART_BACK, PART_PLAY, PART_FORWARD, PART_SLOWER, PART_SPEED, PART_FASTER, PART_PREVIOUS, PART_NAME, PART_NEXT, PART_CAMERA, PART_LEAVE, PART_COUNT };
constexpr float WIDTHS[PART_COUNT] = {100, 130, 100, 56, 90, 56, 56, 300, 56, 140, 140};
constexpr Part PART_OF[ReplayBar::BUTTON_COUNT] = {PART_BACK, PART_PLAY, PART_FORWARD, PART_SLOWER, PART_FASTER, PART_PREVIOUS, PART_NEXT, PART_CAMERA, PART_LEAVE};

SDL_FRect partRect(Part part, float width) {
    float whole = GAP * (PART_COUNT - 1);
    for (const float part_width : WIDTHS) {
        whole += part_width;
    }
    const float scale = std::min((width - 2 * LEFT) / whole, 1.0f);
    float x = (width - whole * scale) / 2;
    for (int i = 0; i < part; i++) {
        x += (WIDTHS[i] + GAP) * scale;
    }
    return {x, BUTTONS_TOP, WIDTHS[part] * scale, BUTTON_HEIGHT};
}

std::string timeText(float seconds) {
    const int whole = static_cast<int>(seconds);
    return std::format("{}:{:02}", whole / 60, whole % 60);
}

std::optional<Button> buttonOf(SDL_Keycode key) {
    switch (key) {
        case SDLK_SPACE:
        case SDLK_RETURN:
        case SDLK_KP_ENTER: return Button::PLAY;
        case SDLK_LEFT: return Button::BACK;
        case SDLK_RIGHT: return Button::FORWARD;
        case SDLK_DOWN: return Button::SLOWER;
        case SDLK_UP: return Button::FASTER;
        case SDLK_PAGEUP: return Button::PREVIOUS_RIDER;
        case SDLK_PAGEDOWN:
        case SDLK_TAB: return Button::NEXT_RIDER;
        case SDLK_C: return Button::CAMERA;
        case SDLK_ESCAPE:
        case SDLK_BACKSPACE: return Button::LEAVE;
        default: return std::nullopt;
    }
}

std::optional<Button> buttonOf(Uint8 gamepad_button) {
    switch (gamepad_button) {
        case SDL_GAMEPAD_BUTTON_SOUTH:
        case SDL_GAMEPAD_BUTTON_START: return Button::PLAY;
        case SDL_GAMEPAD_BUTTON_DPAD_LEFT: return Button::BACK;
        case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: return Button::FORWARD;
        case SDL_GAMEPAD_BUTTON_DPAD_DOWN: return Button::SLOWER;
        case SDL_GAMEPAD_BUTTON_DPAD_UP: return Button::FASTER;
        case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: return Button::PREVIOUS_RIDER;
        case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: return Button::NEXT_RIDER;
        case SDL_GAMEPAD_BUTTON_NORTH: return Button::CAMERA;
        case SDL_GAMEPAD_BUTTON_EAST: return Button::LEAVE;
        default: return std::nullopt;
    }
}

}  // namespace

SDL_FRect ReplayBar::buttonRect(Button button, float width) { return partRect(PART_OF[static_cast<int>(button)], width); }

SDL_FRect ReplayBar::timeRect(float width) { return {LEFT + TIME_WIDTH, TOP + 14, width - 2 * (LEFT + TIME_WIDTH), 30}; }

bool ReplayBar::isShown(Uint64 now_ns) const { return !m_race.showsCrashes() && (m_race.isPaused() || m_is_sliding || now_ns < m_used_ns + SHOWN_NS); }

// --- Input ---

bool ReplayBar::press(Button button) {
    if (m_race.showsCrashes()) {  // where one can only go on, or away
        if (button == Button::PLAY || button == Button::FORWARD) {
            m_race.nextCrash();
        } else if (button == Button::LEAVE) {
            m_race.leave();
        }
        return false;
    }
    switch (button) {
        case Button::BACK: m_race.goTo(m_race.seconds() - SKIPPED); break;
        case Button::PLAY: m_race.pause(!m_race.isPaused()); break;
        case Button::FORWARD: m_race.goTo(m_race.seconds() + SKIPPED); break;
        case Button::SLOWER: m_race.changeSpeed(-1); break;
        case Button::FASTER: m_race.changeSpeed(1); break;
        case Button::PREVIOUS_RIDER: m_race.watchNext(-1); break;
        case Button::NEXT_RIDER: m_race.watchNext(1); break;
        case Button::CAMERA: return true;
        case Button::LEAVE: m_race.leave(); break;
    }
    return false;
}

std::optional<Button> ReplayBar::buttonAt(SDL_FPoint mouse, float width) const {
    for (int i = 0; i < BUTTON_COUNT; i++) {
        const SDL_FRect rect = buttonRect(static_cast<Button>(i), width);
        if (SDL_PointInRectFloat(&mouse, &rect)) {
            return static_cast<Button>(i);
        }
    }
    return std::nullopt;
}

void ReplayBar::slideTo(SDL_FPoint mouse, float width) {
    const SDL_FRect line = timeRect(width);
    m_race.goTo(std::clamp((mouse.x - line.x) / line.w, 0.0f, 1.0f) * m_race.length());
}

bool ReplayBar::handleMouse(const SDL_Event& event, const RaceWindow& window) {
    if (event.type == SDL_EVENT_MOUSE_WHEEL) {
        if (m_race.showsCrashes() && event.wheel.y != 0) {
            m_race.setSlow(event.wheel.y < 0);
            return false;
        }
        return event.wheel.y != 0 && press(event.wheel.y > 0 ? Button::FASTER : Button::SLOWER);
    }
    const float width = window.width();
    const SDL_FPoint mouse = event.type == SDL_EVENT_MOUSE_MOTION ? window.toLayout(event.motion.x, event.motion.y) : window.toLayout(event.button.x, event.button.y);
    m_pointed = buttonAt(mouse, width);
    if (event.type == SDL_EVENT_MOUSE_MOTION) {
        if (m_is_sliding) {
            slideTo(mouse, width);
        }
        return false;
    }
    if (event.type == SDL_EVENT_MOUSE_BUTTON_UP) {
        m_is_sliding = false;
        return false;
    }
    if (event.button.button == SDL_BUTTON_RIGHT) {
        return press(Button::LEAVE);
    }
    if (event.button.button != SDL_BUTTON_LEFT) {
        return false;
    }
    if (m_race.showsCrashes()) {
        return press(Button::PLAY);
    }
    if (m_pointed) {
        return press(*m_pointed);
    }
    const SDL_FRect line = timeRect(width);
    if (SDL_PointInRectFloat(&mouse, &line)) {
        m_is_sliding = true;
        slideTo(mouse, width);
    } else if (mouse.y < TOP) {
        return press(Button::PLAY);  // the picture itself
    }
    return false;
}

// While the crashes are shown: slow as long as L is held, and R goes to the next one. Returns whether the event was one of these.
bool ReplayBar::handleCrashEvent(const SDL_Event& event) {
    const bool is_key = event.type == SDL_EVENT_KEY_DOWN || event.type == SDL_EVENT_KEY_UP;
    const bool is_button = event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN || event.type == SDL_EVENT_GAMEPAD_BUTTON_UP;
    const bool is_down = event.type == SDL_EVENT_KEY_DOWN || event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN;
    if ((is_key && event.key.key == SDLK_L) || (is_button && event.gbutton.button == SDL_GAMEPAD_BUTTON_LEFT_SHOULDER)) {
        m_race.setSlow(is_down);
        return true;
    }
    if ((is_key && event.key.key == SDLK_R) || (is_button && event.gbutton.button == SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER)) {
        if (is_down && !(is_key && event.key.repeat)) {
            m_race.nextCrash();
        }
        return true;
    }
    return false;
}

bool ReplayBar::handleEvent(const SDL_Event& event, const RaceWindow& window, Uint64 now_ns) {
    m_input.noticeDevice(event);
    if (isMouse(event)) {
        m_used_ns = now_ns;
        if (!m_race.showsCrashes()) {
            SDL_ShowCursor();
        }
        return handleMouse(event, window);
    }
    if (m_race.showsCrashes() && handleCrashEvent(event)) {
        return false;
    }
    std::optional<Button> button;
    if (event.type == SDL_EVENT_KEY_DOWN && (event.key.mod & SDL_KMOD_ALT) == 0) {
        button = buttonOf(event.key.key);
        const bool may_repeat = button == Button::BACK || button == Button::FORWARD;
        if (event.key.repeat && !may_repeat) {
            return false;
        }
    } else if (event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
        button = buttonOf(event.gbutton.button);
    } else if (event.type == SDL_EVENT_GAMEPAD_AXIS_MOTION && event.gaxis.axis == SDL_GAMEPAD_AXIS_LEFTX) {
        const bool is_pushed = std::abs(event.gaxis.value) > STICK_PUSHED;
        if (is_pushed && !m_stick_is_held) {
            button = event.gaxis.value > 0 ? Button::FORWARD : Button::BACK;
        }
        m_stick_is_held = is_pushed;
    }
    if (!button) {
        return false;
    }
    m_used_ns = now_ns;
    m_pointed.reset();
    return press(*button);
}

// --- Drawing ---

std::vector<Hint> ReplayBar::hints() const {
    const bool has_gamepad = m_input.deviceInUse() != KEYS_AND_MOUSE;
    const auto hint = [&](const char* key, const char* gamepad_button, const char* text) { return Hint{{langText(has_gamepad ? gamepad_button : key)}, langText(text)}; };
    if (m_race.showsCrashes()) {
        return {hint("replay.key.slow", "replay.button.slow", "replay.slow"), hint("replay.key.next_crash", "replay.button.next_crash", "replay.next_crash"),
                hint("replay.key.leave", "replay.button.leave", "replay.skip")};
    }
    return {hint("replay.key.play", "replay.button.confirm", "replay.play_or_pause"), hint("replay.key.time", "replay.button.time", "replay.time"),
            hint("replay.key.speed", "replay.button.speed", "replay.speed"),          hint("replay.key.rider", "replay.button.rider", "replay.rider"),
            hint("replay.key.camera", "replay.button.camera", "replay.camera"),       hint("replay.key.leave", "replay.button.leave", "replay.leave")};
}

void ReplayBar::drawCrash(MenuPainter& painter, float width) const {
    const Rider* const rider = m_race.watched();
    const std::string title = langText("replay.crash", {{"n", std::to_string(m_race.crash() + 1)}, {"count", std::to_string(m_race.crashCount())}});
    painter.textCentered(title, {0, 40, width, 60}, {40, 6.8f, 0, CREAM});
    painter.textCentered(rider != nullptr ? rider->name : "", {0, 96, width, 44}, {28, 4.6f, 0, ORANGE});
    painter.hintLine(hints(), {LEFT, BOTTOM - 40, width - 2 * LEFT, 32});
}

void ReplayBar::draw(MenuPainter& painter, float width, Uint64 now_ns) {
    if (m_race.showsCrashes()) {
        drawCrash(painter, width);
        return;
    }
    if (!isShown(now_ns)) {
        return;
    }
    painter.box({LEFT - 20, TOP, width - 2 * (LEFT - 20), BOTTOM - TOP}, {PLATE.r, PLATE.g, PLATE.b, 0.95f});
    const SDL_FRect line = timeRect(width);
    const float done = m_race.length() > 0 ? std::clamp(m_race.seconds() / m_race.length(), 0.0f, 1.0f) : 0;
    constexpr float THICK = 10;
    const float y = line.y + (line.h - THICK) / 2;
    painter.box({line.x, y, line.w, THICK}, {1, 1, 1, 0.25f});
    painter.box({line.x, y, line.w * done, THICK}, ORANGE);
    painter.box({line.x + line.w * done - 5, line.y, 10, line.h}, CREAM);
    painter.textCentered(timeText(m_race.seconds()), {LEFT, line.y, TIME_WIDTH, line.h}, NUMBERS);
    painter.textCentered(timeText(m_race.length()), {line.x + line.w, line.y, TIME_WIDTH, line.h}, NUMBERS);

    const std::string labels[BUTTON_COUNT] = {"-10 s", langText(m_race.isPaused() ? "replay.play" : "replay.pause"), "+10 s", "-", "+", "<", ">", langText("replay.camera"), langText("replay.leave")};
    for (int i = 0; i < BUTTON_COUNT; i++) {
        const auto button = static_cast<Button>(i);
        painter.choiceButton(labels[i], buttonRect(button, width), m_pointed == button ? ButtonLook::POINTED : ButtonLook::PLAIN);
    }
    painter.textCentered(std::format("{}x", m_race.speed()), partRect(PART_SPEED, width), NUMBERS);
    const Rider* const rider = m_race.watched();
    painter.textInside(rider != nullptr ? rider->name : "", partRect(PART_NAME, width), NUMBERS, true);
    painter.hintLine(hints(), {LEFT, BOTTOM - 48, width - 2 * LEFT, 32});
}
