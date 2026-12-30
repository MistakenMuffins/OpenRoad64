// How the lights on bikes, vehicles and lamp posts shine. Their colours, and how far they reach, are those of our Atmos mod for
// the recompiled game.
#pragma once

#include <span>
#include <vector>

#include "assets/model.hpp"
#include "game/object_lights.hpp"
#include "game/physics/ground.hpp"
#include "render/scene.hpp"

// For a thing whose lights nobody has placed: one at the front of a bike and one at its back, all of the original's cars, and
// one on each street lamp. Also what blinks on its pictures, see blinkers.hpp. None for everything else.
std::vector<ObjectLight> usualLights(const TextId& model_id, const Model& model, const ContentList<Texture>& textures);

// Those of a mod count before those of the files. Null: neither knows the thing.
const std::vector<ObjectLight>* findLights(const TextId& id, const ObjectLights& from_mods, const ObjectLights& from_files);

// Where a model is. `floor`: the height of its lowest point, such as the wheels, in the model.
struct LitThing {
    Vec3d place;
    Quat rotation;
    float floor = 0;
    Vec3f scale = {1, 1, 1};
    int phase = 0;  // of its moving parts, see moving_parts.hpp
    const Ground* ground = nullptr;  // what a SPOT's light falls on, also from a thing that flies. Null: a flat floor at the thing's lowest point
};
// `strength`: from 0 to 1.
Light lightOf(const ObjectLight& light, const LitThing& thing, float strength, bool brakes);
// The lights of a thing that are on, but for its signals and blinkers.
void addLights(std::vector<Light>& to, std::span<const ObjectLight> lights, const LitThing& thing, float strength, bool brakes, LightKinds on = ALL_LAMPS);

// Its signals that are on, one bit for each LightKind. They are seen by day too. `darkness`: see below.
void addSignals(std::vector<Light>& to, std::span<const ObjectLight> lights, const LitThing& thing, float darkness, LightKinds on);

// Its blinkers if they are on, by day too. `lights`: from RunningLights::at(), which leaves out those that are dark now.
void addBlinkers(std::vector<Light>& to, std::span<const ObjectLight> lights, const LitThing& thing, float darkness, LightKinds on = ALL_LIGHTS);

// Which way the thing's own front is, in degrees to the left of the model's x axis: most have it there, but not all.
float frontOf(const TextId& model_id, const Model& model);

// How much lamps are needed in this light: 0 by day, 1 at night. A lightning changes nothing of it.
float darknessOf(const Sunlight& sunlight);
