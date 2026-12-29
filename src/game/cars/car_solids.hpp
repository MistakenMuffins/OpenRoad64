// What a free car runs into: walls, buildings, trees, everything else that stands around, and other vehicles.
//
// The car is a box here. Seen from above that is a rectangle, and everything that it can hit is a flat shape too, with a bottom and a
// top: so the shortest way out of each other is easy to find. The car is put there, and a push takes away the speed against it.
#pragma once

#include <array>
#include <optional>
#include <vector>

#include "game/cars/car_body.hpp"
#include "game/physics/collide.hpp"  // for Post
#include "game/physics/ride.hpp"

// The hardest hit of a kind in a step, for the events.
struct CarHit {
    float strength = 0;  // how many metres a second the place that was hit lost; 0: there was none
    Vec3f place;
    Vec3f normal;  // towards the car
    int object_kind = -1;
    VehicleId vehicle = {};
    ObjectId object = {};
};

// A shape seen from above, with a bottom and a top.
struct Solid {
    static constexpr int MOST_CORNERS = 6;
    std::array<Vec2f, MOST_CORNERS> corners;
    int corner_count = 0;  // 1: it is round, 2: a wall without thickness
    float radius = 0;      // of a round one
    float bottom = 0;      // at the first corner
    Vec2f rise;            // so much higher each metre from there
    float height = 0;
    bool has_top = true;    // a car can stand on it
    float hardness = 1;     // less for a young tree, which only slows it down
    int object_kind = -1;
    ObjectId object = {};   // of a mod, and how fast that moves
    Vec3f vel;
    // Around all of it, for a quick look.
    Vec2f middle;
    float reach = 0;
    // A wall in any direction. Then the rest doesn't count: only the part at the car's height is a shape.
    const Wall* triangle = nullptr;
    const void* source = nullptr;  // several squares can have the same one
};

// Whatever stands still near a car: looked for once in a step.
class NearSolids {
public:
    NearSolids(const Ride& ride, const Vec3f& place, float reach);
    // Pushes the car out of all of them. How deep it was in the deepest one.
    float collide(CarBody& car, CarHit& hardest) const;
    // Whether it stands in one of them.
    bool touches(const CarBody& car) const;

private:
    void addSquare(const World& world, const WorldCell& cell, const CellSquare& square, const std::vector<ObjectKind>& kinds);
    void addWall(const Wall& wall);
    void addPost(const Post& post, int kind, const void* source);
    void addObjects(const Ride& ride);
    void add(Solid solid);

    Vec2f m_place;
    float m_reach;
    std::vector<Solid> m_solids;
};

// Whether a solid object that moves by itself is so near: it wakes a car that rests.
bool isObjectComing(const Ride& ride, const Vec3f& place, float reach);

// The other vehicles near a car.
class NearCars {
public:
    NearCars(Ride& ride, const Vehicle& self, float reach);
    // Near something else that moves after all vehicles: a loose object.
    NearCars(Ride& ride, const Vec3f& place, float speed, float reach);
    // As above, `seconds` after the beginning of the step. One of the traffic stays as it is; a free one feels the push too, and moves
    // by it in its next step.
    float collide(CarBody& car, float seconds, CarHit& hardest);
    // Whether one of them stands or drives where the car is.
    bool touches(const CarBody& car) const;
    // Whether one of them moves at all.
    bool isAnyMoving() const;

private:
    struct Near {
        VehicleId id;
        Vehicle* vehicle = nullptr;
        bool has_moved = false;  // in this step already
        CarBody body;            // of a free one with all pushes so far; of the traffic only its speed counts
        Vec3f from;              // where it was at the beginning of this step
        Vec3f way;               // and how far it goes in all of it
    };
    void find(Ride& ride, const Vehicle* self, const Vec3f& place, float speed, float reach);
    Solid solidAt(const Near& near, float seconds) const;

    std::vector<Near> m_cars;
    float m_step_seconds;
};
