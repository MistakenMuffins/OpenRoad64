// The four wheels of a free car on the ground: the springs that carry it, and the tires that drive, brake and steer it. Also what the
// ground does to the rest of the car when it tips or rolls over.
#pragma once

#include <array>

#include "game/cars/car_body.hpp"
#include "game/cars/car_orders.hpp"
#include "game/physics/ride.hpp"

// What came of a step, for the events and for what follows from it.
struct WheelReport {
    int touching = 0;      // wheels on the ground, at the end
    Vec3f normal;          // of the ground below, all wheels together
    float landing = 0;     // how many metres a second the hardest touch with the ground took, of a wheel after a jump or of the body
    Vec3f landing_place;
    float slide = 0;       // how fast the tires slip over the ground, in metres a second; 0 while they hold
    Vec3f slide_place;
    Surface surface = Surface::NONE;  // below the tires
    bool is_off_world = false;        // no ground below any wheel
};

class CarWheels {
public:
    CarWheels(const Ride& ride, const CarTuning& tuning, const CarControls& controls);

    // Everything that the ground does in one part of a step. `air_seconds` is how long the car has been in the air.
    void push(CarBody& car, float steer_angle, float air_seconds, float seconds);
    const WheelReport& report() const { return m_report; }
    void clearReport() { m_report = {}; }
    // The ground below the middle of the front or the rear axle, more or less: for Vehicle::obj.
    const GroundPoint& ground(bool is_front) const { return m_points[is_front ? 0 : 2]; }

private:
    static constexpr int COUNT = 4;  // front left and right, rear left and right

    struct Axle {
        float load = 0;    // the push of the ground on both wheels
        float side = 0;    // where in the middle that is, to the left
        Vec3f normal;
        Surface surface = Surface::NONE;
    };

    bool findGround(GroundPoint& point, const Vec3f& place, float above) const;
    void spring(CarBody& car, int wheel, float air_seconds, float seconds, Axle& axle);
    void hitSteepGround(CarBody& car, const Vec3f& place, const Vec3f& normal, float depth);
    void grip(CarBody& car, const Axle& axle, bool is_front, float steer_angle);
    void scrape(CarBody& car);

    const Ride& m_ride;
    const CarTuning& m_tuning;
    CarControls m_controls;
    float m_gravity;
    std::array<GroundPoint, COUNT> m_points;
    std::array<GroundPoint, CarShape::CORNER_COUNT> m_corner_points;
    WheelReport m_report;
};

// How far the front wheels turn at most at that speed: just enough for the smallest bend that the tires hold.
float mostSteerAt(const Vehicle& car, const CarTuning& tuning, float speed);
