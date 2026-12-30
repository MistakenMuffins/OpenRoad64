#include "viewer.hpp"

#include <algorithm>

#include "core/lang.hpp"
#include "debug/log.hpp"
#include "debug/watchdog.hpp"

const Scene& ViewerShared::world(ShownArea area) {
    const auto [found, is_new] = worlds.try_emplace(area);
    if (is_new) {
        found->second.instances = worldInstances(drawing, area);
    }
    return found->second;
}

Viewer::Viewer(Drawing& drawing, const Settings& settings, const ViewerFolders& folders)
    : m_settings(settings), m_shared{drawing, AssetList(folders.sources, folders.names_file), ViewerText(drawing), {}, 0, 0}, m_last_ns(SDL_GetTicksNS()) {
    // The menu needs the whole window, whatever shape the player wants for the game.
    RenderSettings render = renderSettings(settings);
    render.aspect_ratio = FILLS_WINDOW;
    drawing.renderer->setSettings(render);
    openWindow(nullptr);
}

void Viewer::openWindow(const ViewerWindow* like) {
    auto window = std::make_unique<ViewerWindow>(m_shared, m_settings, like);
    if (window->isOpen()) {
        m_focused = SDL_GetWindowID(window->sdlWindow());
        m_windows.push_back(std::move(window));
    }
}

// The window that an event is for. Those of a gamepad name none.
ViewerWindow* Viewer::windowOf(const SDL_Event& event) {
    SDL_Window* const named = SDL_GetWindowFromEvent(&event);
    const SDL_WindowID wanted = named != nullptr ? SDL_GetWindowID(named) : m_focused;
    for (const std::unique_ptr<ViewerWindow>& window : m_windows) {
        if (SDL_GetWindowID(window->sdlWindow()) == wanted) {
            return window.get();
        }
    }
    return nullptr;
}

void Viewer::handleEvent(const SDL_Event& event) {
    switch (event.type) {
        case SDL_EVENT_QUIT: m_wants_quit = true; return;
        case SDL_EVENT_GAMEPAD_ADDED: SDL_OpenGamepad(event.gdevice.which); return;
        case SDL_EVENT_GAMEPAD_REMOVED: SDL_CloseGamepad(SDL_GetGamepadFromID(event.gdevice.which)); return;
        case SDL_EVENT_WINDOW_FOCUS_GAINED: m_focused = event.window.windowID; break;
        default: break;
    }
    if (ViewerWindow* const window = windowOf(event)) {
        window->handleEvent(event);
        lookAfterWindows();
    }
}

void Viewer::lookAfterWindows() {
    for (std::size_t i = 0; i < m_windows.size(); i++) {
        if (m_windows[i]->takeWindowWish()) {
            openWindow(m_windows[i].get());
        }
    }
    std::erase_if(m_windows, [](const auto& window) { return window->wantsClose(); });
    const auto is_focused = [this](const auto& window) { return SDL_GetWindowID(window->sdlWindow()) == m_focused; };
    if (!m_windows.empty() && std::ranges::none_of(m_windows, is_focused)) {
        m_focused = SDL_GetWindowID(m_windows.back()->sdlWindow());
    }
}

DrawResult Viewer::draw() {
    const Uint64 now = SDL_GetTicksNS();
    const double seconds = static_cast<double>(now - m_last_ns) / 1e9;
    m_last_ns = now;
    constexpr double SMOOTHING = 0.05;
    m_shared.frame_ms += (seconds * 1000 - m_shared.frame_ms) * SMOOTHING;
    m_shared.seconds += seconds;
    std::vector<Frame> frames;
    for (const std::unique_ptr<ViewerWindow>& window : m_windows) {
        window->update(static_cast<float>(std::min(seconds, 0.1)));  // after a pause nothing jumps
        frames.push_back(window->frame());
    }
    return m_shared.drawing.renderer->draw(frames);
}

ViewerEnd runViewer(Drawing& drawing, const Settings& settings, const ViewerFolders& folders) {
    // Closing the last window goes back to the launcher, whose own window is only hidden.
    SDL_SetHint(SDL_HINT_QUIT_ON_LAST_WINDOW_CLOSE, "0");
    ViewerEnd end = ViewerEnd::CLOSED;
    {
        Viewer viewer(drawing, settings, folders);
        LOG_INFO("viewer", "opened");
        if (!viewer.isOpen()) {
            end = ViewerEnd::NO_WINDOW;
        }
        while (viewer.isOpen()) {
            reportAlive();
            SDL_Event event;
            while (SDL_PollEvent(&event)) {
                viewer.handleEvent(event);
            }
            if (viewer.wantsQuit()) {
                end = ViewerEnd::QUIT;
                break;
            }
            const DrawResult result = viewer.draw();
            if (result == DrawResult::LOST) {
                end = ViewerEnd::LOST;
                break;
            }
            if (result == DrawResult::NOTHING_TO_SHOW) {
                SDL_Delay(16);
            } else if (!settings.vsync) {
                SDL_Delay(1);  // leaves the rest of the PC some room
            }
        }
    }
    LOG_INFO("viewer", "closed");
    SDL_ResetHint(SDL_HINT_QUIT_ON_LAST_WINDOW_CLOSE);
    SDL_ShowCursor();
    return end;
}
