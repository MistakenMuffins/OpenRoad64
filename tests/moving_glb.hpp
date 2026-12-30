// Models with parts and animations for tests, written while they run.
//
//     const std::string mill = movingGlb({{"tower", -1, {}, 1}, {"blades", 0, {0, 3, 0}, 1}}, "blades");
#pragma once

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <format>
#include <string>
#include <string_view>
#include <vector>

struct TestNode {
    std::string name;
    int parent = -1;
    float at[3] = {0, 0, 0};  // from its parent, as the file has it: left, up, ahead
    float size = 0;           // of its triangle; 0: it has none
    std::string more = "";    // more of its description, such as ,"extras":{"speed":30}
};

// `moving`: this node turns by a quarter to the side (around the file's y, which is up) and back in one second. Empty: none does.
// Each node has a track that keeps it as it is besides, as Blender writes them.
inline std::string movingGlb(const std::vector<TestNode>& nodes, std::string_view moving, std::string_view material = "paint") {
    std::string bin, views, accessors, json_nodes, meshes, samplers, channels, roots;
    const auto add = [&](const std::vector<float>& values, const char* type, int each, const std::string& more = "") {
        const std::size_t at = bin.size();
        bin.resize(at + values.size() * sizeof(float));
        std::memcpy(bin.data() + at, values.data(), values.size() * sizeof(float));
        const std::size_t number = static_cast<std::size_t>(std::count(views.begin(), views.end(), '{'));
        views += std::format("{}{{\"buffer\":0,\"byteOffset\":{},\"byteLength\":{}}}", views.empty() ? "" : ",", at, values.size() * sizeof(float));
        accessors += std::format("{}{{\"bufferView\":{},\"componentType\":5126,\"count\":{},\"type\":\"{}\"{}}}", accessors.empty() ? "" : ",", number,
                                 values.size() / static_cast<std::size_t>(each), type, more);
        return number;
    };
    const auto listed = [](std::string& list, const std::string& text) { list += (list.empty() ? "" : ",") + text; };
    const std::size_t times = add({0, 0.5f, 1}, "SCALAR", 1, ",\"min\":[0],\"max\":[1]");
    int mesh_count = 0, sampler_count = 0;
    for (std::size_t i = 0; i < nodes.size(); i++) {
        const TestNode& node = nodes[i];
        std::string children;
        for (std::size_t child = 0; child < nodes.size(); child++) {
            if (nodes[child].parent == static_cast<int>(i)) {
                listed(children, std::to_string(child));
            }
        }
        std::string text = std::format("{{\"name\":\"{}\",\"translation\":[{},{},{}]", node.name, node.at[0], node.at[1], node.at[2]);
        text += children.empty() ? "" : ",\"children\":[" + children + "]";
        if (node.size > 0) {
            const std::size_t places = add({0, 0, 0, node.size, 0, 0, 0, node.size, 0}, "VEC3", 3, std::format(",\"min\":[0,0,0],\"max\":[{0},{0},0]", node.size));
            listed(meshes, std::format("{{\"primitives\":[{{\"attributes\":{{\"POSITION\":{}}},\"material\":0}}]}}", places));
            text += std::format(",\"mesh\":{}", mesh_count++);
        }
        listed(json_nodes, text + node.more + "}");
        if (node.parent < 0) {
            listed(roots, std::to_string(i));
        }
        if (!moving.empty()) {
            const float half = node.name == moving ? 0.70710678f : 0;
            const float cosine = node.name == moving ? 0.70710678f : 1;
            const std::size_t turns = add({0, 0, 0, 1, 0, half, 0, cosine, 0, 0, 0, 1}, "VEC4", 4);
            listed(samplers, std::format("{{\"input\":{},\"output\":{}}}", times, turns));
            listed(channels, std::format("{{\"sampler\":{},\"target\":{{\"node\":{},\"path\":\"rotation\"}}}}", sampler_count++, i));
        }
    }
    std::string json = std::format("{{\"asset\":{{\"version\":\"2.0\"}},\"scene\":0,\"scenes\":[{{\"nodes\":[{}]}}],\"nodes\":[{}],", roots, json_nodes);
    json += meshes.empty() ? "" : "\"meshes\":[" + meshes + "],";
    json += channels.empty() ? "" : std::format("\"animations\":[{{\"name\":\"move\",\"samplers\":[{}],\"channels\":[{}]}}],", samplers, channels);
    json += std::format("\"materials\":[{{\"name\":\"{}\"}}],\"accessors\":[{}],\"bufferViews\":[{}],\"buffers\":[{{\"byteLength\":{}}}]}}", material, accessors, views, bin.size());
    json.resize((json.size() + 3) / 4 * 4, ' ');
    std::string file = "glTF";
    const auto put = [&file](std::size_t value) {
        const auto number = static_cast<std::uint32_t>(value);
        file.append(reinterpret_cast<const char*>(&number), sizeof number);
    };
    put(2);
    put(12 + 8 + json.size() + 8 + bin.size());
    put(json.size());
    file += "JSON" + json;
    put(bin.size());
    return file + std::string("BIN\0", 4) + bin;
}
