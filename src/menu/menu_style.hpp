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

// The settings menu: dark plates, a red sign and flat buttons.
constexpr SDL_FColor PLATE = {0.078f, 0.035f, 0.027f, 0.97f};
constexpr SDL_FColor PLATE_DARK = {0.047f, 0.020f, 0.016f, 1.0f};   // the sections, and the hints at the bottom
constexpr SDL_FColor PLATE_LIGHT = {0.122f, 0.055f, 0.043f, 1.0f};  // where the help is
// The panel around a group of rows: its heading, and its rows by turns.
constexpr SDL_FColor PANEL_HEADING = {0.310f, 0.130f, 0.070f, 1.0f};
constexpr SDL_FColor ROW_DARK = {0.043f, 0.018f, 0.014f, 1.0f};
constexpr SDL_FColor ROW_LIGHT = {0.140f, 0.068f, 0.053f, 1.0f};
constexpr SDL_FColor ROW_IN_USE = {0.231f, 0.071f, 0.051f, 1.0f};
constexpr SDL_FColor BUTTON = {0.225f, 0.112f, 0.088f, 1.0f};
constexpr SDL_FColor BUTTON_POINTED = {0.353f, 0.137f, 0.102f, 1.0f};
constexpr SDL_FColor ON_CREAM = {0.10f, 0.045f, 0.035f, 1.0f};  // text on a cream button
constexpr SDL_FColor ORANGE = {0.941f, 0.627f, 0.235f, 1.0f};   // headings

constexpr float OUTLINE_WIDTH = 7.0f;  // around all letters, both sides together
