#include "race_window.hpp"

#include <algorithm>

#include "debug/log.hpp"
#include "menu_style.hpp"

RaceWindow::RaceWindow(Renderer& renderer, LetterPictures& letters, const std::string& title, const SDL_Rect& place, bool vsync)
    : m_renderer(renderer), m_letters(letters) {
    m_window = SDL_CreateWindow(title.c_str(), place.w, place.h,
                                SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_HIDDEN);
    if (m_window == nullptr) {
        LOG_ERROR("race", "no window: {}", SDL_GetError());
        return;
    }
    SDL_SetWindowMinimumSize(m_window, 320, 240);
    SDL_SetWindowPosition(m_window, place.x, place.y);
    m_id = m_renderer.addWindow(m_window, vsync);
    begin();
}

RaceWindow::~RaceWindow() {
    m_renderer.remove(m_id);
    SDL_DestroyWindow(m_window);
}

OverlayPainter RaceWindow::begin(int width, int height) {
    if (width == 0) {
        SDL_GetWindowSizeInPixels(m_window, &width, &height);
    }
    const PictureArea area = pictureAreaIn(std::max(width, 1), std::max(height, 1), m_renderer.settings().fill_window);
    const float scale = static_cast<float>(area.height) / SCREEN_HEIGHT;
    m_width = static_cast<float>(area.width) / scale;
    m_overlay.clear();
    m_overlay.rows = SCREEN_HEIGHT;
    return OverlayPainter(m_overlay, m_letters, scale);
}

SDL_FPoint RaceWindow::toLayout(float mouse_x, float mouse_y) const {
    int width = 0;
    int height = 0;
    SDL_GetWindowSize(m_window, &width, &height);
    const PictureArea area = pictureAreaIn(std::max(width, 1), std::max(height, 1), m_renderer.settings().fill_window);
    const float scale = SCREEN_HEIGHT / static_cast<float>(area.height);
    return {(mouse_x - static_cast<float>(area.left)) * scale, (mouse_y - static_cast<float>(area.top)) * scale};
}

bool RaceWindow::setVsync(bool vsync) {
    m_renderer.setVsync(m_id, vsync);
    return true;
}
