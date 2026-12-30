// What one has to know about a rider at one step of the race to show him: plain values, taken from the
// World in one place, riderSightOf(). Online the World is a guess of what the host will say. When the host says otherwise,
// a RiderCorrection lets the rider glide to where he really is.
//
// The race makes 17 to 60 steps a second, a picture can come at any time. So everybody is kept as he is now
// and as he was a step ago, and a picture shows him somewhere between the two.
#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <vector>

#include "animation/rider_look.hpp"
#include "core/text_id.hpp"
#include "game/core/quat.hpp"
#include "game/correction.hpp"
#include "game/world.hpp"

// What a wheel does to the ground.
struct WheelTrack {
    Vec3f place;  // where it touches the ground
    Vec3f normal = {0, 0, 1};
    bool leaves_mark = false;
    bool is_down = false;  // on ground that takes marks, so a mod can have some there
    std::array<std::uint8_t, 3> ground_color{};
};

// What comes out of his can of mace, tazer or cattle prod while it can hit.
struct WeaponSpray {
    enum class Kind : std::uint8_t { NONE, MACE, ZAP };
    Kind kind = Kind::NONE;
    float part = 0;   // how far the blow is, 0 to 1
    Vec3f from_body;  // its place, from RiderSight::body_place
    Vec3f direction;
};

struct RiderSight {
    // Where to draw the bike: on the ground under its rear wheel. The rider: his own middle.
    Vec3f bike_place;
    Quat bike_rotation;
    Vec3f rider_place;
    Quat rider_rotation;
    BikeLook bike;
    RiderLook rider;

    WeaponSpray spray;
    bool is_it = false;  // in the mode TAG

    // The colour of the ground lights them. Off his bike, a rider has his own.
    std::array<std::uint8_t, 3> bike_color{};
    std::array<std::uint8_t, 3> rider_color{};

    // The shadows lie on the ground.
    bool bike_has_shadow = false;
    bool rider_has_shadow = false;
    float bike_ground = 0;  // its height
    float rider_ground = 0;
    Quat bike_shadow_rotation;
    Quat rider_shadow_rotation;

    WheelTrack rear, front;

    // In a vehicle or an object: then neither the bike nor the rider is drawn.
    bool is_seated = false;
    float camera_reach = 0;  // how many metres further away the camera has to be than from a bike
    bool follows_nose = false;  // the camera looks where the thing does, and not where it goes
    float top = 0;              // how far the thing goes up from `body_place`

    // For the camera.
    bool is_on_bike = true;
    bool is_finished = false;
    bool is_racing = true;  // not the police
    bool is_out = false;    // of the race: busted or wrecked
    bool has_left = false;  // the same, but the busted only when they have lain there for some time
    Vec3f bike_middle;
    Vec3f bike_euler;
    Vec3f velocity;
    float speed = 0;
    float terrain_pitch = 0;  // the slope of the ground
    Vec3f body_place;  // the rider's, before it is smoothed for drawing
};

// What is missing from one sight to another, of all that moves evenly.
struct SightGap {
    std::array<Vec3f, 5> places;
    std::array<Quat, 4> rotations;
    std::array<float, 4> numbers{};
};

constexpr float FASTEST_SHOWN = 300;  // metres a second. Whoever is faster was put there

RiderSight riderSightOf(const World& world, const Rider& rider);

// A step that is done again can end elsewhere, and the pictures mustn't jump there. So what they showed too much or too
// little goes away bit by bit, also beyond the end of the step.
struct CatchUp {
    static constexpr float LENGTH = 1;  // steps. Shorter: the player's hands show sooner; longer: more evenly
    float begin = -LENGTH;                 // counted from the beginning of this step; long over

    // How much of it is left: 1 to 0.
    float left(float part) const { return part >= begin + LENGTH ? 0 : 1 - (part - begin) / LENGTH; }
    void nextStep() { begin = begin > -LENGTH ? begin - 1 : begin; }
};

struct ShownRider {
    RiderId id;
    TextId bike;  // the kind whose model it has
    RiderFigure figure;
    TextId model;  // of Content::rider_models; empty: the figure's
    std::vector<TextId> attachments;
    RiderSight now;
    RiderSight before;   // a step ago
    bool jumped = false;  // put back on the road in this step: nothing between the two
    CatchUp catch_up;
    SightGap gap;  // what was shown, against where he really was, when the catching up began
    TextId kind = {};  // of his bike, which may look like another one
    bool has_lights = false;
    LightRules lights = {};
    PieceMask hidden_pieces = 0;
};

// Moves on by one step: what was now becomes before. Call it after each step of the race.
void updateShownRiders(std::vector<ShownRider>& riders, const World& world, std::span<const RiderCorrection> corrections = {});
// The last step was done again and ended elsewhere. The pictures go over to that from what the last one showed, at `part`.
// `riders_before`: as they were before updateShownRiders() for that step.
void redoShownRiders(std::vector<ShownRider>& riders, std::span<const ShownRider> riders_before, const World& world, float part,
                     std::span<const RiderCorrection> corrections = {});
// The same for one rider. `step_seconds`: since the last call for him.
void updateShownRider(std::vector<ShownRider>& riders, RiderId id, const TextId& bike, const RiderFigure& figure, const RiderSight& now, float step_seconds);

const ShownRider* findRider(std::span<const ShownRider> riders, RiderId id);

// `part` of the way from `before` (0) to `now` (1).
RiderSight sightBetween(const ShownRider& rider, float part);
