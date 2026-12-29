#include "race_camera.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

#include "game/core/angles.hpp"
#include "game/core/numbers.hpp"

namespace {

constexpr Vec3f STRAIGHT_UP = {0, 0, 1};
constexpr Vec3f AHEAD = {1, 0, 0};
constexpr float METRES_TO_GROUND = 4;
constexpr float NO_GROUND = std::numeric_limits<float>::max();

// How the camera turns with the bike.
constexpr float YAW_PER_LEAN = 0.2f;
constexpr float PITCH_PER_SLOPE = 0.15f;
constexpr float FOLLOW_RATE = 0.1f;
constexpr float FOLLOW_RATE_AUTO = 0.025f;

constexpr float MOST_BACK = 9;
constexpr float RAISE_RATE = 0.25f;
constexpr float RAISE_GAP = 0.25f;     // above the ground
constexpr float DEEP = 8;              // further than this below the ground, it comes closer instead
constexpr float LEAST_BACK_SCALE = 0.5f;
constexpr float PULL_IN_STEP = 0.01f;  // each of the original's frames
constexpr float LET_OUT_STEP = 0.01f;

// How much of the way it goes in this step, when it goes `rate` of it in one of the original's frames.
float rateFor(float rate, float frames) { return frames == 1 ? rate : 1 - std::pow(1 - rate, frames); }

struct CameraAngles {
    Vec3f look, eye;
};

// Most modes only choose the heading. The pitches follow the slope of the ground a little.
CameraAngles anglesFor(const RaceCamera& camera, const RiderSight& rider, float heading) {
    CameraAngles angles;
    angles.look.y = RR_angleWrap(rider.terrain_pitch * PITCH_PER_SLOPE + camera.pitch_change);
    angles.eye.y = -RR_angleWrap(rider.terrain_pitch * PITCH_PER_SLOPE + camera.pitch);
    angles.look.z = RR_angleWrap(heading);
    angles.eye.z = RR_angleWrap(angles.look.z + PI);
    return angles;
}

float headingTo(const Vec3f& from, const Vec3f& to) { return RR_atan2Fast(to.y - from.y, to.x - from.x); }

float RR_cameraModeFollow(const RiderSight& rider) {
    if (rider.speed > 5 && !rider.follows_nose) {
        return RR_atan2Fast(rider.velocity.y, rider.velocity.x) - rider.bike_euler.x * YAW_PER_LEAN;
    }
    return rider.bike_euler.z - rider.bike_euler.x * YAW_PER_LEAN;
}

// How the modes that go round swing nearer and farther.
struct Orbit {
    float turn_speed;
    float ahead_pace, back_pace, swing, middle;
};
constexpr Orbit ORBIT = {0.3f, 0.05f, 0.08f, 0.5f, 1};
constexpr Orbit ORBIT_SLOW = {0.25f, 0.045f, 0.0685f, 0.45f, 1.25f};
constexpr Orbit ORBIT_FAST = {0.55f, 0.045f, 0.0685f, 0.45f, 1.25f};

float goRound(RaceCamera& camera, const Orbit& orbit, float seconds) {
    camera.distance.ahead = camera.distance_normal.ahead * (consoleSin(seconds * orbit.ahead_pace) * orbit.swing + orbit.middle);
    camera.distance.ahead += 4;
    camera.distance.back = camera.distance_normal.back * (consoleCos(seconds * orbit.back_pace) * orbit.swing + orbit.middle);
    camera.distance.back += 4;
    return seconds * orbit.turn_speed;
}

CameraAngles levelAnglesFor(const RaceCamera& camera, float heading) {
    CameraAngles angles;
    angles.look.z = RR_angleWrap(heading);
    angles.eye.y = -RR_angleWrap(camera.pitch);
    angles.eye.z = RR_angleWrap(angles.look.z + PI);
    return angles;
}

CameraAngles wantedAngles(RaceCamera& camera, const CameraSight& sight) {
    const RiderSight& rider = sight.rider;
    const Vec3f& bike_place = rider.rear.place;
    float heading = 0;
    switch (camera.mode) {
        case CameraMode::FOLLOW: heading = RR_cameraModeFollow(rider); break;
        case CameraMode::AUTO:
            heading = std::fabs(sight.nearest_gap) < 60 ? headingTo(bike_place, sight.nearest) : RR_cameraModeFollow(rider);
            break;
        case CameraMode::NEAREST: heading = headingTo(bike_place, sight.nearest); break;
        case CameraMode::POINT: heading = headingTo(bike_place, sight.middle_of_riders); break;
        case CameraMode::ORBIT: heading = goRound(camera, ORBIT, sight.seconds); break;
        case CameraMode::ORBIT_SLOW: return levelAnglesFor(camera, goRound(camera, ORBIT_SLOW, sight.seconds));
        case CameraMode::ORBIT_FAST: return levelAnglesFor(camera, goRound(camera, ORBIT_FAST, sight.seconds));
        case CameraMode::BIKE_TO_RIDER: heading = headingTo(bike_place, rider.body_place); break;
        case CameraMode::RIDER_TO_BIKE: heading = headingTo(rider.body_place, bike_place); break;
    }
    return anglesFor(camera, rider, heading);
}

// Finds the ground near `place`. True if there is some; `height` is then in metres.
bool findGround(const Ground& ground, const Vec3f& place, float z, float& height) {
    GroundPoint point;
    point.x = place.x * METRES_TO_GROUND;
    point.y = place.y * METRES_TO_GROUND;
    point.z = z;
    if (!RR_objUpdateGround(ground, point)) {
        return false;
    }
    height = point.z / METRES_TO_GROUND;
    return true;
}

// Keeps the eye above the ground: raises it, or pulls it in when that isn't enough, and lets it out
// again when there is room.
class EyePlacer {
public:
    EyePlacer(RaceCamera& camera, const Ground& ground, const Vec3f& target, const Vec3f& direction, float distance, float frames)
        : m_camera(camera), m_ground(ground), m_target(target), m_direction(direction), m_distance(distance), m_frames(frames),
          m_raise_rate(rateFor(RAISE_RATE, frames)) {}

