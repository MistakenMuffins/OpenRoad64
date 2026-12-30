// The vehicles and the people at the road, and the objects of mods, as a picture shows them, between two steps of the race. As
// rider_sight.hpp, with far less to know.
#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <vector>

#include "assets/asset_names.hpp"
#include "game/cars/car_tires.hpp"
#include "game/world.hpp"
#include "rider_sight.hpp"

struct ThingPlace {
    Vec3f place;
    Quat rotation;
};

struct ShownThing {
    ThingPlace before;  // a step ago
    ThingPlace now;
    std::array<std::uint8_t, 3> color{};  // of the ground below, which lights it
    CatchUp catch_up;
    ThingPlace gap;

    // `part` of the way from `before` (0) to `now` (1).
    ThingPlace placeAt(float part) const;
};

struct ShownVehicle : ShownThing {  // its place is on the ground, in the middle
    VehicleId id;
    int object_kind = 0;  // in WorldMap::object_kinds: its model
    int added = -1;       // as Vehicle::added: then it has the model of that
    float speed = 0;
    Vec3f velocity;
    bool brakes = false;  // or it stands
    bool leaves_when_far = false;  // one of the traffic: see leaveFarTraffic()
    LightRules lights;
    // Only of free ones, as those of the traffic never slide. In the order of tirePlacesOf(), and how much each slides, 0 to 1.
    bool has_tracks = false;
    bool jumped = true;  // it wasn't there a step ago, or far away
    std::array<WheelTrack, CAR_WHEELS> wheels_before, wheels;
    TireSlide slide;
};

struct ShownPerson : ShownThing {
    PersonId id;
    int skin = 0;
    // Whoever has fallen keeps the pose of that moment.
    AnimNumber animation = ANIM_PEDESTRIAN_STAND;
    float anim_before = 0;  // 0 to 1; more than `anim_now` if it began again since
    float anim_now = 0;
    // The movement of a mod that they make.
    static constexpr int NO_GESTURE = -1;
    int gesture = NO_GESTURE;                      // its number in Content::gestures
    float gesture_before = 0, gesture_now = 0;     // seconds since it began, however often it has repeated
    GestureEnd gesture_end = GestureEnd::STOPS;

    float animAt(float part) const;
};

struct ShownObject : ShownThing {  // its place is that of its foot
    ObjectId id;
    int kind = 0;  // in WorldMap::object_kinds: its model
    float scale = 1;
    LightRules lights;
    Vec3f velocity;
    TextId animation;  // empty: the one that always runs
    double animation_before = 0, animation_now = 0;  // seconds since it began
    bool animation_stays = false;
    int skin = MovingObject::NO_SKIN;
    RiderId rider;  // whose body or bike it is
    PieceMask hidden_pieces = 0;
    bool is_in_pieces = false;
    Vec3f pieces_middle;  // as in MovingObject
};

// Moves on by one step: what was now becomes before.
// One that somebody sits in is corrected with them.
void updateShownVehicles(std::vector<ShownVehicle>& vehicles, const World& world, std::span<const RiderCorrection> corrections = {});
void updateShownPeople(std::vector<ShownPerson>& people, const World& world);
void updateShownObjects(std::vector<ShownObject>& objects, const World& world, std::span<const RiderCorrection> corrections = {});
// The last step was done again. `before`: as they were before the update for that step. `part`: of the last picture, from
// which they glide on.
void redoShownVehicles(std::vector<ShownVehicle>& vehicles, std::span<const ShownVehicle> before, const World& world, float part,
                       std::span<const RiderCorrection> corrections = {});
void redoShownPeople(std::vector<ShownPerson>& people, std::span<const ShownPerson> before, const World& world, float part);
void redoShownObjects(std::vector<ShownObject>& objects, std::span<const ShownObject> before, const World& world, float part,
                      std::span<const RiderCorrection> corrections = {});
