#pragma once
#include <SDL3/SDL.h>

#include <string>

#include "vector_font.hpp"

// The look shared by the launcher and the settings menu. Positions are in layout
// units: the screen is always 1080 high, whatever the window's size.
constexpr float SCREEN_HEIGHT = 1080.0f;

constexpr SDL_FColor CREAM = {0.96f, 0.91f, 0.82f, 1.0f};
constexpr SDL_FColor RED = {0.86f, 0.16f, 0.10f, 1.0f};
constexpr SDL_FColor DIM = {0.66f, 0.60f, 0.55f, 1.0f};
constexpr SDL_FColor UNUSABLE = {0.40f, 0.36f, 0.33f, 1.0f};
constexpr SDL_FColor OUTLINE = {0.06f, 0.025f, 0.02f, 1.0f};

void fillRect(SDL_Renderer* renderer, const SDL_FRect& rect, SDL_FColor color, float scale);

// Text with a dark outline, so it reads over any background.
void drawMenuText(SDL_Renderer* renderer, const std::string& text, float x, float y, const TextStyle& style,
                  float scale);

// The highlight behind the selected row.
void drawHighlight(SDL_Renderer* renderer, const SDL_FRect& rect, float scale);

// Mouse positions come in window coordinates, not pixels.
SDL_FPoint mouseToLayout(SDL_Window* window, float mouse_x, float mouse_y);
