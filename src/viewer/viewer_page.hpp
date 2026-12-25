// What the viewer's pages have in common.
#pragma once

#include <SDL3/SDL.h>

#include <map>
#include <optional>
#include <string>
#include <vector>

#include "asset_list.hpp"
#include "program/drawing.hpp"
#include "viewer_camera.hpp"
#include "viewer_ui.hpp"

// What the user used last. The help at the bottom is for that.
enum class InputDevice { MOUSE, KEYBOARD, GAMEPAD };

// What all windows share.
struct ViewerShared {
    Drawing& drawing;
    AssetList names;
    ViewerText text;
    std::map<ShownArea, Scene> worlds;  // what stands in an area; made when it is first shown
    double seconds = 0;                 // since the viewer was opened, for animated textures
    double frame_ms = 0;                // from picture to picture, on average

    const Scene& world(ShownArea area);
};

// Where a page is drawn.
struct PageCanvas {
    Overlay& overlay;
    std::vector<View>& views;
    SDL_FPoint size;  // of the whole page
    SDL_FRect area;   // right of the menu
    InputDevice device = InputDevice::MOUSE;
    float help_height = 0;  // the help covers this much of the area's bottom
};

// The part of the page as a View wants it.
void placeView(View& view, const SDL_FRect& rect, SDL_FPoint page_size);

class ViewerPage {
public:
    explicit ViewerPage(ViewerShared& shared) : m_shared(shared) {}
    virtual ~ViewerPage() = default;

    virtual std::vector<ViewerRow> rows() = 0;
    virtual std::string help(InputDevice device) const = 0;
    // Draws the picture, and the menu's part below `rows_end`.
    virtual void draw(PageCanvas& canvas, float rows_end) = 0;
    virtual void update(float seconds, const CameraPush& push, bool moves) = 0;

    // Shortcuts. These return whether the page used it.
    virtual bool pressKey(const SDL_KeyboardEvent& key) = 0;
    virtual bool pressButton(SDL_GamepadButton button) = 0;
    // The left stick flies instead of moving through the menu.
    virtual bool usesLeftStick() const { return false; }

    virtual void click(SDL_FPoint mouse, const SDL_FRect& area) = 0;  // in the picture
    virtual void drag(float across, float down, bool moves) = 0;      // in heights of the page
    virtual void wheel(float steps) = 0;                              // over the picture
    // In the menu, below the rows.
    virtual void pointInMenu(SDL_FPoint, float /*rows_end*/, float /*page_height*/) {}
    virtual void clickInMenu() {}
    virtual void wheelInMenu(int /*steps*/) {}

    // Asked for by the page; the window takes them.
    std::optional<TextEntry> typing;
    std::string message;
    bool wants_window = false;  // another one, like this
    bool wants_close = false;

protected:
    ViewerShared& m_shared;
};
