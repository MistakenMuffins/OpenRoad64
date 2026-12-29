// What the tires of a free car do to the ground, for the marks that they leave, their smoke and their sound. It only looks at how the
// car moves, so it goes with any physics.
#pragma once

#include <array>

#include "game/core/vec.hpp"

struct Vehicle;

// How much of its tires' grip is gone: 0 they roll, 1 they only slide. 0 for one of the traffic, and for one in the air or on its side.
struct TireSlide {
    float front = 0, rear = 0;
};
TireSlide tireSlideOf(const Vehicle& car);

// Where they touch the ground: rear left, rear right, front left, front right.
constexpr std::size_t CAR_WHEELS = 4;
std::array<Vec3f, CAR_WHEELS> tirePlacesOf(const Vehicle& car);
