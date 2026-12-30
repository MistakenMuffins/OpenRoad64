#include "race_input.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace {

constexpr float FULL_STICK = 80;      // see RiderInput
constexpr float STICK_MIDDLE = 0.1f;  // a gamepad's stick is never quite in the middle
constexpr float CAMERA_MIDDLE = 0.25f;  // more, as the camera only goes back by itself if nobody pushes. Some worn sticks rest at 0.2
constexpr float PRESSED = 0.5f;       // so far a stick or trigger has to go to count as a button
constexpr float LET_GO = 0.3f;        // and so far back before it can be pushed again
constexpr float MOUSE_WAY = 0.35f;    // full steering that far from the window's middle, in parts of its width

float withoutMiddle(float value, float middle = STICK_MIDDLE) { return std::clamp((std::abs(value) - middle) / (1 - middle), 0.0f, 1.0f); }

float mouseSteer(const SDL_MouseMotionEvent& motion) {
    int width = 0;
    SDL_GetWindowSize(SDL_GetWindowFromID(motion.windowID), &width, nullptr);
    return width > 0 ? std::clamp((motion.x / static_cast<float>(width) - 0.5f) / MOUSE_WAY, -1.0f, 1.0f) : 0;
}

}  // namespace

void RaceInput::setDevices(std::vector<PlayerDevices> devices) {
    m_devices = std::move(devices);
    m_in_use.resize(m_devices.size(), KEYS_AND_MOUSE);
    for (std::size_t player = 0; player < m_devices.size(); player++) {
        const PlayerDevices& his = m_devices[player];
        const bool has_keys = his.hasKeys() || his.mouse;
        SDL_JoystickID& in_use = m_in_use[player];
        const bool still_has_it = in_use == KEYS_AND_MOUSE ? has_keys : std::ranges::find(his.gamepads, in_use) != his.gamepads.end();
        if (!still_has_it) {
            in_use = has_keys || his.gamepads.empty() ? KEYS_AND_MOUSE : his.gamepads[0];
        }
    }
}

void RaceInput::handleEvent(const SDL_Event& event, bool is_typing) {
    // The camera belongs to the pictures, not to the steps, so it doesn't wait for one.
    if (const int player = whoLooksWithMouse(); event.type == SDL_EVENT_MOUSE_MOTION && player >= 0 && looksWithMouse(player)) {
        m_mouse_way.x += event.motion.xrel;
        m_mouse_way.y += event.motion.yrel;
    }
    switch (event.type) {
        case SDL_EVENT_KEY_DOWN:
        case SDL_EVENT_KEY_UP:
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        case SDL_EVENT_MOUSE_BUTTON_UP:
        case SDL_EVENT_MOUSE_WHEEL:
        case SDL_EVENT_MOUSE_MOTION:
        case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        case SDL_EVENT_GAMEPAD_BUTTON_UP:
        case SDL_EVENT_GAMEPAD_AXIS_MOTION:
        case SDL_EVENT_GAMEPAD_REMOVED: m_events.push_back({event, is_typing}); break;
        default: break;
    }
}

void RaceInput::setModInputs(const ModSettings& settings, std::vector<ModInputOf> inputs) {
    m_mod_settings = &settings;
    m_mod_inputs = std::move(inputs);
    m_mod_buttons.clear();
    takeModButtons();
}

// The player may have chosen others, also during the race.
void RaceInput::takeModButtons() {
    if (m_mod_inputs.empty() || (!m_mod_buttons.empty() && m_known_buttons == m_mod_settings->buttons)) {
        return;
    }
    m_known_buttons = m_mod_settings->buttons;
    m_mod_buttons.assign(m_mod_inputs.size(), {});
    for (std::size_t i = 0; i < m_mod_inputs.size(); i++) {
        for (int player = 0; player < MAX_SCREEN_PLAYERS; player++) {
            m_mod_buttons[i][static_cast<std::size_t>(player)] = buttonOf(*m_mod_settings, player, m_mod_inputs[i].mod, m_mod_inputs[i].input);
        }
    }
}

