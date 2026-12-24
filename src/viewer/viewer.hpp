// The viewer for developers: every model, texture and sprite with its name, which can be changed, and
// a flight through the world. Only in builds with OR64_DEV_TOOLS.
#pragma once

#include <SDL3/SDL.h>

#include <filesystem>
#include <memory>
#include <span>
#include <vector>

#include "viewer_window.hpp"

struct ViewerFolders {
    std::filesystem::path sources;     // the port's folder, whose list of names is changed
    std::filesystem::path names_file;  // for new names if the sources aren't there
};

class Viewer {
public:
    Viewer(Drawing& drawing, const Settings& settings, const ViewerFolders& folders);

    void handleEvent(const SDL_Event& event);
    DrawResult draw();  // all windows, and moves the cameras on

    bool isOpen() const { return !m_windows.empty(); }  // it closes with its last window
    bool wantsQuit() const { return m_wants_quit; }

    std::span<const std::unique_ptr<ViewerWindow>> windows() const { return m_windows; }  // for the test

private:
    void openWindow(const ViewerWindow* like);
    ViewerWindow* windowOf(const SDL_Event& event);
    void lookAfterWindows();

    const Settings& m_settings;
    ViewerShared m_shared;
    std::vector<std::unique_ptr<ViewerWindow>> m_windows;
    SDL_WindowID m_focused = 0;  // gets what the gamepad does
    Uint64 m_last_ns = 0;
    bool m_wants_quit = false;
};

enum class ViewerEnd {
    CLOSED,  // back to the launcher
    QUIT,
    NO_WINDOW,  // none could be opened
    LOST,  // the graphics card stopped working
};

// Shows it until the user leaves.
ViewerEnd runViewer(Drawing& drawing, const Settings& settings, const ViewerFolders& folders);
