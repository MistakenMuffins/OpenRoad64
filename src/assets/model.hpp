// Models: triangles on a skeleton, in up to three levels of detail. Lengths are in metres; z is up.
#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "core/text_id.hpp"
#include "game/core/quat.hpp"
#include "game/core/vec.hpp"
#include "game/object_lights.hpp"
#include "texture.hpp"

struct Vertex {
    Vec3f position;  // from its bone
    Vec3f normal;    // length 1, outwards. The original never uses it: its models have no shading
    // 0 to 1 is once across the texture, from its top left corner; it goes on below 0 and above 1.
    float u = 0, v = 0;
};

// A part of the model that can move by itself, and its place in the model at rest.
struct Bone {
    static constexpr int NONE = -1;

    int parent = NONE;  // an earlier one in the list; only the first bone has none
    Vec3f position;     // from the parent
    Quat rotation;
    bool is_wheel = false;  // of a bike
};

// For people: which picture of the skin that they wear goes here.
enum class SkinPicture : std::uint8_t {
    NONE,   // not a person
    HEAD,   // also the arms and legs
    TORSO,
    FAR_AWAY,  // the whole body, for the lower levels of detail
};

// Triangles with the same bone and texture, drawn in the list's order. Only their front is drawn.
struct ModelPart {
    int bone = 0;
    TextId texture;  // names nothing for people, whose pictures come from the skin
    SkinPicture skin = SkinPicture::NONE;
    std::uint32_t first_index = 0;
    std::uint32_t index_count = 0;
};

struct DetailLevel {
    std::vector<Bone> bones;  // the first one is the whole model
    std::vector<ModelPart> parts;
    std::vector<Vertex> vertices;
    // Three for each triangle, counterclockwise when seen from the front.
    std::vector<std::uint32_t> indices;
};

// A part of a mod's model that moves over and over by itself, as in its file: a pose from its parent for each moment, at even
// distances. The first is its place at the beginning, the last at the end.
struct PartMotion {
    int bone = 0;
    float seconds = 1;  // from the first to the last
    std::vector<Vec3f> positions;
    std::vector<Quat> rotations;  // as many
};

// One of the animations in a mod's file, for things that are told which to show.
struct NamedMotion {
    std::string name;  // as in the file, but made safe: "Walk Cycle" is "walk_cycle"
    std::vector<PartMotion> motions;
};

// One that turns around its own origin, such as the blades of a windmill.
struct PartTurn {
    int bone = 0;
    Vec3f axis;       // from its parent, as its place at rest; length 1
    float speed = 0;  // radians a second
    bool with_wind = false;
};

// Where smoke, sparks and the like come out of it. What they are, race_view/emitters.hpp makes of it.
struct ModelEmitter {
    std::string name;  // of its object, for messages
    Vec3f position;    // in the model at rest
    Vec3f way = {0, 0, 1};  // that they fly; length 1
    int bone = 0;      // it moves with this one
    std::string settings;  // JSON: the object's own properties
};

// The corners of the box around a model at rest.
struct ModelBox {
    Vec3f lowest, highest;
};

struct Model {
    std::vector<DetailLevel> levels;  // the best first
    // Only models of mods have these, and only one level of detail.
    std::vector<PartMotion> motions;
    std::vector<PartTurn> turns;
    std::vector<NamedMotion> animations;  // all in the file that have a name. `motions` has what always runs
    std::vector<ObjectLight> lights;
    std::vector<ModelEmitter> emitters;
    // In degrees from its x: where the front is, if it is known. A mod's model that replaces one of the game's looks the same way.
    std::optional<float> front;

    bool movesByItself() const { return !motions.empty() || !turns.empty(); }

    // The corners of the box around the best level at rest.
    Vec3f lowest;
    Vec3f highest;
};

// Moves a point of a bone to its place in the model at rest.
Vec3f placeAtRest(const DetailLevel& level, int bone, Vec3f point);

// Sets the corners from the best level.
void measureModel(Model& model);

// Takes a texture that a model needs and tells its name. Equal ones may get the same name.
using TextureTaker = std::function<TextId(Texture)>;

// How a model in the ROM gets its textures.
enum class TextureSource : std::uint8_t {
    OWN,          // from its file
    RIDER_NEAR,   // from the skin: the torso is the last part
    RIDER_FAR,    // from the skin: one picture for everything
    WALKER_FAR,   // the same, but the pictures of pedestrians are half as large
    WALKER_NEAR,  // the same, but the better picture
    MENU_RIDER,   // its file has some, but the menus use the skin as for RIDER_NEAR
};

// The model whose tree of parts starts at `tree` in `file`. Throws DamagedData.
DetailLevel convertModel(RomBytes file, std::int64_t tree, TextureSource source, const TextureTaker& take_texture);
