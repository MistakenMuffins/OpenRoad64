#include "road_scene.hpp"

#include <cmath>
#include <initializer_list>

namespace {

constexpr float SCREEN_HEIGHT = 1080.0f;
constexpr float HORIZON = 600.0f;
constexpr float VANISHING_POINT = 0.70f;  // across the screen, right of the menu

// The road is laid out in 3D: `side` is across (1 = half the road), `depth` is
// distance ahead. At depth 1 things are at full size, at the bottom of the screen.
constexpr float ROAD_HALF_WIDTH = 760.0f;
constexpr float CAMERA_HEIGHT = SCREEN_HEIGHT - HORIZON;
constexpr float CAMERA_SIDE = 0.35f;  // we ride right of the centre line
constexpr float FAR_DEPTH = 60.0f;
constexpr float SPEED = 9.0f;  // depth per second

constexpr float DASH_SPACING = 3.0f;
constexpr float DASH_LENGTH = 1.3f;
constexpr float POLE_SPACING = 9.0f;
constexpr float POLE_SIDE = 2.1f;
constexpr float POLE_HEIGHT = 1500.0f;

constexpr SDL_FColor SKY_TOP = {0.055f, 0.045f, 0.075f, 1.0f};
constexpr SDL_FColor SKY_MIDDLE = {0.40f, 0.11f, 0.08f, 1.0f};
constexpr SDL_FColor SKY_LOW = {0.96f, 0.47f, 0.13f, 1.0f};
constexpr SDL_FColor SUN = {1.0f, 0.80f, 0.42f, 1.0f};
constexpr SDL_FColor FAR_HILLS = {0.42f, 0.14f, 0.10f, 1.0f};
constexpr SDL_FColor NEAR_HILLS = {0.20f, 0.075f, 0.07f, 1.0f};
constexpr SDL_FColor GROUND_FAR = {0.30f, 0.12f, 0.075f, 1.0f};
constexpr SDL_FColor GROUND_NEAR = {0.075f, 0.045f, 0.045f, 1.0f};
constexpr SDL_FColor ROAD_FAR = {0.25f, 0.15f, 0.14f, 1.0f};
constexpr SDL_FColor ROAD_NEAR = {0.095f, 0.09f, 0.10f, 1.0f};
constexpr SDL_FColor PAINT_WHITE = {0.80f, 0.74f, 0.66f, 1.0f};
constexpr SDL_FColor PAINT_YELLOW = {0.95f, 0.66f, 0.16f, 1.0f};
constexpr SDL_FColor POLE = {0.07f, 0.04f, 0.045f, 1.0f};

struct Painter {
    SDL_Renderer* renderer;
    float width;
    float scale;

    // Corners go round the shape; colours are for the first two and last two.
    void quad(SDL_FPoint a, SDL_FPoint b, SDL_FPoint c, SDL_FPoint d, SDL_FColor first, SDL_FColor last) const {
        const SDL_Vertex vertices[4] = {
            {{a.x * scale, a.y * scale}, first, {}},
            {{b.x * scale, b.y * scale}, first, {}},
            {{c.x * scale, c.y * scale}, last, {}},
            {{d.x * scale, d.y * scale}, last, {}},
        };
        const int indices[6] = {0, 1, 2, 0, 2, 3};
        SDL_RenderGeometry(renderer, nullptr, vertices, 4, indices, 6);
    }

    void band(float top, float bottom, SDL_FColor top_color, SDL_FColor bottom_color) const {
        quad({0, top}, {width, top}, {width, bottom}, {0, bottom}, top_color, bottom_color);
    }

    SDL_FPoint onGround(float side, float depth) const {
        return {width * VANISHING_POINT + (side - CAMERA_SIDE) * ROAD_HALF_WIDTH / depth,
                HORIZON + CAMERA_HEIGHT / depth};
    }

