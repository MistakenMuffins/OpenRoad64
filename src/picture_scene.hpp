#pragma once
#include <SDL3/SDL.h>

// The pictures the launcher's background is put together from. Any but the
// background may be missing, and is then left out. Their alpha is premultiplied.
struct ScenePictures {
    SDL_Texture* background = nullptr;
    SDL_Texture* rocks_1 = nullptr;
    SDL_Texture* rocks_2 = nullptr;
    SDL_Texture* pole = nullptr;
};

// Draws them as a road we ride down: the rocks stay on the horizon, the yellow
// dashes and the poles come towards us. Takes the same numbers as drawRoadScene().
void drawPictureScene(SDL_Renderer* renderer, const ScenePictures& pictures, float width, float scale, float seconds);
