// The files in the program's folder objects, one for each bike, vehicle, street lamp and whatever else stands beside the roads:
// objects/bike_dumoto_500.json has all that makes this bike what it is, such as its speed, its bones and its lights. The program
// writes them from the player's ROM when they aren't there. Then they count: what somebody changes in them is so in the game
// from its next start on.
//
// Online everybody needs the same ones, except for bones and lights, which are only looks.
#pragma once

#include <span>
#include <string>
#include <vector>

#include "assets/assets.hpp"
#include "core/json.hpp"
#include "worlds/added_world.hpp"

std::string objectFolder();  // beside the program

// Everything that has a file, but for the bikes: by its model, "base:model_car_taxi". No animals and plants.
enum class ObjectSort { VEHICLE, STREET_LAMP, OTHER };
struct WorldObject {
    TextId id;
    ObjectSort sort = ObjectSort::OTHER;
};
std::vector<WorldObject> worldObjects(const Assets& assets);

std::string objectFileName(const TextId& id);  // "car_taxi.json"

// Writes the files that are missing and takes over what the others say. A wrong value is left out, and the log says so.
void useObjectFiles(Assets& assets, const std::string& folder);

// The same two entries of another file: of a mod's world.json, for its own models. `where` names it in the log.
// Of the models that these worlds bring along, by the model.
ObjectLights lightsOfWorlds(std::span<const ModWorld> worlds);
std::vector<ObjectLight> lightsIn(const Json& entry, const std::string& where, bool is_on_bike = false);
bool ignoresLight(const Json& entry);

// The windows of a wall, or of another texture. They have a file of their own, "texture_b_apartment.json".
bool saveWindows(const std::string& folder, const TextId& texture, const TextureWindows& windows);

// Only these two, everything else in the file stays. False if it can't be done; the log says why.
bool saveObjectLook(const std::string& folder, const TextId& id, std::span<const ObjectLight> lights, bool ignores_light);