    Vec3f place(const OriginalBugs& bugs) {
        place();
        float height = 0;
        if (!findGround(m_ground, m_eye, m_eye.z * METRES_TO_GROUND, height)) {
            pullIn();
            if (!findGround(m_ground, m_eye, m_eye.z * METRES_TO_GROUND, height)) {
                height = NO_GROUND;
            }
            pullInOrRaise(height);
        } else if (m_eye.z < height) {
            if (m_eye.z + DEEP < height) {
                pullIn();
                findGround(m_ground, m_eye, m_eye.z * METRES_TO_GROUND + METRES_TO_GROUND, height);  // else the old height counts
                pullInOrRaise(height);
            } else {
                raise(height);
            }
        } else if (m_camera.back_scale < 1) {
            letOut(bugs);
        } else {
            lower();
        }
        return m_eye;
    }

private:
    void place() {
        m_eye.x = m_target.x + m_direction.x * m_camera.back_scale * m_distance;
        m_eye.y = m_target.y + m_direction.y * m_camera.back_scale * m_distance;
        m_eye.z = m_target.z + m_direction.z * m_camera.back_scale * m_distance;
    }
    void pullIn() {
        m_camera.back_scale = std::max(m_camera.back_scale - PULL_IN_STEP * m_frames, LEAST_BACK_SCALE);
        place();
    }
    float raisedBy(float height) const { return (height + RAISE_GAP - m_eye.z) * m_raise_rate; }
    void raise(float height) { m_camera.raise = raisedBy(height) + m_camera.raise * (1 - m_raise_rate); }
    void lower() { m_camera.raise *= 1 - m_raise_rate; }

    void pullInOrRaise(float height) {
        if (m_eye.z + DEEP < height) {
            pullIn();
        } else if (m_eye.z < height) {
            raise(height);
        } else {
            lower();
        }
    }

    void letOut(const OriginalBugs& bugs) {
        m_camera.back_scale = std::min(m_camera.back_scale + LET_OUT_STEP * m_frames, 1.0f);
        place();
        float height = 0;
        if (!findGround(m_ground, m_eye, (m_eye.z + 1) * METRES_TO_GROUND, height)) {
            height = NO_GROUND;
        }
        if (m_eye.z + DEEP < height) {
            m_camera.back_scale -= LET_OUT_STEP * m_frames;
            place();
            if (bugs.has(OriginalBug::CAMERA_RAISED_TWICE)) {
                m_eye.z += m_camera.raise;  // ORIGINAL BUG, kept: it is added again for all cases
            }
        } else if (m_eye.z < height) {
            // Here the original adds in double precision, which can round differently.
            m_camera.raise = static_cast<float>(raisedBy(height) + m_camera.raise * (1.0 - m_raise_rate));
        } else {
            lower();
        }
    }

    RaceCamera& m_camera;
    const Ground& m_ground;
    Vec3f m_target;
    Vec3f m_direction;
    float m_distance;
    float m_frames;
    float m_raise_rate;
    Vec3f m_eye;
};

void putCamera(RaceCamera& camera, const Vec3f& eye_angles, const Vec3f& look_angles) {
    camera.eye_rotation = RR_eulerToQuat(eye_angles);
    camera.look_rotation = RR_eulerToQuat(look_angles);
}

}  // namespace

