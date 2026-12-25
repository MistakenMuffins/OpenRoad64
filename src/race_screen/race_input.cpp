#include "race_input.hpp"

#include <algorithm>
#include <cmath>

namespace {

constexpr float FULL_STICK = 80;      // see RiderInput
constexpr float STICK_MIDDLE = 0.1f;  // a gamepad's stick is never quite in the middle
constexpr float PRESSED = 0.5f;       // so far a stick or trigger has to go to count as a button
constexpr float MOUSE_WAY = 0.35f;    // full steering that far from the window's middle, in parts of its width

float withoutMiddle(float value) { return std::clamp((std::abs(value) - STICK_MIDDLE) / (1 - STICK_MIDDLE), 0.0f, 1.0f); }

float mouseSteer(const SDL_MouseMotionEvent& motion) {
    int width = 0;
    SDL_GetWindowSize(SDL_GetWindowFromID(motion.windowID), &width, nullptr);
    return width > 0 ? std::clamp((motion.x / static_cast<float>(width) - 0.5f) / MOUSE_WAY, -1.0f, 1.0f) : 0;
}

}  // namespace

void RaceInput::handleEvent(const SDL_Event& event) {
    switch (event.type) {
        case SDL_EVENT_KEY_DOWN:
        case SDL_EVENT_KEY_UP:
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        case SDL_EVENT_MOUSE_BUTTON_UP:
        case SDL_EVENT_MOUSE_MOTION:
        case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        case SDL_EVENT_GAMEPAD_BUTTON_UP:
        case SDL_EVENT_GAMEPAD_AXIS_MOTION:
        case SDL_EVENT_GAMEPAD_REMOVED: m_events.push_back(event); break;
        default: break;
    }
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
    for (Button& key : m_keys) {
        key.was_pressed = false;
    }
    for (Button& button : m_mouse_buttons) {
        button.was_pressed = false;
    }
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
    while (!m_events.empty() && m_events.front().common.timestamp <= time_ns) {
        apply(m_events.front());
        m_events.pop_front();
    }
}

void RaceInput::apply(const SDL_Event& event) {
    switch (event.type) {
        case SDL_EVENT_KEY_DOWN:
        case SDL_EVENT_KEY_UP:
            if (!event.key.repeat && event.key.scancode < SDL_SCANCODE_COUNT) {
                m_keys[event.key.scancode].set(event.type == SDL_EVENT_KEY_DOWN);
            }
            break;
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        case SDL_EVENT_MOUSE_BUTTON_UP:
            if (event.button.button < m_mouse_buttons.size()) {
                m_mouse_buttons[event.button.button].set(event.type == SDL_EVENT_MOUSE_BUTTON_DOWN);
            }
            break;
        case SDL_EVENT_MOUSE_MOTION: m_mouse_steer = mouseSteer(event.motion); break;
        case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        case SDL_EVENT_GAMEPAD_BUTTON_UP:
            if (event.gbutton.button < SDL_GAMEPAD_BUTTON_COUNT) {
                m_gamepads[event.gbutton.which].buttons[event.gbutton.button].set(event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN);
            }
            break;
        case SDL_EVENT_GAMEPAD_AXIS_MOTION:
            if (event.gaxis.axis < SDL_GAMEPAD_AXIS_COUNT) {
                Axis& axis = m_gamepads[event.gaxis.which].axes[event.gaxis.axis];
                axis.now = std::max(static_cast<float>(event.gaxis.value) / SDL_JOYSTICK_AXIS_MAX, -1.0f);
                axis.most = axis.has_moved && std::abs(axis.most) > std::abs(axis.now) ? axis.most : axis.now;
                axis.has_moved = true;
            }
            break;
        case SDL_EVENT_GAMEPAD_REMOVED: m_gamepads.erase(event.gdevice.which); break;
        default: break;
    }
}

void RaceInput::releaseAll() {
    m_events.clear();
    m_keys = {};
    m_mouse_buttons = {};
    m_gamepads.clear();
}

