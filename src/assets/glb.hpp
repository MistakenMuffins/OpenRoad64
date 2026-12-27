// Reads .glb files (binary glTF 2.0), which is how mods bring their own models: what Blender exports with its usual settings.
//
//     std::string problem;
//     std::optional<GlbModel> hat = readGlb(bytes, readPng, problem);   // problem: "the picture 'felt' is larger than ..."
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

#include "model.hpp"
#include "texture.hpp"

constexpr std::size_t MAX_GLB_CORNERS = 65'536;     // of all meshes, as often as they are used
constexpr std::size_t MAX_GLB_TRIANGLES = 65'536;
constexpr std::size_t MAX_GLB_NODES = 1'000;
constexpr std::size_t MAX_GLB_MATERIALS = 16;       // that something is drawn with
constexpr int MAX_GLB_PICTURE = 1'024;              // pixels, in either direction
constexpr std::size_t MAX_GLB_PIXELS = 4 * 1'024 * 1'024;  // of all materials together
constexpr float MAX_GLB_SIZE = 100;                 // metres from its middle

struct GlbPixels {
    int width = 0, height = 0;
    std::vector<std::uint8_t> rgba;  // row by row from the top
};
// Unpacks a PNG, whose size was already looked at. Nothing if it can't.
using PngReader = std::function<std::optional<GlbPixels>(std::span<const std::uint8_t> png)>;

struct GlbModel {
    // One level of detail with one bone. Its parts name their textures by glbTexture().
    Model model;
    std::vector<Texture> textures;
};
TextId glbTexture(std::size_t number);

// Everything is checked but what is inside the pictures, which stay white: for looking whether a file is any good.
std::optional<GlbModel> checkGlb(std::string_view file, std::string& problem);
std::optional<GlbModel> readGlb(std::string_view file, const PngReader& read_png, std::string& problem);
