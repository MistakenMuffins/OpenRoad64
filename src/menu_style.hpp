#pragma once
#include <SDL3/SDL.h>

// The look shared by the launcher and the settings menu. Positions are in layout
// units: the screen is always 1080 high, whatever the window's size.
constexpr float SCREEN_HEIGHT = 1080.0f;

constexpr SDL_FColor CREAM = {0.96f, 0.91f, 0.82f, 1.0f};
constexpr SDL_FColor RED = {0.86f, 0.16f, 0.10f, 1.0f};
constexpr SDL_FColor DIM = {0.66f, 0.60f, 0.55f, 1.0f};
constexpr SDL_FColor UNUSABLE = {0.40f, 0.36f, 0.33f, 1.0f};
constexpr SDL_FColor OUTLINE = {0.06f, 0.025f, 0.02f, 1.0f};
constexpr float OUTLINE_WIDTH = 7.0f;  // around all letters, both sides together
