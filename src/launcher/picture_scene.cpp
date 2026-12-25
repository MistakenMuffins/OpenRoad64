#include "picture_scene.hpp"

#include <algorithm>
#include <cmath>

namespace {

constexpr float SCREEN_HEIGHT = 1080.0f;

// Everything below is in the pixels of the 3840x2160 Photoshop file.
constexpr float ART_WIDTH = 3840.0f;
constexpr float ART_HEIGHT = 2160.0f;

// Where the painted road's edges would meet, a little above the painted horizon.
constexpr SDL_FPoint VANISHING_POINT = {2515.0f, 1141.0f};
constexpr float ROAD_TOP = 1187.0f;

// Depth is distance ahead: 1 at the bottom of the picture, and things at twice
// the depth are half as big and half as far from the vanishing point.
constexpr float FAR_DEPTH = (ART_HEIGHT - VANISHING_POINT.y) / (ROAD_TOP - VANISHING_POINT.y);
constexpr float SPEED = 9.0f;  // depth per second

constexpr float DASH_SPACING = 2.4f;
constexpr float DASH_LENGTH = 1.3f;
constexpr float DASH_MIDDLE = 2239.0f;  // at depth 1
constexpr float DASH_HALF_WIDTH = 34.0f;
constexpr SDL_FColor DASH_NEAR = {0.933f, 0.647f, 0.161f, 0.9f};
constexpr float DASH_FAR_ALPHA = 0.2f;

// Where the pole stands in the Photoshop file, and the depth of its foot there.
constexpr SDL_FPoint POLE_PLACE = {2717.0f, 1027.0f};
constexpr float POLE_DEPTH = 3.06f;
constexpr float POLE_SPACING = 7.0f;
constexpr float POLE_GONE_DEPTH = 0.4f;  // past the right edge by then
constexpr float POLE_SOLID_DEPTH = 14.0f;  // fades in between here and FAR_DEPTH

struct Rock {
    SDL_Texture* ScenePictures::*picture;
    SDL_FPoint place;
    SDL_FlipMode flip;  // shadows point away from the sun
};
constexpr Rock ROCKS[] = {
    {&ScenePictures::rocks_1, {2700.0f, 1058.0f}, SDL_FLIP_NONE},
    {&ScenePictures::rocks_1, {1665.0f, 1058.0f}, SDL_FLIP_HORIZONTAL},
    {&ScenePictures::rocks_1, {928.0f, 1058.0f}, SDL_FLIP_HORIZONTAL},
    {&ScenePictures::rocks_2, {3070.0f, 1095.0f}, SDL_FLIP_NONE},
    {&ScenePictures::rocks_2, {1508.0f, 1095.0f}, SDL_FLIP_HORIZONTAL},
};

// Turns the Photoshop file's pixels into the screen's.
struct ArtView {
    SDL_Renderer* renderer;
    float scale;
    SDL_FPoint origin;

    SDL_FPoint toScreen(SDL_FPoint point) const { return {origin.x + point.x * scale, origin.y + point.y * scale}; }

    void picture(SDL_Texture* texture, SDL_FPoint place, float width, float height, SDL_FlipMode flip) const {
        const SDL_FPoint corner = toScreen(place);
        const SDL_FRect rect = {corner.x, corner.y, width * scale, height * scale};
        SDL_RenderTextureRotated(renderer, texture, nullptr, &rect, 0.0, nullptr, flip);
    }
};

// Moves a point seen at `from_depth` to where it is seen at `to_depth`.
SDL_FPoint atDepth(SDL_FPoint point, float from_depth, float to_depth) {
    const float size = from_depth / to_depth;
    return {VANISHING_POINT.x + (point.x - VANISHING_POINT.x) * size,
            VANISHING_POINT.y + (point.y - VANISHING_POINT.y) * size};
}

void drawDash(const ArtView& view, float near_depth, float far_depth) {
    const auto corner = [&](float side, float depth) {
        const SDL_FPoint point = atDepth({DASH_MIDDLE + side * DASH_HALF_WIDTH, ART_HEIGHT}, 1.0f, depth);
        SDL_FColor color = DASH_NEAR;
        const float nearness = (point.y - ROAD_TOP) / (ART_HEIGHT - ROAD_TOP);
        color.a = DASH_FAR_ALPHA + (DASH_NEAR.a - DASH_FAR_ALPHA) * nearness;
        return SDL_Vertex{view.toScreen(point), color, {}};
    };
    const SDL_Vertex vertices[4] = {corner(-1.0f, near_depth), corner(1.0f, near_depth), corner(1.0f, far_depth),
                                    corner(-1.0f, far_depth)};
    const int indices[6] = {0, 1, 2, 0, 2, 3};
    SDL_RenderGeometry(view.renderer, nullptr, vertices, 4, indices, 6);
}

void drawDashes(const ArtView& view, float travelled) {
    for (float depth = 1.0f - std::fmod(travelled, DASH_SPACING); depth < FAR_DEPTH; depth += DASH_SPACING) {
        const float near_depth = std::max(depth, 1.0f);
        const float far_depth = std::min(depth + DASH_LENGTH, FAR_DEPTH);
        if (far_depth > near_depth) {
            drawDash(view, near_depth, far_depth);
        }
    }
}

// Far ones first, so near ones cover them.
void drawPoles(const ArtView& view, SDL_Texture* pole, float travelled) {
    const float nearest = POLE_GONE_DEPTH + POLE_SPACING - std::fmod(travelled, POLE_SPACING);
    const int count = static_cast<int>(std::ceil((FAR_DEPTH - nearest) / POLE_SPACING));
    for (int i = count - 1; i >= 0; i--) {
        const float depth = nearest + i * POLE_SPACING;
        const float size = POLE_DEPTH / depth;
        const float solid = std::clamp((FAR_DEPTH - depth) / (FAR_DEPTH - POLE_SOLID_DEPTH), 0.0f, 1.0f);
        SDL_SetTextureColorModFloat(pole, solid, solid, solid);  // premultiplied, so colour fades with alpha
        SDL_SetTextureAlphaModFloat(pole, solid);
        view.picture(pole, atDepth(POLE_PLACE, POLE_DEPTH, depth), pole->w * size, pole->h * size, SDL_FLIP_NONE);
    }
}

}  // namespace

void drawPictureScene(SDL_Renderer* renderer, const ScenePictures& pictures, float width, float scale, float seconds) {
    // Fill the screen without stretching: the middle stays, the edges are cropped.
    const float fill = std::max(width / ART_WIDTH, SCREEN_HEIGHT / ART_HEIGHT) * scale;
    const SDL_FPoint origin = {(width * scale - ART_WIDTH * fill) / 2.0f,
                               (SCREEN_HEIGHT * scale - ART_HEIGHT * fill) / 2.0f};
    const ArtView view = {renderer, fill, origin};
    const float travelled = seconds * SPEED;

    view.picture(pictures.background, {0.0f, 0.0f}, ART_WIDTH, ART_HEIGHT, SDL_FLIP_NONE);
    drawDashes(view, travelled);
    for (const Rock& rock : ROCKS) {
        SDL_Texture* const picture = pictures.*rock.picture;
        if (picture != nullptr) {
            view.picture(picture, rock.place, float(picture->w), float(picture->h), rock.flip);
        }
    }
    if (pictures.pole != nullptr) {
        drawPoles(view, pictures.pole, travelled);
    }
}
