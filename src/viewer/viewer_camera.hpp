// The viewer's two ways to look at things: around a model, and flying through the world. Angles are
// in radians; a heading is counterclockwise from the x axis, as in Track.
#pragma once

#include <optional>

#include "assets/model.hpp"
#include "assets/track.hpp"
#include "assets/world_map.hpp"
#include "render/scene.hpp"

// What held keys and sticks ask for, each from -1 to 1.
struct CameraPush {
    float across = 0;  // to the right
    float ahead = 0;
    float up = 0;
    float turn = 0, tilt = 0;  // looks to the left, and up; only for flying
    bool is_fast = false;
};

// Turns around the middle of a model. By itself, until somebody turns it.
struct OrbitCamera {
    float heading = 0;
    float tilt = 0;
    float zoom = 1;                  // 1 shows all of the model, 2 is twice as near
    float across = 0, up = 0;        // how far it was moved, in sizes of the model
    bool turns_by_itself = true;

    OrbitCamera();
    void turnBy(float heading_change, float tilt_change);
    void moveBy(float across_change, float up_change);  // the model, in heights of the view
    void zoomBy(float steps);
    // Across and ahead turn the model that way, or move it. Up goes nearer.
    void update(float seconds, const CameraPush& push, bool moves);
    Camera look(const Model& model) const;
};

// The length of the box around a model from corner to corner.
float modelSize(const Model& model);

struct FlyCamera {
    static constexpr float SPEEDS[] = {5, 10, 25, 50, 100, 250, 500, 1000};  // in metres a second
    static constexpr int SPEED_COUNT = 8;
    static constexpr float FAST = 4;  // times the speed, while asked for

    Vec3d eye;
    float heading = 0;
    float tilt = 0;
    int speed = 3;  // in SPEEDS

    void turnBy(float heading_change, float tilt_change);
    void changeSpeed(int direction);
    void update(float seconds, const CameraPush& push);
    void goTo(const WorldMap& world, const TrackPlace& place);  // behind it, looking the same way as its riders
    Camera look() const;
};

// How high the ground that is drawn is at a place, the highest if there is more. Nothing if there is none.
std::optional<float> groundHeight(const WorldMap& world, float x, float y);
