#include "menu_style.hpp"

void fillRect(SDL_Renderer* renderer, const SDL_FRect& rect, SDL_FColor color, float scale) {
    const SDL_FRect pixels = {rect.x * scale, rect.y * scale, rect.w * scale, rect.h * scale};
    SDL_SetRenderDrawColorFloat(renderer, color.r, color.g, color.b, color.a);
    SDL_RenderFillRect(renderer, &pixels);
}

void drawMenuText(SDL_Renderer* renderer, const std::string& text, float x, float y, const TextStyle& style,
                  float scale) {
    TextStyle outline = style;
    outline.thickness += 7.0f;
    outline.color = OUTLINE;
    drawText(renderer, text, x, y, outline, scale);
    drawText(renderer, text, x, y, style, scale);
}

void drawHighlight(SDL_Renderer* renderer, const SDL_FRect& rect, float scale) {
    fillRect(renderer, rect, {RED.r, RED.g, RED.b, 0.24f}, scale);
    fillRect(renderer, {rect.x, rect.y, 8.0f, rect.h}, RED, scale);
}

SDL_FPoint mouseToLayout(SDL_Window* window, float mouse_x, float mouse_y) {
    int height = 0;
    SDL_GetWindowSize(window, nullptr, &height);
    const float scale = height > 0 ? SCREEN_HEIGHT / height : 0.0f;
    return {mouse_x * scale, mouse_y * scale};
}
