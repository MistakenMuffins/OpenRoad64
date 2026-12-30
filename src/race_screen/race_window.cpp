#include "race_window.hpp"

#include <algorithm>

#include "debug/log.hpp"
#include "menu/menu_style.hpp"

RaceWindow::RaceWindow(Renderer& renderer, LetterPictures& letters, const RacePictures& pictures, const Options& options, SDL_Window* existing)
    : m_renderer(renderer), m_letters(letters), m_pictures(pictures), m_window(existing), m_is_new(existing == nullptr) {
    if (m_is_new) {
        const SDL_Rect place = options.place.value_or(SDL_Rect{SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 1280, 720});
        m_window = SDL_CreateWindow(options.title.c_str(), place.w, place.h,
                                    SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_HIDDEN);
        if (m_window == nullptr) {
            LOG_ERROR("race", "no window: {}", SDL_GetError());
            return;
        }
        SDL_SetWindowMinimumSize(m_window, 320, 240);
        SDL_SetWindowPosition(m_window, place.x, place.y);
    } else if (options.place) {
        moveExisting(*options.place);
        SDL_SetWindowTitle(m_window, options.title.c_str());
    }
    m_id = m_renderer.addWindow(m_window, options.vsync);
    begin();
}

RaceWindow::~RaceWindow() {
    m_renderer.remove(m_id);
    if (m_is_new) {
        SDL_DestroyWindow(m_window);
    } else if (m_before) {
        SDL_SetWindowTitle(m_window, m_before->title.c_str());
        SDL_SetWindowSize(m_window, m_before->place.w, m_before->place.h);
        SDL_SetWindowPosition(m_window, m_before->place.x, m_before->place.y);
        if (m_before->is_maximized) {
            SDL_MaximizeWindow(m_window);
        }
        SDL_SetWindowFullscreen(m_window, m_before->is_fullscreen);
    }
}

void RaceWindow::moveExisting(const SDL_Rect& place) {
    const SDL_WindowFlags flags = SDL_GetWindowFlags(m_window);
    SDL_SetWindowFullscreen(m_window, false);
    SDL_RestoreWindow(m_window);
    SDL_SyncWindow(m_window);  // only then does it have its usual place again
    Before& before = m_before.emplace();
    before.title = SDL_GetWindowTitle(m_window);
    before.is_fullscreen = (flags & SDL_WINDOW_FULLSCREEN) != 0;
    before.is_maximized = (flags & SDL_WINDOW_MAXIMIZED) != 0;
    SDL_GetWindowPosition(m_window, &before.place.x, &before.place.y);
    SDL_GetWindowSize(m_window, &before.place.w, &before.place.h);
    SDL_SetWindowSize(m_window, place.w, place.h);
    SDL_SetWindowPosition(m_window, place.x, place.y);
}

OverlayPainter RaceWindow::begin(int width, int height) {
    if (width == 0) {
        SDL_GetWindowSizeInPixels(m_window, &width, &height);
    }
    const PictureArea area = pictureAreaIn(std::max(width, 1), std::max(height, 1), m_renderer.settings().aspect_ratio);
    const float scale = static_cast<float>(area.height) / SCREEN_HEIGHT;
    m_width = static_cast<float>(area.width) / scale;
    m_overlay.clear();
    m_overlay.rows = SCREEN_HEIGHT;
    return OverlayPainter(m_overlay, m_letters, m_pictures, scale);
}

SDL_FPoint RaceWindow::toLayout(float mouse_x, float mouse_y) const {
    int width = 0;
    int height = 0;
    SDL_GetWindowSize(m_window, &width, &height);
    const PictureArea area = pictureAreaIn(std::max(width, 1), std::max(height, 1), m_renderer.settings().aspect_ratio);
    const float scale = SCREEN_HEIGHT / static_cast<float>(area.height);
    return {(mouse_x - static_cast<float>(area.left)) * scale, (mouse_y - static_cast<float>(area.top)) * scale};
}

bool RaceWindow::setVsync(bool vsync) {
    m_renderer.setVsync(m_id, vsync);
    return true;
}
