// Looking round with a gamepad's right stick or the mouse. The original has nothing like it: it stands on top of its camera, which knows
// nothing of it, and turns the finished picture's camera around whatever that one shows. Only this player's picture
// changes, never the race.
#pragma once

#include "game/core/numbers.hpp"
#include "race_camera.hpp"

// What the player does with the stick now, and has done with the mouse since the last picture.
struct StickPush {
    bool is_on = false;      // false: neither is for the camera, which goes back at once
    float turn = 0;          // -1 to 1: the way that he wants to look, 1 to the right
    float raise = 0;         // -1 to 1: 1 is up, to look down from there
    float turned = 0;        // by the mouse, in radians: 1 is to the right
    float raised = 0;        // and up, to look down from there
    bool goes_back = false;  // behind the bike again; a moment is enough
};

class FreeLook {
public:
    // Once for each picture, `seconds` after the last one. `usual` is where the camera would be without it. While he rides it
    // goes back by itself some time after he let go of the stick or mouse.
    void turn(const StickPush& push, const CameraPlace& usual, const Ground& ground, float seconds, bool is_riding);
    void reset() { *this = {}; }
    // The same change for the same picture.
    CameraPlace placeFor(const CameraPlace& usual) const;

private:
    // An angle on its way. It begins to move and comes to rest softly, the same at any picture rate.
    struct Swing {
        float angle = 0;
        float speed = 0;  // radians a second
        void follow(float wanted_speed, float seconds);
        void limitSpeed(float least, float most) { speed = RR_clampF(speed, least, most); }
        void goHome(float rate, float seconds);
    };

    void makeRoom(const Ground& ground, const Vec3f& from, const Vec3f& arm, float seconds);
    void findChange(const CameraPlace& usual, const Ground& ground, float seconds);

    Swing m_yaw;        // to the left
    Swing m_pitch;      // up
    float m_idle = 0;   // seconds since he let go
    float m_reach = 1;  // how much of the distance there is room for
    float m_lift = 0;   // metres, to be above the ground there
    float m_sunk = 0;   // how much higher than the bike's middle the way out to there begins, as he may lie in the ground
    float m_above = 0;  // and how much higher the eye is when there is no room beside him
    bool m_goes_back = false;
    bool m_is_used = false;
    CameraPlace m_change = {{}, {}, {}, {}};  // is added to the usual place
};
