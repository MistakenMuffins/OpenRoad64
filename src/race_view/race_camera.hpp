// The camera that follows a rider. From the decomp's src/gfx/camera.c.
//
// It moves with the race, once for each step, and gives the same places bit for bit when a step is as
// long as one of the original's frames. RaceView mixes the last two for a picture between them.
#pragma once

#include <array>

#include "game/core/quat.hpp"
#include "game/core/vec.hpp"
#include "game/original_bugs.hpp"
#include "game/physics/ground.hpp"
#include "rider_sight.hpp"

enum class CameraMode : std::uint8_t {
    FOLLOW,         // the normal one: looks where the bike is going
    AUTO,           // for watching: looks at the nearest other rider if there is one, else as FOLLOW
    NEAREST,        // looks at him in any case
    POINT,          // at the middle of all riders, after the finish
    ORBIT,          // goes round the bike, when the race is over
    ORBIT_SLOW,     // the same, one of the three for a fall
    BIKE_TO_RIDER,  // looks from the bike at the rider who fell off
    RIDER_TO_BIKE,  // and the other way round
    ORBIT_FAST,     // goes round another rider, for one who is out of the race
};

// How far away it is: one of the original's set-ups.
struct CameraDistance {
    float ahead = 5.8f;  // it looks at a point that far in front of the bike
    float back = 6.2f;
};
constexpr CameraDistance DISTANCE_ONE_VIEW = {5.8f, 6.2f};
constexpr CameraDistance DISTANCE_SPLIT_SCREEN = {4, 5.5f};
constexpr CameraDistance DISTANCE_CLOSE = {4.4f, 4.4f};  // the menus and the loading screen

// What a camera keeps from step to step.
struct RaceCamera {
    static constexpr float NORMAL_PITCH = 0.3f;

    CameraMode mode = CameraMode::FOLLOW;
    CameraDistance distance_normal;
    CameraDistance distance;
    // From the bike to the eye, and the direction looked in: as rotations, which follow slowly.
    Quat eye_rotation = {0, 0.616f, 0.16f, 0.595f};
    Quat look_rotation;
    Vec3f eye_direction = {-0.65f, 0, 0.65f};
    Vec3f look_direction = {1, 0, 0};
    // Keeping the eye above the ground.
    float raise = 0;
    float back_scale = 1;
    float reach = 0;  // further away than the distances say: RiderSight::camera_reach, but not all at once
    // Chosen by the player.
    float pitch = NORMAL_PITCH;  // of the eye above the bike, in radians
    float pitch_change = 0;      // of the direction looked in
    float zoom = 1;              // times the distances
};

struct CameraPlace {
    Vec3f eye;
    Vec3f target;
    Vec3f up = {0, 0, 1};
    Vec3f middle = {};  // of the bike or rider that it shows
};

// What a camera has to know for one step.
struct CameraSight {
    const RiderSight& rider;    // whose camera it is
    const RiderSight& watched;  // the same one, but for ORBIT_FAST
    // The nearest other rider, for NEAREST and AUTO, and how far ahead or behind he is.
    Vec3f nearest;
    float nearest_gap = 1e6f;
    Vec3f middle_of_riders;  // for POINT
    float seconds = 0;       // since the start, for the ones that go round
    float frames = 1;        // how many of the original's frames, 1/30 of a second each, the step is long
};

// Turns the camera a little towards where its mode wants it.
void RR_cameraUpdateDirs(RaceCamera& camera, const CameraSight& sight);
// Then: where it is. Finds the ground below it.
CameraPlace RR_cameraUpdate(RaceCamera& camera, const CameraSight& sight, const Ground& ground, const OriginalBugs& bugs);

// Behind a rider who was put back on the road, heading along it.
void putCameraBehind(RaceCamera& camera, const RiderSight& rider, float heading);
// High above him, as the countdown begins; from there it comes down behind him.
void putCameraAtStart(RaceCamera& camera, const RiderSight& rider);

// The player's buttons: one press each.
void tiltCamera(RaceCamera& camera, int direction);  // 1 up, -1 down
void zoomCamera(RaceCamera& camera, int direction);  // 1 farther away, -1 closer
void RR_cameraResetZoom(RaceCamera& camera, const OriginalBugs& bugs);