// With any device of his, whichever he rides with: they don't change that.
ModButtons RaceInput::modButtonsOf(int player, bool with_keys) const {
    ModButtons pressed;
    const PlayerDevices& devices = m_devices[static_cast<std::size_t>(player)];
    for (std::size_t i = 0; i < m_mod_buttons.size(); i++) {
        const ModButton& button = m_mod_buttons[i][static_cast<std::size_t>(player)];
        bool is_down = with_keys && devices.hasKeys() && button.key != SDL_SCANCODE_UNKNOWN && m_keys[button.key].counts();
        for (const SDL_JoystickID id : devices.gamepads) {
            const auto gamepad = m_gamepads.find(id);
            is_down |= gamepad != m_gamepads.end() && isDown(gamepad->second, button.pad);
        }
        if (is_down) {
            pressed.press(i);
        }
    }
    return pressed;
}

bool RaceInput::isDown(const Gamepad& gamepad, const PadInput& pad) {
    if (pad.button != SDL_GAMEPAD_BUTTON_INVALID) {
        return gamepad.buttons[pad.button].counts();
    }
    return pad.exists() && gamepad.axes[pad.axis].value() * static_cast<float>(pad.direction) >= PRESSED;
}

void RaceInput::advanceTo(Uint64 time_ns) {
    if (!m_has_looked) {
        beginStep();
    }
    m_has_looked = false;
    applyUntil(time_ns);
}

void RaceInput::lookAt(Uint64 time_ns) {
    if (!m_has_looked) {
        beginStep();
    }
    m_has_looked = true;
    applyUntil(time_ns);
}

void RaceInput::beginStep() {
    takeModButtons();
    for (Button& key : m_keys) {
        key.was_pressed = false;
    }
    for (Button& button : m_mouse_buttons) {
        button.was_pressed = false;
    }
    m_is_wheel_down = !m_is_wheel_down && m_waiting_notches > 0;
    m_waiting_notches -= m_is_wheel_down ? 1 : 0;
    for (auto& [id, gamepad] : m_gamepads) {
        for (Button& button : gamepad.buttons) {
            button.was_pressed = false;
        }
        for (Axis& axis : gamepad.axes) {
            axis.has_moved = false;
        }
    }
}

void RaceInput::applyUntil(Uint64 time_ns) {
    while (!m_events.empty() && m_events.front().event.common.timestamp <= time_ns) {
        apply(m_events.front().event, m_events.front().is_typing);
        m_events.pop_front();
    }
}

void RaceInput::useKey(SDL_Scancode key) {
    for (std::size_t player = 0; player < m_devices.size(); player++) {
        for (int set = 0; set < MAX_SCREEN_PLAYERS; set++) {
            if (m_devices[player].keys[set] && std::ranges::find(m_controls.players[set].keys, key) != m_controls.players[set].keys.end()) {
                m_in_use[player] = KEYS_AND_MOUSE;
            }
        }
    }
}

void RaceInput::useMouse() {
    const int looking = whoLooksWithMouse();
    for (std::size_t player = 0; player < m_devices.size(); player++) {
        if (m_devices[player].mouse || static_cast<int>(player) == looking) {
            m_in_use[player] = KEYS_AND_MOUSE;
        }
    }
}

void RaceInput::useGamepad(SDL_JoystickID gamepad) {
    if (const int player = whoHas(gamepad); player >= 0) {
        m_in_use[static_cast<std::size_t>(player)] = gamepad;
    }
}

