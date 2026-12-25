// The vehicles as a picture shows them, between two steps of the race. As rider_sight.hpp, with far less to know.
#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <vector>

#include "game/world.hpp"
#include "rider_sight.hpp"

struct VehiclePlace {
    Vec3f place;  // on the ground, in the middle
    Quat rotation;
};

struct ShownVehicle {
    VehicleId id;
    int object_kind = 0;  // in WorldMap::object_kinds: its model
    VehiclePlace before;  // a step ago
    VehiclePlace now;
    std::array<std::uint8_t, 3> color{};  // of the ground below, which lights it
    CatchUp catch_up;
    VehiclePlace gap;
};

// Moves on by one step: what was now becomes before.
void updateShownVehicles(std::vector<ShownVehicle>& vehicles, const World& world);
// The last step was done again. `vehicles_before`: as they were before updateShownVehicles() for that step. `part`: of
// the last picture, from which they glide on.
void redoShownVehicles(std::vector<ShownVehicle>& vehicles, std::span<const ShownVehicle> vehicles_before, const World& world, float part);
// `part` of the way from `before` (0) to `now` (1).
VehiclePlace placeBetween(const ShownVehicle& vehicle, float part);
