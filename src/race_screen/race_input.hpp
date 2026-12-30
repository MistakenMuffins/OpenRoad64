// Turns keys, mouse and gamepads into what each player does in each step of the race. Events keep their time and count
// for the step in which they happened, so it doesn't matter how often pictures are drawn. Whatever was pressed and let
// go again between two steps still counts for one.
//
// A player rides with one device at a time: keyboard and mouse, or one gamepad. It is the one of his that he used last. A
// key of his, a mouse or gamepad button, or a stick or trigger pushed halfway changes it, and counts for the ride already.
#pragma once
#include <SDL3/SDL.h>

#include <array>
#include <deque>
#include <map>
#include <span>
#include <vector>

#include "game/world.hpp"
#include "race_view/free_look.hpp"
#include "settings/controls.hpp"
#include "settings/mod_settings.hpp"
#include "settings/race_choices.hpp"

// Moved, clicked, or its wheel turned.
inline bool isMouse(const SDL_Event& event) { return event.type >= SDL_EVENT_MOUSE_MOTION && event.type <= SDL_EVENT_MOUSE_WHEEL; }

struct ModInputOf {
    std::string mod;  // its ID
    ModInput input;
};

class RaceInput {
public:
    explicit RaceInput(const Controls& controls) : m_controls(controls) {}

    // The buttons that mods have added, in the race's order. `settings` has what the players have made of them; it has to stay.
    void setModInputs(const ModSettings& settings, std::vector<ModInputOf> inputs);

    void setDevices(std::vector<PlayerDevices> devices);
    const std::vector<PlayerDevices>& devices() const { return m_devices; }

    // The gamepad that he rides with now, or KEYS_AND_MOUSE.
    SDL_JoystickID deviceInUse(int player) const { return m_in_use[static_cast<std::size_t>(player)]; }

    // `is_typing`: the keys write something now, so nobody begins to ride with them.
    void handleEvent(const SDL_Event& event, bool is_typing = false);
    // Until `time_ns`, as SDL_GetTicksNS() counts. Then inputOf() is what the step that ends there needs.
    void advanceTo(Uint64 time_ns);
    // The same for a step that hasn't ended yet: inputOf() is what it would need if nothing changed any more. The step's
    // own advanceTo() still comes, with the same result as if nobody had looked.
    void lookAt(Uint64 time_ns);
    RiderInput inputOf(int player, bool with_keys = true) const;
    // Of the gamepad that he rides with now, for a picture.
    StickPush stickPushOf(int player) const;
    // For whoever watches a replay: with any gamepad, whatever the sticks do in a race.
    StickPush watcherPush() const;
    // The one whose camera the mouse turns, and who fights with it, or -1. There is only one mouse: it is that of whoever
    // chose it to ride with, else of the first one with keys who wants it so.
    int whoLooksWithMouse() const;
    // How far he moved it since the last call, to the right and down.
    SDL_FPoint takeMouseWay(int player);
    // This press of a gamepad's button was for a menu, so it doesn't count for the ride, however long the button is held.
    void ignorePress(const SDL_Event& event);
    // As if everything had been let go: the window lost the keyboard.
    void releaseAll();

    // Who pressed his pause button with this event, or -1.
    int whoPauses(const SDL_Event& event) const;
    // Who wants to type something to the others, or -1: the key is T, unless somebody rides with it.
    int whoTalks(const SDL_Event& event) const;
    // Who rides with keys, or just the first player.
    int whoHasKeys() const;
    // Whose gamepad it is, or -1.
    int whoHas(SDL_JoystickID gamepad) const;

private:
    // Something that is held or not, and whether it was held at any time since the last step.
    struct Button {
        bool is_held = false;
        bool was_pressed = false;
        void set(bool down) {
            is_held = down;
            was_pressed |= down;
        }
        bool counts() const { return is_held || was_pressed; }
    };
    struct Axis {
        float now = 0;   // -1 to 1
        float most = 0;  // farthest from the middle since the last step
        bool has_moved = false;
        bool is_pushed = false;  // far enough to be meant
        float value() const { return has_moved ? most : now; }
    };
    struct Gamepad {
        std::array<Button, SDL_GAMEPAD_BUTTON_COUNT> buttons;
        std::array<Axis, SDL_GAMEPAD_AXIS_COUNT> axes;
    };

    static bool isDown(const Gamepad& gamepad, const PadInput& pad);
    static void addRightStick(StickPush& push, const Gamepad& gamepad, bool moves_camera);

    struct WaitingEvent {
        SDL_Event event;
        bool is_typing;
    };

    void beginStep();
    void takeModButtons();
    ModButtons modButtonsOf(int player, bool with_keys) const;
    void applyUntil(Uint64 time_ns);
    void apply(const SDL_Event& event, bool is_typing);
    void useKey(SDL_Scancode key);
    void useMouse();
    void useGamepad(SDL_JoystickID gamepad);
    bool looksWithMouse(int player) const { return player == whoLooksWithMouse() && deviceInUse(player) == KEYS_AND_MOUSE; }
    void turnWheel(float notches);
    float strengthOf(int player, int input, bool with_keys) const;  // of an N64Input: 0 to 1

    const Controls& m_controls;
    const ModSettings* m_mod_settings = nullptr;
    std::vector<ModInputOf> m_mod_inputs;
    std::vector<std::array<ModButton, MAX_SCREEN_PLAYERS>> m_mod_buttons;  // for each of those, by player
    decltype(ModSettings::buttons) m_known_buttons;                        // the settings that they were made of
    std::vector<PlayerDevices> m_devices;  // by player
    std::vector<SDL_JoystickID> m_in_use;  // by player, see deviceInUse()
    std::deque<WaitingEvent> m_events;     // that no step has seen yet
    std::array<Button, SDL_SCANCODE_COUNT> m_keys;
    std::map<SDL_JoystickID, Gamepad> m_gamepads;
    std::array<Button, 8> m_mouse_buttons;
    float m_mouse_steer = 0;  // -1 to 1
    SDL_FPoint m_mouse_way = {};  // see takeMouseWay()
    // The wheel presses a button once for each notch. It has to be let go for a step between two of them.
    bool m_is_wheel_down = false;
    int m_waiting_notches = 0;
    float m_part_of_notch = 0;  // some wheels turn more finely
    bool m_has_looked = false;  // the step has begun with lookAt()
};