void RaceInput::apply(const SDL_Event& event, bool is_typing) {
    switch (event.type) {
        case SDL_EVENT_KEY_DOWN:
        case SDL_EVENT_KEY_UP:
            // Of an unknown key there may be many, and it also stands for no key at all.
            if (!event.key.repeat && event.key.scancode != SDL_SCANCODE_UNKNOWN && event.key.scancode < SDL_SCANCODE_COUNT) {
                m_keys[event.key.scancode].set(event.type == SDL_EVENT_KEY_DOWN);
                if (event.type == SDL_EVENT_KEY_DOWN && !is_typing) {
                    useKey(event.key.scancode);
                }
            }
            break;
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        case SDL_EVENT_MOUSE_BUTTON_UP:
            if (event.button.button < m_mouse_buttons.size()) {
                m_mouse_buttons[event.button.button].set(event.type == SDL_EVENT_MOUSE_BUTTON_DOWN);
                if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
                    useMouse();
                }
            }
            break;
        case SDL_EVENT_MOUSE_WHEEL:
            if (whoLooksWithMouse() >= 0) {
                useMouse();
                turnWheel(event.wheel.y);
            }
            break;
        case SDL_EVENT_MOUSE_MOTION: m_mouse_steer = mouseSteer(event.motion); break;
        case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        case SDL_EVENT_GAMEPAD_BUTTON_UP:
            if (event.gbutton.button < SDL_GAMEPAD_BUTTON_COUNT) {
                m_gamepads[event.gbutton.which].buttons[event.gbutton.button].set(event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN);
                if (event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
                    useGamepad(event.gbutton.which);
                }
            }
            break;
        case SDL_EVENT_GAMEPAD_AXIS_MOTION:
            if (event.gaxis.axis < SDL_GAMEPAD_AXIS_COUNT) {
                Axis& axis = m_gamepads[event.gaxis.which].axes[event.gaxis.axis];
                axis.now = std::max(static_cast<float>(event.gaxis.value) / SDL_JOYSTICK_AXIS_MAX, -1.0f);
                axis.most = axis.has_moved && std::abs(axis.most) > std::abs(axis.now) ? axis.most : axis.now;
                axis.has_moved = true;
                const float way = std::abs(axis.now);
                if (way >= PRESSED && !axis.is_pushed) {
                    axis.is_pushed = true;
                    useGamepad(event.gaxis.which);
                } else if (way < LET_GO) {
                    axis.is_pushed = false;
                }
            }
            break;
        case SDL_EVENT_GAMEPAD_REMOVED: m_gamepads.erase(event.gdevice.which); break;
        default: break;
    }
}

// Either way is the next weapon: the game has no way back.
void RaceInput::turnWheel(float notches) {
    constexpr int MOST_WAITING = 3;  // more would still go on when the hand has long stopped
    if (notches * m_part_of_notch < 0) {
        m_part_of_notch = 0;
    }
    m_part_of_notch += notches;
    const float whole = std::trunc(m_part_of_notch);
    m_part_of_notch -= whole;
    m_waiting_notches = static_cast<int>(std::min(static_cast<float>(m_waiting_notches) + std::abs(whole), static_cast<float>(MOST_WAITING)));
}

void RaceInput::ignorePress(const SDL_Event& event) {
    if (event.type != SDL_EVENT_GAMEPAD_BUTTON_DOWN || event.gbutton.button >= SDL_GAMEPAD_BUTTON_COUNT) {
        return;
    }
    std::erase_if(m_events, [&](const WaitingEvent& waiting) {
        const SDL_Event& other = waiting.event;
        return other.type == event.type && other.gbutton.which == event.gbutton.which && other.gbutton.button == event.gbutton.button;
    });
    m_gamepads[event.gbutton.which].buttons[event.gbutton.button] = {};
}

void RaceInput::releaseAll() {
    m_events.clear();
    m_keys = {};
    m_mouse_buttons = {};
    m_mouse_way = {};
    m_is_wheel_down = false;
    m_waiting_notches = 0;
    m_part_of_notch = 0;
    m_gamepads.clear();
}

float RaceInput::strengthOf(int player, int input, bool with_keys) const {
    const SDL_JoystickID in_use = deviceInUse(player);
    if (in_use == KEYS_AND_MOUSE) {
        const PlayerDevices& devices = m_devices[static_cast<std::size_t>(player)];
        bool is_down = false;
        for (int set = 0; set < MAX_SCREEN_PLAYERS; set++) {
            is_down |= with_keys && devices.keys[set] && m_keys[m_controls.players[set].keys[input]].counts();
        }
        return is_down ? 1.0f : 0.0f;
    }
    const auto gamepad = m_gamepads.find(in_use);
    if (gamepad == m_gamepads.end()) {
        return 0;
    }
    const PadInput& pad = padsInUse(m_controls.players[static_cast<std::size_t>(player)])[input];
    if (pad.button != SDL_GAMEPAD_BUTTON_INVALID) {
        return gamepad->second.buttons[pad.button].counts() ? 1.0f : 0.0f;
    }
    if (!pad.exists()) {
        return 0;
    }
    const float value = gamepad->second.axes[pad.axis].value() * static_cast<float>(pad.direction);
    return value > 0 ? withoutMiddle(value) : 0;
}