    // A flat strip lying on the ground, between two sides and two depths.
    void strip(float left, float right, float near_depth, float far_depth, SDL_FColor near_color,
               SDL_FColor far_color) const {
        quad(onGround(left, near_depth), onGround(right, near_depth), onGround(right, far_depth),
             onGround(left, far_depth), near_color, far_color);
    }
};

SDL_FColor mixColor(SDL_FColor from, SDL_FColor to, float amount) {
    return {from.r + (to.r - from.r) * amount, from.g + (to.g - from.g) * amount,
            from.b + (to.b - from.b) * amount, from.a + (to.a - from.a) * amount};
}

void drawDisc(const Painter& painter, SDL_FPoint center, float radius, SDL_FColor middle, SDL_FColor edge) {
    constexpr int SIDES = 72;
    SDL_Vertex vertices[SIDES + 1];
    int indices[SIDES * 3];
    vertices[0] = {{center.x * painter.scale, center.y * painter.scale}, middle, {}};
    for (int i = 0; i < SIDES; i++) {
        const float angle = i * 2.0f * SDL_PI_F / SIDES;
        vertices[i + 1] = {{(center.x + std::cos(angle) * radius) * painter.scale,
                            (center.y + std::sin(angle) * radius) * painter.scale}, edge, {}};
        indices[i * 3] = 0;
        indices[i * 3 + 1] = i + 1;
        indices[i * 3 + 2] = (i + 1) % SIDES + 1;
    }
    SDL_RenderGeometry(painter.renderer, nullptr, vertices, SIDES + 1, indices, SIDES * 3);
}

void drawSky(const Painter& painter) {
    painter.band(0.0f, HORIZON * 0.62f, SKY_TOP, SKY_MIDDLE);
    painter.band(HORIZON * 0.62f, HORIZON, SKY_MIDDLE, SKY_LOW);
    const SDL_FPoint sun = {painter.width * VANISHING_POINT + 70.0f, HORIZON - 40.0f};
    drawDisc(painter, sun, 480.0f, {SUN.r, SUN.g, SUN.b, 0.45f}, {SKY_LOW.r, SKY_LOW.g, SKY_LOW.b, 0.0f});
    drawDisc(painter, sun, 92.0f, SUN, SUN);
}

// Flat-topped desert hills. Each is {middle across the screen, half width, height}.
void drawHills(const Painter& painter) {
    struct Hill {
        float middle;
        float half_width;
        float height;
        SDL_FColor color;
    };
    constexpr Hill HILLS[] = {
        {0.52f, 210.0f, 92.0f, FAR_HILLS}, {0.93f, 260.0f, 120.0f, FAR_HILLS}, {0.20f, 330.0f, 105.0f, FAR_HILLS},
        {0.40f, 190.0f, 66.0f, NEAR_HILLS}, {1.02f, 240.0f, 84.0f, NEAR_HILLS}, {0.04f, 300.0f, 78.0f, NEAR_HILLS},
    };
    for (const Hill& hill : HILLS) {
        const float middle = hill.middle * painter.width;
        const float top = HORIZON - hill.height;
        const float shoulder = HORIZON - hill.height * 0.45f;
        // Steep cliffs on top of a wide slope.
        painter.quad({middle - hill.half_width * 0.52f, top}, {middle + hill.half_width * 0.44f, top + 5.0f},
                     {middle + hill.half_width * 0.58f, shoulder}, {middle - hill.half_width * 0.62f, shoulder},
                     hill.color, hill.color);
        painter.quad({middle - hill.half_width * 0.62f, shoulder}, {middle + hill.half_width * 0.58f, shoulder},
                     {middle + hill.half_width * 1.25f, HORIZON}, {middle - hill.half_width * 1.25f, HORIZON},
                     hill.color, hill.color);
    }
}

void drawRoad(const Painter& painter, float travelled) {
    painter.band(HORIZON, SCREEN_HEIGHT, GROUND_FAR, GROUND_NEAR);
    painter.strip(-1.12f, 1.12f, 1.0f, FAR_DEPTH, ROAD_NEAR, ROAD_FAR);
    for (const float side : {-1.0f, 1.0f}) {
        painter.strip(side - 0.02f, side + 0.02f, 1.0f, FAR_DEPTH, PAINT_WHITE, ROAD_FAR);
    }
    for (float depth = 1.0f - std::fmod(travelled, DASH_SPACING); depth < FAR_DEPTH; depth += DASH_SPACING) {
        const float near_depth = std::fmax(depth, 1.0f);
        const float far_depth = depth + DASH_LENGTH;
        if (far_depth > near_depth) {
            const SDL_FColor color = mixColor(PAINT_YELLOW, ROAD_FAR, std::fmin(depth / FAR_DEPTH, 1.0f));
            painter.strip(-0.025f, 0.025f, near_depth, far_depth, color, color);
        }
    }
}

// Telephone poles down the right side, far ones first so near ones cover them.
void drawPoles(const Painter& painter, float travelled) {
    constexpr int POLE_COUNT = 7;
    const float nearest = POLE_SPACING - std::fmod(travelled, POLE_SPACING) + 0.6f;
    for (int i = POLE_COUNT - 1; i >= 0; i--) {
        const float depth = nearest + i * POLE_SPACING;
        const SDL_FPoint foot = painter.onGround(POLE_SIDE, depth);
        const float height = POLE_HEIGHT / depth;
        const float half = 13.0f / depth;
        const float arm = 190.0f / depth;
        const SDL_FColor color = mixColor(POLE, NEAR_HILLS, std::fmin(depth / FAR_DEPTH, 1.0f));
        const float top = foot.y - height;
        painter.quad({foot.x - half, top}, {foot.x + half, top}, {foot.x + half, foot.y}, {foot.x - half, foot.y},
                     color, color);
        const float arm_top = top + height * 0.08f;
        painter.quad({foot.x - arm, arm_top}, {foot.x + arm, arm_top}, {foot.x + arm, arm_top + half * 2.0f},
                     {foot.x - arm, arm_top + half * 2.0f}, color, color);
    }
}

// Darkens the left side, so the menu reads clearly over any part of the scene.
void drawMenuShade(const Painter& painter) {
    constexpr SDL_FColor DARK = {0.03f, 0.02f, 0.03f, 0.88f};
    constexpr SDL_FColor CLEAR = {0.03f, 0.02f, 0.03f, 0.0f};
    constexpr float SOLID_UNTIL = 420.0f;
    constexpr float CLEAR_FROM = 1080.0f;
    painter.quad({0, 0}, {0, SCREEN_HEIGHT}, {SOLID_UNTIL, SCREEN_HEIGHT}, {SOLID_UNTIL, 0}, DARK, DARK);
    painter.quad({SOLID_UNTIL, 0}, {SOLID_UNTIL, SCREEN_HEIGHT}, {CLEAR_FROM, SCREEN_HEIGHT}, {CLEAR_FROM, 0}, DARK,
                 CLEAR);
}

}  // namespace

void drawRoadScene(SDL_Renderer* renderer, float width, float scale, float seconds) {
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    const Painter painter = {renderer, width, scale};
    const float travelled = seconds * SPEED;
    drawSky(painter);
    drawHills(painter);
    drawRoad(painter, travelled);
    drawPoles(painter, travelled);
    drawMenuShade(painter);
}
