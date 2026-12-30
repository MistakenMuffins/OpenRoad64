// Named places on bikes and riders: where a hat, a license plate or a bat on the back goes, and where its lamps
// are. They are worked out from the model itself, by one rule for all bikes and one for all riders, so a mod's own bike has
// them too.
//
//     const std::vector<ModelPlace> places = placesOf(id, model, world.content.attachments.places);
//     if (const ModelPlace* plate = findPlace(places, "plate")) { ... placeNow(*plate, model.levels.front(), poses, instance) ... }
//
// placeNow(), which knows how the bike or rider moves, is in animation/pose.hpp.
//
// Every place has axes of its own. x points away from the bike or rider, to where the front of a thing there looks, and
// z up: a plate behind the bike looks back, a mask on the face ahead. On top of something, such as the head or the tank,
// x points ahead. All of this for somebody who sits on his bike; from there on a place moves with its bone.
#pragma once

#include <array>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "game/attachments.hpp"
#include "joints.hpp"
#include "model.hpp"

struct ModelPlace {
    std::string name;
    int bone = 0;    // of the best level of detail, with which it moves
    Vec3f position;  // from the bone, in metres
    Quat rotation;
};

// What a bike or a rider has, unless its model is so odd that it can't be found. There is no place for the exhaust: nothing
// in the original's models tells it from the rest.
constexpr std::array<std::string_view, 8> BIKE_PLACES = {"plate", "front", "tank", "seat", "left_side", "right_side", "front_wheel", "rear_wheel"};
constexpr std::array<std::string_view, 15> RIDER_PLACES = {"head",       "face",      "chest",      "back",      "belt",
                                                           "left_hip",   "right_hip", "left_shoulder", "right_shoulder", "left_hand",
                                                           "right_hand", "left_knee", "right_knee", "left_foot", "right_foot"};

// The bones of riders, in DetailLevel::bones. The original has no names for them: these follow from what hangs on each, and
// from the decomp's table of which are mirrored (s_mirror_bones in src/gfx/anim.c, which counts without the first one).
enum RiderBone : int {
    BONE_TORSO = 1,
    BONE_LEFT_UPPER_ARM,
    BONE_LEFT_FOREARM,  // with the hand
    BONE_RIGHT_UPPER_ARM,
    BONE_RIGHT_FOREARM,
    BONE_NECK,
    BONE_HEAD,
    BONE_LEFT_THIGH,
    BONE_LEFT_LOWER_LEG,  // with the foot
    BONE_RIGHT_THIGH,
    BONE_RIGHT_LOWER_LEG,
};

// How they are called in the files of mods, in the same order.
constexpr std::array<std::string_view, 11> RIDER_BONE_NAMES = {"torso", "left_upper_arm", "left_forearm", "right_upper_arm", "right_forearm", "neck",
                                                               "head",  "left_thigh",     "left_lower_leg", "right_thigh",   "right_lower_leg"};

// The game's own, told from others by their names.
bool isBikeModel(const TextId& id);
bool isRiderModel(const TextId& id);
// How whoever has this body moves: riders and people of the game. Nothing for all else, and for the riders of the menus, who only pose there.
std::optional<FigureKind> figureOfModel(const TextId& id);

// All places of a bike or rider, with what mods have changed about them. None for other models.
std::vector<ModelPlace> placesOf(const TextId& id, const Model& model, std::span<const PlaceChange> changes = {});

std::vector<ModelPlace> findBikePlaces(const Model& bike);
// None if it doesn't have the bones above.
std::vector<ModelPlace> findRiderPlaces(const Model& rider);

struct ModelHit {
    float distance = 0;  // from where the ray starts, in metres
    const ModelPart* part = nullptr;
    float u = 0, v = 0;  // in the part's texture
};
// Every triangle of the model at rest that a ray goes through, the nearest first. `direction`: length 1.
std::vector<ModelHit> hitsOf(const Model& model, const Vec3f& from, const Vec3f& direction);

// Where a ray meets the model at rest first, in the model's own metres. Nothing if it goes past. `direction`: length 1.
std::optional<Vec3f> meetModel(const Model& model, const Vec3f& from, const Vec3f& direction);

const ModelPlace* findPlace(std::span<const ModelPlace> places, std::string_view name);

// Moved and turned along the place's own axes, as in AttachmentKind.
ModelPlace moved(ModelPlace place, const Vec3f& position, const Vec3f& turn);
