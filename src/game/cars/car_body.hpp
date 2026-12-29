// A free car as a solid body, while a step moves it: Vehicle::body has it from one step to the next, with its place on the ground
// below its middle. Here it is the middle of its weight that counts, as that is what everything turns about.
#pragma once

#include <array>

#include "assets/world_map.hpp"  // for Wall
#include "game/cars/car_tuning.hpp"
#include "game/core/quat.hpp"

// How large it is, in metres. x is to its front, y to its left and z up; 0 is on the ground below its middle.
struct CarShape {
    explicit CarShape(const Vehicle& car);
    // A box: of something else that moves like this (things/loose_object.cpp).
    CarShape(float half_the_length, float half_the_width, float whole_height);

    float half_length = 0, half_width = 0, height = 0;
    float axle = 0;   // from the middle to each of the two
    float wheel = 0;  // from the middle to the wheels at its sides

    // Where its body touches the ground when it tips or rolls over: the bumpers, the belly and the roof.
    static constexpr int CORNER_COUNT = 10;
    std::array<Vec3f, CORNER_COUNT> corners;
};

class CarBody {
public:
    CarBody(const Vehicle& car, const CarTuning& tuning);
    // With its weight in the middle. `foot_vel` is the speed of its foot.
    CarBody(const CarShape& box, float weight, const Vec3f& foot, const Quat& turn, const Vec3f& foot_vel, const Vec3f& turns);
    // Back into Vehicle::body, as where and how fast it is at the end of the step.
    void leaveIn(Body& body) const;

    // A place of the car in the world, and the other way round for a direction.
    Vec3f placeOf(const Vec3f& own) const;
    Vec3f along(const Vec3f& way) const { return {RR_vec3Dot(way, axes.x), RR_vec3Dot(way, axes.y), RR_vec3Dot(way, axes.z)}; }
    Vec3f velocityAt(const Vec3f& place) const { return RR_vec3Add(vel, RR_vec3Cross(spin, RR_vec3Sub(place, middle))); }
    // How much faster a push of 1 along `way`, which is 1 long, makes that place.
    float easeAt(const Vec3f& place, const Vec3f& way) const;
    void push(const Vec3f& place, const Vec3f& impulse);
    void turnPush(const Vec3f& ang_impulse);
    // The push that gives it so much spin.
    Vec3f momentumOf(const Vec3f& own_spin) const;
    // No faster than anything can get by itself, however hard it was hit.
    void limitSpeed();
    void move(float seconds);
    // Turns it there at once, about the middle of its weight.
    void turnTo(const Quat& rotation);

    CarShape shape;
    float mass = 1;
    float inverse_mass = 1;
    float weight_height = 0;

    Vec3f middle;  // of its weight
    Vec3f vel;
    Quat quat;
    Axes axes;
    Vec3f spin;  // radians a second, along the axis that it turns about

private:
    void findInertia();

    Vec3f m_inverse_inertia;  // about its own axes
};

// The box that the bikes, the riders and the people hit, with its lower edge from a to b on its right side: standing on its wheels the
// same as for the traffic, and lying the one around it.
Wall freeCarBox(const Vehicle& car, const Vec3f& pos, const Axes& axes);
// How high the top of a vehicle is over Vehicle::body's place, for whoever stands on it.
float topOf(const Vehicle& vehicle);
// Somebody hits it: `impulse` is what it feels. It moves by it in its next step.
void pushCar(Vehicle& car, const Vec3f& place, const Vec3f& impulse);
