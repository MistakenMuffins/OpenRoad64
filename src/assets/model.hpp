// Models: triangles on a skeleton, in up to three levels of detail. Lengths are in metres; z is up.
#pragma once

#include <cstdint>
#include <functional>
#include <vector>

#include "core/text_id.hpp"
#include "game/core/vec.hpp"
#include "texture.hpp"

struct Vertex {
    Vec3f position;  // from its bone
    Vec3f normal;    // length 1, outwards. The original never uses it: its models have no shading
    // 0 to 1 is once across the texture, from its top left corner; it goes on below 0 and above 1.
    float u = 0, v = 0;
};

// A turn: the axis times the sine of half the angle, then the cosine of half the angle.
struct Quat {
    float x = 0, y = 0, z = 0, w = 1;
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

struct Model {
    std::vector<DetailLevel> levels;  // the best first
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