RiderInput RaceInput::inputOf(int player, bool with_keys) const {
    const bool fights_with_mouse = looksWithMouse(player);
    const bool has_mouse = !fights_with_mouse && m_devices[static_cast<std::size_t>(player)].mouse && deviceInUse(player) == KEYS_AND_MOUSE;
    const auto strength = [&](int input) { return strengthOf(player, input, with_keys); };
    const auto is_held = [&](int input) { return strength(input) >= PRESSED; };
    const auto mouse_holds = [&](int button) { return has_mouse && m_mouse_buttons[button].counts(); };
    const auto mouse_hits = [&](int button) { return fights_with_mouse && m_mouse_buttons[button].counts(); };

    float steer = strength(N64_STICK_RIGHT) - strength(N64_STICK_LEFT);
    if (has_mouse && steer == 0) {
        steer = m_mouse_steer;
    }
    RiderInput input;
    input.steer = static_cast<std::int8_t>(std::lround(steer * FULL_STICK));
    input.pitch = static_cast<std::int8_t>(std::lround((strength(N64_STICK_UP) - strength(N64_STICK_DOWN)) * FULL_STICK));
    // On or off, as the N64's button. A trigger by degrees would only ask for fewer turns, and the engine brakes down to them.
    const bool has_throttle = mouse_holds(SDL_BUTTON_LEFT) || is_held(N64_Z);
    input.throttle = has_throttle ? 255 : 0;
    input.buttons.set(RideButton::BRAKE, is_held(N64_R) || is_held(N64_B) || mouse_holds(SDL_BUTTON_RIGHT));
    input.buttons.set(RideButton::WHEELIE, is_held(N64_A) || mouse_holds(SDL_BUTTON_MIDDLE));
    input.buttons.set(RideButton::TAUNT, is_held(N64_L));
    input.buttons.set(RideButton::NEXT_WEAPON, is_held(N64_C_UP) || (fights_with_mouse && m_is_wheel_down));
    input.buttons.set(RideButton::PUNCH, is_held(N64_C_RIGHT) || mouse_hits(SDL_BUTTON_LEFT));
    input.buttons.set(RideButton::BACKHAND, is_held(N64_C_DOWN) || mouse_hits(SDL_BUTTON_RIGHT));
    input.buttons.set(RideButton::KICK, is_held(N64_C_LEFT));
    input.buttons.set(RideButton::LIGHTS, is_held(LIGHTS_INPUT));
    input.mod_buttons = modButtonsOf(player, with_keys);
    return input;
}

// Added to `push`: how a gamepad's right stick turns the camera. Usually it says where to look, and the camera goes down to look up.
void RaceInput::addRightStick(StickPush& push, const Gamepad& gamepad, bool moves_camera) {
    const float x = gamepad.axes[SDL_GAMEPAD_AXIS_RIGHTX].now;
    const float y = gamepad.axes[SDL_GAMEPAD_AXIS_RIGHTY].now;  // 1 is down
    const float way = std::hypot(x, y);
    if (const float strength = withoutMiddle(way, CAMERA_MIDDLE); strength > 0) {
        const float speed = strength * strength / way;  // finer near the middle
        push.turn = x * speed;
        push.raise = moves_camera ? y * speed : -y * speed;
    }
}

StickPush RaceInput::stickPushOf(int player) const {
    const PlayerControls& controls = m_controls.players[static_cast<std::size_t>(player)];
    StickPush push;
    const bool has_stick = controls.right_stick != RIGHT_STICK_FIGHTS;
    push.is_on = has_stick || player == whoLooksWithMouse();
    push.goes_back = looksWithMouse(player) && m_mouse_buttons[SDL_BUTTON_MIDDLE].counts();
    const auto gamepad = m_gamepads.find(deviceInUse(player));
    if (!has_stick || gamepad == m_gamepads.end()) {
        return push;
    }
    addRightStick(push, gamepad->second, controls.right_stick == RIGHT_STICK_CAMERA);
    constexpr PadInput PRESS = {SDL_GAMEPAD_BUTTON_RIGHT_STICK};
    const bool is_press_free = std::ranges::find(controls.camera_pad, PRESS) == controls.camera_pad.end();
    push.goes_back = is_press_free && gamepad->second.buttons[SDL_GAMEPAD_BUTTON_RIGHT_STICK].counts();
    return push;
}