float RaceInput::strengthOf(const PlayerDevices& devices, int input, bool with_keys) const {
    float strength = 0;
    for (int set = 0; set < KEY_SET_COUNT; set++) {
        if (with_keys && devices.keys[set] && m_keys[m_controls.keys[set][input]].counts()) {
            strength = 1;
        }
    }
    const PadInput& pad = m_controls.pad[input];
    for (const SDL_JoystickID id : devices.gamepads) {
        const auto gamepad = m_gamepads.find(id);
        if (gamepad == m_gamepads.end()) {
            continue;
        }
        if (pad.button != SDL_GAMEPAD_BUTTON_INVALID) {
            strength = gamepad->second.buttons[pad.button].counts() ? 1 : strength;
        } else {
            const float value = gamepad->second.axes[pad.axis].value() * static_cast<float>(pad.direction);
            strength = value > 0 ? std::max(strength, withoutMiddle(value)) : strength;
        }
    }
    return strength;
}

RiderInput RaceInput::inputOf(int player, bool with_keys) const {
    const PlayerDevices& devices = m_devices[static_cast<std::size_t>(player)];
    const auto strength = [&](int input) { return strengthOf(devices, input, with_keys); };
    const auto is_held = [&](int input) { return strength(input) >= PRESSED; };
    const auto mouse_holds = [&](int button) { return devices.mouse && m_mouse_buttons[button].counts(); };

    float steer = strength(N64_STICK_RIGHT) - strength(N64_STICK_LEFT);
    if (devices.mouse && steer == 0) {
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
    input.buttons.set(RideButton::NEXT_WEAPON, is_held(N64_C_UP));
    input.buttons.set(RideButton::PUNCH, is_held(N64_C_RIGHT));
    input.buttons.set(RideButton::BACKHAND, is_held(N64_C_DOWN));
    input.buttons.set(RideButton::KICK, is_held(N64_C_LEFT));
    return input;
}

int RaceInput::whoHas(SDL_JoystickID gamepad) const {
    const auto has_it = [&](const PlayerDevices& devices) { return std::ranges::find(devices.gamepads, gamepad) != devices.gamepads.end(); };
    const auto found = std::ranges::find_if(m_devices, has_it);
    return found == m_devices.end() ? -1 : static_cast<int>(found - m_devices.begin());
}

int RaceInput::whoTalks(const SDL_Event& event) const {
    constexpr SDL_Scancode KEY = SDL_SCANCODE_T;
    if (event.type != SDL_EVENT_KEY_DOWN || event.key.repeat || event.key.scancode != KEY) {
        return -1;
    }
    int first = 0;  // who has the keyboard, or just the first player
    for (std::size_t player = m_devices.size(); player-- > 0;) {
        for (int set = 0; set < KEY_SET_COUNT; set++) {
            if (!m_devices[player].keys[set]) {
                continue;
            }
            if (std::ranges::find(m_controls.keys[set], KEY) != m_controls.keys[set].end()) {
                return -1;
            }
            first = static_cast<int>(player);
        }
    }
    return first;
}

int RaceInput::whoPauses(const SDL_Event& event) const {
    if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat) {
        for (std::size_t player = 0; player < m_devices.size(); player++) {
            for (int set = 0; set < KEY_SET_COUNT; set++) {
                if (m_devices[player].keys[set] && event.key.scancode == m_controls.keys[set][N64_START]) {
                    return static_cast<int>(player);
                }
            }
        }
        return event.key.key == SDLK_ESCAPE ? 0 : -1;  // always, whatever the controls are
    }
    const PadInput& pad = m_controls.pad[N64_START];
    if (event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && event.gbutton.button == pad.button) {
        return whoHas(event.gbutton.which);
    }
    if (event.type == SDL_EVENT_GAMEPAD_AXIS_MOTION && event.gaxis.axis == pad.axis &&
        static_cast<float>(event.gaxis.value * pad.direction) > PRESSED * SDL_JOYSTICK_AXIS_MAX) {
        return whoHas(event.gaxis.which);
    }
    return -1;
}
