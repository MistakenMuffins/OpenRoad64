// Where riders, vehicles, people and objects are and how they move, for scripts to read and to set between two steps. What comes of it
// is up to the physics that each of them has: whoever is set into the air flies, falls and is put back as after any crash.
//
// A rider on the bike is moved together with it, off it only their body is, and in a seat (seats.hpp) the thing that they sit in. A
// vehicle whose motion is set is taken over from the traffic (cars/free_cars.hpp). Somebody on their feet who is given a speed or a
// spin loses their footing.
#pragma once

#include "game/world.hpp"

constexpr float FASTEST_MOTION = 300;        // metres a second. The bodies' own limit is a little above it
constexpr float FARTHEST_PLACE = 8500;       // metres from the world's middle, for x and y: behind that nobody can be
constexpr float HIGHEST_PLACE = 4000;        // the same up and down
constexpr float FASTEST_SPIN_DEGREES = 720;  // a second

// Where they are, as every other function for scripts says it: of a rider and a person the middle of their body.
const Vec3f& positionOf(const Rider& rider);
const Vec3f& positionOf(const Vehicle& vehicle);
const Vec3f& positionOf(const Person& person);
const Vec3f& positionOf(const MovingObject& object);

// Metres a second.
const Vec3f& velocityOf(const Rider& rider);
const Vec3f& velocityOf(const Vehicle& vehicle);
const Vec3f& velocityOf(const Person& person);
const Vec3f& velocityOf(const MovingObject& object);

// Radians a second, along the axis that they turn about.
const Vec3f& spinOf(const Rider& rider);
const Vec3f& spinOf(const Vehicle& vehicle);
const Vec3f& spinOf(const Person& person);
const Vec3f& spinOf(const MovingObject& object);

// Where they look, in radians from -PI to PI.
float headingOf(const Rider& rider);
float headingOf(const Vehicle& vehicle);
float headingOf(const Person& person);
float headingOf(const MovingObject& object);

// In radians: the heading as above, how far the nose is up, and how far it leans to its right.
struct Rotation {
    float heading = 0, pitch = 0, roll = 0;
};
Rotation rotationOf(const Quat& turn);
Rotation rotationOf(const Vehicle& vehicle);
Rotation rotationOf(const MovingObject& object);

// Numbers within the limits above. Position and heading leave the speed as it is, and the heading how far they lean.
void setPosition(World& world, Rider& rider, const Vec3f& pos);
void setPosition(World& world, Vehicle& car, const Vec3f& pos);
void setPosition(World& world, Person& person, const Vec3f& pos);
void setPosition(World& world, MovingObject& object, const Vec3f& pos);

void setVelocity(World& world, Rider& rider, const Vec3f& vel);
void setVelocity(World& world, Vehicle& car, const Vec3f& vel);
void setVelocity(World& world, Person& person, const Vec3f& vel);
void setVelocity(World& world, MovingObject& object, const Vec3f& vel);

void setHeading(World& world, Rider& rider, float heading);
void setHeading(World& world, Vehicle& car, float heading);
void setHeading(World& world, Person& person, float heading);
void setHeading(World& world, MovingObject& object, float heading);

void setSpin(World& world, Rider& rider, const Vec3f& spin);
void setSpin(World& world, Vehicle& car, const Vec3f& spin);
void setSpin(World& world, Person& person, const Vec3f& spin);
void setSpin(World& world, MovingObject& object, const Vec3f& spin);

void setRotation(World& world, Vehicle& car, const Rotation& rotation);
void setRotation(World& world, MovingObject& object, const Rotation& rotation);

// They come off their bike in the next step. Nothing if they are off it.
void fallOff(Rider& rider);
