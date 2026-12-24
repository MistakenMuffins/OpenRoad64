#pragma once
#include <SDL3/SDL.h>

// The launcher's moving background: riding a desert road at sundown.
// `width` is the screen's width in layout units (the height is always 1080);
// `scale` turns layout units into pixels; `seconds` is how long we've been riding.
void drawRoadScene(SDL_Renderer* renderer, float width, float scale, float seconds);
