// The camera of the World Editor: it flies, or goes around a point as in Blender.
#pragma once

#include <SDL3/SDL.h>

#include <optional>

#include "render/scene.hpp"

struct FlyPush {
    float right = 0, ahead = 0, up = 0;  // -1 to 1
    bool is_fast = false;
};

struct ViewRay {
    Vec3f from, direction;  // length 1
};

class EditorCamera {
public:
    static constexpr float VIEW_ANGLE = 50;  // from top to bottom, in degrees
    static constexpr float STEEPEST = 1.55f;

    // Where on the screen its picture is, in layout units.
    void setArea(const SDL_FRect& area) { m_area = area; }
    const SDL_FRect& area() const { return m_area; }

    Camera camera() const;
    Vec3f eye() const { return m_eye; }
    Vec3f ahead() const;
    float heading() const { return m_heading; }
    Vec3f focus() const;  // the point that it goes around
    float distance() const { return m_distance; }

    // For something small: it goes nearer to it.
    void useCloseUp() {
        m_near_limit = 0.05f;
        m_nearest = 0.4f;
    }
    // The heading in radians from x to y, the pitch above 0 up.
    void lookFrom(const Vec3f& focus, float distance, float heading, float pitch);
    void frame(const Vec3f& focus, float size);        // so near that a thing of this size, in metres, fills most of the picture
    void turnTo(float heading, float pitch);           // around the focus
    void setFocusDistance(float distance) { m_distance = distance; }  // nothing moves
    void orbit(float across, float up);                // these three in layout units of the mouse
    void pan(float across, float up);
    void look(float across, float up);                 // the eye stays
    void zoom(float steps);                            // above 0: nearer
    void fly(const FlyPush& push, float speed, float seconds);  // metres a second

    ViewRay rayThrough(SDL_FPoint point) const;
    std::optional<SDL_FPoint> onScreen(const Vec3f& place) const;  // nothing if it is behind
    float metresEachUnit(const Vec3f& place) const;                // how much a layout unit is there

private:
    void turn(float across, float up);

    SDL_FRect m_area = {0, 0, 1920, 1080};
    Vec3f m_eye;
    float m_heading = 0, m_pitch = -0.4f, m_distance = 40;
    float m_near_limit = 0.3f, m_nearest = 2;  // metres
};
