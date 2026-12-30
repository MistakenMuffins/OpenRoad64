// Where the lights of a race are, for scripts: of bikes, vehicles, objects and what stands beside the roads. Only to look at. Those on
// parts that move by themselves are where they are at rest.
#pragma once

#include <vector>

#include "game/object_lights.hpp"
#include "game/world.hpp"

struct PlacedLight {
    ObjectLight light;
    Vec3f place;      // in the world
    Vec3f direction;  // the way it shines, length 1. {0, 0, 0}: to all sides
    bool is_on = false;  // by its switches; lamps shine only when it is dark
};

// What such a model has, without those that a mod took away. By the bike's kind, or else by the model.
const std::vector<ObjectLight>& lightsOfModel(const Content& content, const TextId& id);

std::vector<PlacedLight> lightsOf(const World& world, const Rider& rider);  // none for one whose bike isn't there
std::vector<PlacedLight> lightsOf(const World& world, const Vehicle& vehicle);
std::vector<PlacedLight> lightsOf(const World& world, const MovingObject& object);

// Beside the roads, by its number in RoadThings.
struct RoadThing {
    const TextId* model;
    Vec3f position;
    Quat rotation;
    Vec3f scale = {1, 1, 1};
};
RoadThing roadThing(const World& world, std::uint32_t number);
std::vector<PlacedLight> lightsOf(const World& world, std::uint32_t number, const RoadThing& thing);
// How far a light can be from the place of what it is on, if that isn't scaled.
float farthestLight(const Content& content);
