// Reads .glb files (binary glTF 2.0), which is how mods bring their own models: what Blender exports with its usual settings.
//
//     std::string problem;
//     std::optional<GlbModel> hat = readGlb(bytes, readPng, problem);   // problem: "the picture 'felt' is larger than ..."
//
// All of it becomes one bone, but for what moves: whatever the file's own animations or an armature move, the objects that
// `parts` names, and the wheels of a bike. Skin that belongs to several bones goes with the one that counts most for each triangle, as the game's own
// figures are made of stiff parts too.
//
// glTF is y up and a thing's front looks along its z. Here x is ahead, y left and z up, so (x, y, z) of the file becomes
// (z, x, y). In Blender, which is z up, the front is what Numpad 1 shows: it looks along -y.
//
// Mods can come from strangers, so nothing in the file is believed: every number is checked before it is used.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "animation.hpp"
#include "model.hpp"
#include "texture.hpp"

constexpr std::size_t MAX_GLB_CORNERS = 65'536;     // of all meshes, as often as they are used
constexpr std::size_t MAX_GLB_TRIANGLES = 65'536;
constexpr std::size_t MAX_GLB_NODES = 1'000;
constexpr std::size_t MAX_GLB_BONES = 128;
constexpr std::string_view FRONT_WHEEL = "front_wheel", REAR_WHEEL = "rear_wheel";
// Objects with such names are more than a part of the picture, see "Your own models" in docs/modding.md.
constexpr std::string_view TURNING_START = "animation_", COLLISION_ENDING = "_collision", GLOW_ENDING = "glow", SPOTLIGHT_ENDING = "spotlight", BLINK_ENDING = "blink",
                           EMITTER_ENDING = "_particleemitter";
constexpr std::size_t MAX_GLB_EMITTERS = 16;
constexpr float MAX_GLB_TURN = 3600;                // degrees a second
constexpr float MAX_GLB_SECONDS = 60;               // of one animation
constexpr std::size_t MAX_GLB_MATERIALS = 16;       // that something is drawn with
constexpr int MAX_GLB_PICTURE = 1'024;              // pixels, in either direction
constexpr std::size_t MAX_GLB_PIXELS = 4 * 1'024 * 1'024;  // of all materials together
constexpr float MAX_GLB_SIZE = 100;                 // metres from its middle

// What a file may have at most. Those above are for a thing, of which many can be there; the ground of a whole map is only
// there once, see worlds/mod_map.hpp.
struct GlbLimits {
    std::size_t corners = MAX_GLB_CORNERS;
    std::size_t triangles = MAX_GLB_TRIANGLES;
    std::size_t nodes = MAX_GLB_NODES;
    std::size_t materials = MAX_GLB_MATERIALS;
    std::size_t pixels = MAX_GLB_PIXELS;
    std::size_t description = 1024 * 1024;  // bytes of its JSON
    float size = MAX_GLB_SIZE;
    bool has_colors = false;  // whether GlbModel::colors is wanted
    bool knows_names = true;  // such as COLLISION_ENDING
};
constexpr GlbLimits GROUND_LIMITS = {2'000'000, 2'000'000, 20'000, 1'000, 64 * 1'024 * 1'024, 32 * 1024 * 1024, 31'000, true, false};

struct GlbPixels {
    int width = 0, height = 0;
    std::vector<std::uint8_t> rgba;  // row by row from the top
};
// Unpacks a PNG, whose size was already looked at. Nothing if it can't.
using PngReader = std::function<std::optional<GlbPixels>(std::span<const std::uint8_t> png)>;

// Whether one from a stranger can be unpacked without harm: at most MAX_GLB_PICTURE wide and high, and nothing hidden in it.
// Else `problem` says why not.
bool isSafePng(std::span<const std::uint8_t> png, const std::string& name, std::string& problem);

// An upright box, in the model's own directions.
struct GlbBox {
    Vec3f lowest, highest;
};

struct GlbModel {
    // One level of detail. Its parts name their textures by glbTexture().
    Model model;
    std::vector<Texture> textures;
    std::vector<std::string> materials;   // the names of the materials that these are of
    std::vector<std::string> bone_names;  // of its bones; the first one, which is the whole model, has none
    std::vector<std::uint8_t> colors;     // red, green, blue and alpha of each corner. Empty if none were wanted or it has none
    std::optional<GlbBox> collision;      // around the objects that say what one crashes into, which aren't in the model
};
TextId glbTexture(std::size_t number);

// Everything is checked but what is inside the pictures, which stay white: for looking whether a file is any good.
std::optional<GlbModel> checkGlb(std::string_view file, std::string& problem, std::span<const std::string> parts = {}, const GlbLimits& limits = {});
std::optional<GlbModel> readGlb(std::string_view file, const PngReader& read_png, std::string& problem, std::span<const std::string> parts = {}, const GlbLimits& limits = {});

// What an animation is for: the game's own skeleton, at rest, with a name for each bone after the first one.
struct Skeleton {
    const DetailLevel* level = nullptr;  // null: the file is only checked, and one gets to know how long it takes
    std::span<const std::string_view> names;
};
// The movement of a rider or another person. The file's bones can lie in any direction: only how they move from their rest counts.
// Of several animations in the file it takes the one called `name`, or else the first one that moves somebody.
std::optional<Animation> readGlbAnimation(std::string_view file, const Skeleton& skeleton, std::string_view name, std::string& problem);
