// Whether a body touches another one, a wall, a box or a post in this step, and the push that parts them.
// From the decomp's src/physics/collide.c.
//
// A body is up to three spheres. Each is swept from where it is (Body::spheres_now) to where it will be
// after this step (spheres_next). Every touch gives an impulse; the body itself only moves later.
#pragma once

#include "assets/world_map.hpp"  // for Wall
#include "game/core/vec.hpp"
#include "game/physics/bike.hpp"
#include "game/physics/body.hpp"
#include "game/people/person.hpp"
#include "game/physics/ride.hpp"

// Which of a bike's spheres is which. Only RR_bikeHitWall knows the last two; they have no place in Body.
enum class BikeSphere : std::uint8_t { BODY, FRONT_WHEEL, REAR_WHEEL, NOSE, TAIL };
constexpr int BIKE_SPHERE_COUNT = 5;

// Where and when two things touch.
struct Hit {
    int sphere = 0;        // of the first body
    int other_sphere = 0;  // of the second one, if it is a body
    float time = 0;        // 0 is now, 1 the end of the step
    Vec3f place;
    Vec3f normal;     // towards the first body
    float depth = 0;  // how far they are in each other already
};

// What came of testing a body against something: all its touches together.
struct Touch {
    float impulse = 0;  // the hardest; 0 without a touch
    Vec3f place;        // of the hardest
    Vec3f normal;
    bool is_hop = false;  // a bike was thrown over it
    // The middle of a bike touched a wall: in the original that makes sparks.
    bool is_scraping = false;
    Vec3f scrape_place;
    Vec3f scrape_normal;

    void add(float new_impulse, const Hit& hit);
};

// Something round and upright that can't move, like a tree. `place` is its foot.
struct Post {
    Vec3f place;
    float radius = 0;
    float height = 0;
    float hardness = 1;  // less for a young tree, which takes less of the speed
};

// Works out where the spheres are. The tests below call it when they first need them in a step.
void RR_bodySpheresUpdate(Body& body);
// Whether a bike goes over what it hits instead of bouncing off: in the air, in a wheelie or hopping already.
bool RR_bikeCanHopOver(const Bike& bike);

// --- When they touch ---
// The time of the first touch, from 0 (now) to 1 (the end of the step). Everything else is a miss; the
// numbers for that are the original's.

constexpr float SWEEP_MISS = -99;
constexpr float SWEEP_MISS_TRIANGLE = -37;          // touches the triangle's plane, but not the triangle
constexpr float SWEEP_INSIDE_BOX = -137.314163f;  // not a miss: the middle is in the box already

struct Sweep {
    float time = SWEEP_MISS;
    float depth = 0;
};
struct BoxSweep {
    float time = SWEEP_MISS;
    float depth = 0;
    Vec3f normal;  // of the side it touches
};

float RR_sphereSweepTime(const Vec3f& from_a, const Vec3f& to_a, float radius_a, const Vec3f& from_b, const Vec3f& to_b, float radius_b);
// Seen from above, against something that stands still.
float RR_circlePointSweepTime(const Vec2f& from, const Vec2f& to, float radius, const Vec2f& middle, float middle_radius);
// Against the endless upright plane through the wall. Whoever calls it looks after the ends and the height.
Sweep RR_sphereWallSweepTime(const Vec3f& from, const Vec3f& to, float radius, const Wall& wall);
Sweep RR_sphereTriSweepTime(const Ride& ride, const Vec3f& from, const Vec3f& to, float radius, const Wall& triangle);
// Seen from above too. The box has square corners for this, not round ones.
BoxSweep RR_sphereBoxSweepTime(const Ride& ride, const Vec3f& from, const Vec3f& to, float radius, const Wall& box);

// --- Near enough for a closer look ---
// `distance` is between their middles, `way` the direction from one to the other.

bool RR_bodyNearBody(const Body& a, const Body& b, float distance);
bool RR_bikeNearBike(const Body& a, const Body& b, const Vec3f& way, float distance);
bool RR_bikeNearRider(const Body& bike, const Body& rider, const Vec3f& way, float distance);
bool RR_bikeNearProp(const Body& bike, const Body& person, const Vec3f& way, float distance);  // seen from above

// --- The pushes ---
// Both return how hard it was. They only add to the bodies' impulses.

float RR_bodyPairImpulse(Body& a, Body& b, const Hit& hit);
// Against something that can't move. stop_factor 1 takes away the speed against it, 2 would throw it back.
float RR_bodyImpulse(Body& body, const Hit& hit, float stop_factor);

// Finds the first touch without pushing, to see whether a weapon lands. False without one.
bool RR_bodyFindHit(Body& a, Body& b, Hit& hit);

// --- A body against something: finds all touches and pushes ---

Touch RR_bodyHitBody(Body& a, Body& b);
Touch RR_bodyHitPost(Body& body, const Post& post);
Touch RR_bodyHitWall(Body& body, const Wall& sheet);
Touch RR_bodyHitTri(const Ride& ride, Body& body, const Wall& triangle);
Touch RR_bodyHitBox(const Ride& ride, Body& body, const Wall& box);
// The vehicle feels nothing of it.
Touch RR_bodyHitVehicle(const Ride& ride, Body& body, const Vehicle& vehicle);

// The same for a bike, which may be thrown over it, once (Bike::hop_step).
Touch RR_bikeHitBody(Bike& bike, Body& other);
Touch RR_bikeHitPost(Bike& bike, const Post& post);
Touch RR_bikeHitWall(Bike& bike, const Wall& sheet);
Touch RR_bikeHitWallBox(const Ride& ride, Bike& bike, const Wall& box);  // a wall with thickness
Touch RR_bikeHitBox(const Ride& ride, Bike& bike, const Wall& box);      // scenery
Touch RR_bikeHitVehicle(const Ride& ride, Bike& bike, VehicleId id);
// Somebody on their feet: they count as a post that moves.
Touch RR_bikeHitProp(Bike& bike, Person& person);
