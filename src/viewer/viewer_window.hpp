// One window of the viewer: its two pages, the menu beside them, and what the user does with them.
#pragma once

#include <SDL3/SDL.h>

#include <memory>
#include <set>
#include <string>
#include <vector>

#include "menu/menu_input.hpp"
#include "model_page.hpp"
#include "world_page.hpp"

enum PageNumber : int { PAGE_MODELS, PAGE_WORLD, PAGE_COUNT };

class ViewerWindow {
public:
    // The first one, or another one that starts as `like` is.
    ViewerWindow(ViewerShared& shared, const Settings& settings, const ViewerWindow* like = nullptr);
    ~ViewerWindow();
    ViewerWindow(const ViewerWindow&) = delete;
    ViewerWindow& operator=(const ViewerWindow&) = delete;

    // False if the window couldn't be opened; the log says why.
    bool isOpen() const { return static_cast<bool>(m_id); }
    WindowId id() const { return m_id; }
    SDL_Window* sdlWindow() const { return m_window; }

    void handleEvent(const SDL_Event& event);
    void update(float seconds);
    // What it shows now, laid out for a picture of this size. Good until the next call.
    Frame frame(int width, int height);
    Frame frame();

    bool wantsClose() const { return m_wants_close; }
    bool takeWindowWish();  // whether another window was asked for since the last call

    // --- For the test ---
    PageNumber page() const { return m_page; }
    ModelPage& models() { return m_models; }
    WorldPage& world() { return m_world; }
    const std::string& message() const { return m_message; }
    const TextEntry* typing() const { return m_typing ? &*m_typing : nullptr; }
    int findRow(const std::string& label);
    static SDL_FRect tabRect(int tab);  // PAGE_COUNT is the cross that closes the window
    static SDL_FRect rowRect(int row);
    SDL_FRect pictureArea() const;

private:
    ViewerPage& current() { return m_page == PAGE_MODELS ? static_cast<ViewerPage&>(m_models) : m_world; }
    SDL_FPoint toPage(float mouse_x, float mouse_y) const;
    void openPage(int page);
    void moveRow(int direction);
    void changeRow(int direction);
    void goBack();
    void act(const MenuPress& press);
    void takeWishes();
    void toggleFullscreen();

    void pressKey(const SDL_Event& event);
    void typeKey(const SDL_KeyboardEvent& key);
    void pressButton(const SDL_Event& event);
    void moveAxis(const SDL_Event& event);
    void moveMouse(const SDL_MouseMotionEvent& motion);
    void pressMouse(const SDL_Event& event);
    void turnWheel(const SDL_MouseWheelEvent& wheel);
    CameraPush cameraPush() const;

    float helpHeight(const std::string& text, float width) const;
    void drawMenu(PageCanvas& canvas);

    ViewerShared& m_shared;
    SDL_Window* m_window = nullptr;
    WindowId m_id;
    ModelPage m_models;
    WorldPage m_world;
    PageNumber m_page = PAGE_MODELS;
    MenuInput m_input;
    InputDevice m_device = InputDevice::MOUSE;
    int m_row = 0;
    int m_pointed_tab = -1;
    std::string m_message;
    std::optional<TextEntry> m_typing;
    bool m_wants_close = false;
    bool m_wants_window = false;

    std::set<SDL_Scancode> m_held;                 // keys that steer the camera
    float m_axes[SDL_GAMEPAD_AXIS_COUNT] = {};     // from -1 to 1, 0 near the middle
    bool m_held_west = false;                      // the gamepad's button that moves instead of turning
    Uint8 m_drag_button = 0;                       // 0: not dragging
    SDL_FPoint m_mouse = {-1, -1};

    Overlay m_overlay;
    std::vector<View> m_views;
};