StickPush RaceInput::watcherPush() const {
    StickPush push;
    push.is_on = true;
    for (const auto& [id, gamepad] : m_gamepads) {
        const int player = std::max(whoHas(id), 0);
        addRightStick(push, gamepad, m_controls.players[static_cast<std::size_t>(player)].right_stick == RIGHT_STICK_CAMERA);
        push.goes_back = push.goes_back || gamepad.buttons[SDL_GAMEPAD_BUTTON_RIGHT_STICK].counts();
    }
    return push;
}

int RaceInput::whoLooksWithMouse() const {
    const auto rides_with_it = std::ranges::find_if(m_devices, &PlayerDevices::mouse);
    for (std::size_t player = 0; player < m_devices.size(); player++) {
        const bool may_have_it = rides_with_it != m_devices.end() ? &m_devices[player] == &*rides_with_it : m_devices[player].hasKeys();
        if (may_have_it && m_controls.players[player].has_mouse_look) {
            return static_cast<int>(player);
        }
    }
    return -1;
}

SDL_FPoint RaceInput::takeMouseWay(int player) { return player == whoLooksWithMouse() ? std::exchange(m_mouse_way, {}) : SDL_FPoint{}; }

int RaceInput::whoHas(SDL_JoystickID gamepad) const {
    const auto has_it = [&](const PlayerDevices& devices) { return std::ranges::find(devices.gamepads, gamepad) != devices.gamepads.end(); };
    const auto found = std::ranges::find_if(m_devices, has_it);
    return found == m_devices.end() ? -1 : static_cast<int>(found - m_devices.begin());
}

int RaceInput::whoHasKeys() const {
    const auto has_keys = [](const PlayerDevices& devices) { return std::ranges::any_of(devices.keys, [](bool has_set) { return has_set; }); };
    const auto found = std::ranges::find_if(m_devices, has_keys);
    return found == m_devices.end() ? 0 : static_cast<int>(found - m_devices.begin());
}

int RaceInput::whoTalks(const SDL_Event& event) const {
    constexpr SDL_Scancode KEY = SDL_SCANCODE_T;
    if (event.type != SDL_EVENT_KEY_DOWN || event.key.repeat || event.key.scancode != KEY) {
        return -1;
    }
    for (const PlayerDevices& devices : m_devices) {
        const auto player = static_cast<std::size_t>(&devices - m_devices.data());
        if (devices.hasKeys() && std::ranges::any_of(m_mod_buttons, [&](const auto& buttons) { return buttons[player].key == KEY; })) {
            return -1;
        }
        for (int set = 0; set < MAX_SCREEN_PLAYERS; set++) {
            if (devices.keys[set] && std::ranges::find(m_controls.players[set].keys, KEY) != m_controls.players[set].keys.end()) {
                return -1;
            }
        }
    }
    return whoHasKeys();
}

int RaceInput::whoPauses(const SDL_Event& event) const {
    if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat) {
        for (std::size_t player = 0; player < m_devices.size(); player++) {
            for (int set = 0; set < MAX_SCREEN_PLAYERS; set++) {
                if (m_devices[player].keys[set] && event.key.scancode != SDL_SCANCODE_UNKNOWN && event.key.scancode == m_controls.players[set].keys[N64_START]) {
                    return static_cast<int>(player);
                }
            }
        }
        return event.key.key == SDLK_ESCAPE ? 0 : -1;  // always, whatever the controls are
    }
    const bool is_button = event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN;
    if (!is_button && event.type != SDL_EVENT_GAMEPAD_AXIS_MOTION) {
        return -1;
    }
    const int player = whoHas(is_button ? event.gbutton.which : event.gaxis.which);
    if (player < 0) {
        return -1;
    }
    const PadInput& pad = padsInUse(m_controls.players[static_cast<std::size_t>(player)])[N64_START];
    const bool is_pause = is_button ? event.gbutton.button == pad.button
                                    : event.gaxis.axis == pad.axis && static_cast<float>(event.gaxis.value * pad.direction) > PRESSED * SDL_JOYSTICK_AXIS_MAX;
    return is_pause ? player : -1;
}