void RR_cameraUpdateDirs(RaceCamera& camera, const CameraSight& sight) {
    if (!sight.rider.rider.is_tumbling) {
        camera.distance = camera.distance_normal;
    }
    const CameraAngles wanted = wantedAngles(camera, sight);
    const float rate = rateFor(camera.mode == CameraMode::AUTO ? FOLLOW_RATE_AUTO : FOLLOW_RATE, sight.frames);
    camera.eye_rotation = RR_quatSlerp(rate, camera.eye_rotation, RR_eulerToQuat(wanted.eye));
    camera.look_rotation = RR_quatSlerp(rate, camera.look_rotation, RR_eulerToQuat(wanted.look));
    camera.reach += (sight.watched.camera_reach - camera.reach) * rateFor(FOLLOW_RATE, sight.frames);
    camera.eye_direction = RR_quatRotate(camera.eye_rotation, AHEAD);
    camera.look_direction = RR_quatRotate(camera.look_rotation, AHEAD);
}

CameraPlace RR_cameraUpdate(RaceCamera& camera, const CameraSight& sight, const Ground& ground, const OriginalBugs& bugs) {
    // The original could turn the camera further by an angle that is always 0. It turned the directions
    // by nothing twice, which leaves every bit as it is.
    const RiderSight& shown = sight.watched;
    const bool shows_fallen = shown.rider.is_tumbling && camera.mode == CameraMode::RIDER_TO_BIKE;
    CameraPlace place;
    place.target = shows_fallen ? shown.body_place : shown.bike_middle;
    place.middle = place.target;
    const float reach = camera.reach * camera.zoom;
    const float distance = std::min(camera.distance.back * camera.zoom, MOST_BACK) + reach;
    place.eye = EyePlacer(camera, ground, place.target, camera.eye_direction, distance, sight.frames).place(bugs);

    // It looks ahead of the bike, less far the more the eye was raised.
    place.eye.z += camera.raise;
    const float ahead = RR_maxF(1, camera.distance.ahead + camera.reach * 0.5f - camera.raise);
    place.target.x += camera.look_direction.x * ahead * camera.zoom;
    place.target.y += camera.look_direction.y * ahead * camera.zoom;
    place.target.z += camera.look_direction.z * ahead * camera.zoom;
    if (!shown.rider.is_tumbling) {
        constexpr float LEAN = 0.1f;  // of the bike's
        place.up = RR_vec3RotateAxis(STRAIGHT_UP, RR_vec3Sub(place.target, place.eye), shown.bike_euler.x * LEAN);
    }
    return place;
}

void putCameraBehind(RaceCamera& camera, const RiderSight& rider, float heading) {
    putCamera(camera, {0, rider.terrain_pitch, RR_angleWrap(heading + PI)}, {0, rider.terrain_pitch, heading});
    camera.mode = CameraMode::FOLLOW;
    camera.raise = 0;
    camera.back_scale = 1;
    camera.reach = rider.camera_reach;
}

void putCameraAtStart(RaceCamera& camera, const RiderSight& rider) {
    constexpr float PITCH = -1.4660766f;  // almost straight down
    const float yaw = rider.bike_euler.z;
    putCamera(camera, {0, PITCH, RR_angleWrap(yaw + PI)}, {0, rider.terrain_pitch, yaw});
}

void tiltCamera(RaceCamera& camera, int direction) {
    constexpr float STEP = 0.04f, LEAST = 0.04f, MOST = 0.64f;
    camera.pitch = RR_clampF(camera.pitch + static_cast<float>(direction) * STEP, LEAST, MOST);
    camera.pitch_change = camera.pitch - RaceCamera::NORMAL_PITCH;
}

void zoomCamera(RaceCamera& camera, int direction) {
    constexpr float STEP = 0.1f, LEAST = 0.5f, MOST = 1.5f;
    camera.zoom = RR_clampF(camera.zoom + static_cast<float>(direction) * STEP, LEAST, MOST);
}

void RR_cameraResetZoom(RaceCamera& camera, const OriginalBugs& bugs) {
    camera.zoom = 1;
    camera.pitch = RaceCamera::NORMAL_PITCH;
    if (!bugs.has(OriginalBug::CAMERA_RESET_KEEPS_TILT)) {
        camera.pitch_change = 0;
    }
    // ORIGINAL BUG, kept: else the direction looked in stays tilted until the next tilt.
}
