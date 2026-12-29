// What the tests of the World Editor and the Animation Maker do with them, as somebody at the mouse, the keys or a gamepad.
#pragma once

#include <cmath>
#include <filesystem>
#include <format>
#include <string>
#include <utility>

#include "../check_test.hpp"
#include "../render/render_test_tools.hpp"
#include "debug/watchdog.hpp"
#include "race_screen/race_screen.hpp"
#include "world_editor/editor_controls.hpp"

// An editor and what is done with it.
template <typename Editor>
class HandsOf {
public:
    HandsOf(Drawing& drawing, const Settings& settings, const std::filesystem::path& mods, std::string pictures)
        : editor(drawing, settings, mods, nullptr), m_drawing(drawing), m_pictures(std::move(pictures)) {
        if (editor.hasWindow()) {
            SDL_SetWindowSize(editor.window().window(), 1280, 720);
            SDL_SyncWindow(editor.window().window());
        }
    }

    Editor editor;

    void go(double seconds) {
        for (const Uint64 end = m_now + static_cast<Uint64>(seconds * 1e9); m_now < end;) {
            reportAlive();
            m_now += SDL_NS_PER_SECOND / 30;
            editor.draw(m_now);
        }
    }
    Picture picture(const std::string& name, int width = 1920, int height = 1080) {
        const ImageId image = m_drawing.renderer->addImage(width, height);
        Frame frame = editor.frame(width, height);
        frame.window = {};
        frame.image = image;
        expect(m_drawing.renderer->draw({&frame, 1}) == DrawResult::DRAWN, "a picture is drawn");
        Picture picture = m_drawing.renderer->readImage(image);
        savePicture(picture, std::format("{}{}.ppm", m_pictures, name));
        m_drawing.renderer->remove(image);
        editor.frame();
        return picture;
    }
    void mouse(SDL_FPoint at, Uint32 type, Uint8 button = 0) {
        int width = 0, height = 0;
        SDL_GetWindowSize(editor.window().window(), &width, &height);
        const float scale = static_cast<float>(height) / 1080;
        const SDL_FPoint zero = editor.window().toLayout(0, 0);
        SDL_Event event = {};
        event.type = type;
        if (type == SDL_EVENT_MOUSE_MOTION) {
            event.motion.x = (at.x - zero.x) * scale;
            event.motion.y = (at.y - zero.y) * scale;
        } else {
            event.button.x = (at.x - zero.x) * scale;
            event.button.y = (at.y - zero.y) * scale;
            event.button.button = button;
        }
        editor.handleEvent(event);
    }
    void moveTo(SDL_FPoint at) { mouse(at, SDL_EVENT_MOUSE_MOTION); }
    void down(SDL_FPoint at, Uint8 button = SDL_BUTTON_LEFT) {
        moveTo(at);
        mouse(at, SDL_EVENT_MOUSE_BUTTON_DOWN, button);
    }
    void click(SDL_FPoint at, Uint8 button = SDL_BUTTON_LEFT) {
        down(at, button);
        mouse(at, SDL_EVENT_MOUSE_BUTTON_UP, button);
    }
    void drag(SDL_FPoint from, SDL_FPoint to, Uint8 button = SDL_BUTTON_LEFT) {
        down(from, button);
        moveTo({(from.x + to.x) / 2, (from.y + to.y) / 2});
        moveTo(to);
        mouse(to, SDL_EVENT_MOUSE_BUTTON_UP, button);
    }
    void key(SDL_Keycode code, SDL_Scancode place = SDL_SCANCODE_UNKNOWN, SDL_Keymod with = SDL_KMOD_NONE, bool is_down = true) {
        SDL_Event event = {};
        event.type = is_down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
        event.key.key = code;
        event.key.scancode = place != SDL_SCANCODE_UNKNOWN ? place : SDL_GetScancodeFromKey(code, nullptr);
        event.key.mod = with;
        event.key.down = is_down;
        editor.handleEvent(event);
    }
    void type(const char* letters) {
        SDL_Event event = {};
        event.type = SDL_EVENT_TEXT_INPUT;
        event.text.text = letters;
        editor.handleEvent(event);
    }
    void padButton(SDL_GamepadButton button) {
        padButton(button, true);
        padButton(button, false);
    }
    void padButton(SDL_GamepadButton button, bool is_down) {
        SDL_Event event = {};
        event.type = is_down ? SDL_EVENT_GAMEPAD_BUTTON_DOWN : SDL_EVENT_GAMEPAD_BUTTON_UP;
        event.gbutton.button = static_cast<Uint8>(button);
        event.gbutton.down = is_down;
        editor.handleEvent(event);
    }
    void stick(SDL_GamepadAxis axis, Sint16 value) {
        SDL_Event event = {};
        event.type = SDL_EVENT_GAMEPAD_AXIS_MOTION;
        event.gaxis.axis = static_cast<Uint8>(axis);
        event.gaxis.value = value;
        editor.handleEvent(event);
    }
    SDL_FPoint middleOfControl(int id, float across = 0.5f) {
        for (const EditorControl& control : editor.controls()) {
            if (control.id == id) {
                return {control.rect.x + control.rect.w * across, control.rect.y + control.rect.h / 2};
            }
        }
        expect(false, std::format("control {} is there", id).c_str());
        return {};
    }
    void press(int id, float across = 0.5f) { click(middleOfControl(id, across)); }
    void pressRow(const std::string& name) {
        for (const EditorControl& control : editor.controls()) {
            if (control.id >= Editor::LIST_ROW && control.label == name) {
                press(control.id);
                return;
            }
        }
        expect(false, ("the list has " + name).c_str());
    }
    SDL_FPoint seenAt(const Vec3f& place) {
        const std::optional<SDL_FPoint> at = editor.camera().onScreen(place);
        expect(at.has_value(), "the place is in the picture");
        return at.value_or(SDL_FPoint{});
    }

private:
    Drawing& m_drawing;
    std::string m_pictures;  // how their files begin
    Uint64 m_now = SDL_NS_PER_SECOND;
};
