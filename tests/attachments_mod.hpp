// A mod for tests, written while they run: a box as a hat and a flat one as a license plate for everybody, and a bat on the back of
// whoever leads. We ship no attachments ourselves, so there are no files of models here.
#pragma once

#include <cstdint>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <string>

namespace attachments_mod {

template <typename T>
void put(std::string& out, T value) {
    char bytes[sizeof(T)];
    std::memcpy(bytes, &value, sizeof(T));
    out.append(bytes, sizeof(T));
}
inline void putBig(std::string& out, std::uint32_t value) {
    for (int shift = 24; shift >= 0; shift -= 8) {
        out += static_cast<char>(value >> shift & 255);
    }
}

// White with a blue edge, and red in the corner that has to be at the upper left. The data aren't packed.
inline std::string plateAsPng() {
    constexpr int WIDTH = 32, HEIGHT = 16;
    std::string rows;
    for (int y = 0; y < HEIGHT; y++) {
        rows += '\0';
        for (int x = 0; x < WIDTH; x++) {
            const bool is_edge = x == 0 || y == 0 || x == WIDTH - 1 || y == HEIGHT - 1;
            rows += x < 8 && y < 6 ? std::string("\xC8\x28\x28") : is_edge ? std::string("\x1C\x2C\x78") : std::string("\xEC\xEC\xE2");
        }
    }
    std::uint32_t a = 1, b = 0;
    for (const char byte : rows) {
        a = (a + static_cast<std::uint8_t>(byte)) % 65521;
        b = (b + a) % 65521;
    }
    std::string data = "\x78\x01\x01";
    put(data, static_cast<std::uint16_t>(rows.size()));
    put(data, static_cast<std::uint16_t>(~rows.size()));
    data += rows;
    putBig(data, b << 16 | a);

    std::string file = "\x89PNG\r\n\x1A\n";
    const auto add = [&](const std::string& kind, const std::string& content) {
        std::uint32_t sum = 0xFFFFFFFF;
        for (const char byte : kind + content) {
            sum ^= static_cast<std::uint8_t>(byte);
            for (int bit = 0; bit < 8; bit++) {
                sum = sum >> 1 ^ (sum & 1 ? 0xEDB88320 : 0);
            }
        }
        putBig(file, static_cast<std::uint32_t>(content.size()));
        file += kind + content;
        putBig(file, ~sum);
    };
    std::string size;
    putBig(size, WIDTH);
    putBig(size, HEIGHT);
    add("IHDR", size + std::string("\x08\x02\0\0\0", 5));
    add("IDAT", data);
    add("IEND", "");
    return file;
}

// A .glb with one box: in metres, y up, its front along z. In one grey or, with a PNG, with that on each side.
inline std::string boxAsGlb(float width, float height, float depth, float lowest, const std::string& png = "") {
    const float half[] = {width / 2, height / 2, depth / 2};
    std::string places, on_picture, indices;
    for (int side = 0; side < 6; side++) {
        const int out = side / 2, across = (out + 1) % 3, up = (out + 2) % 3;
        for (int corner = 0; corner < 4; corner++) {
            const bool is_right = corner == 1 || corner == 2, is_above = corner >= 2;
            float place[3];
            place[out] = side % 2 == 0 ? half[out] : -half[out];
            place[across] = is_right ? half[across] : -half[across];
            place[up] = is_above ? half[up] : -half[up];
            place[1] += lowest + half[1];
            for (const float value : place) {
                put(places, value);
            }
            put(on_picture, is_right ? 1.0f : 0.0f);
            put(on_picture, is_above ? 0.0f : 1.0f);
        }
        for (const int corner : {0, 1, 2, 0, 2, 3}) {  // counterclockwise, seen from outside
            put(indices, static_cast<std::uint16_t>(4 * side + (side % 2 == 0 ? corner : 3 - corner)));
        }
    }
    std::string bin = places + on_picture + indices + png;
    std::string json = std::format(
        R"({{"asset":{{"version":"2.0"}},"scene":0,"scenes":[{{"nodes":[0]}}],"nodes":[{{"mesh":0}}],"meshes":[{{"primitives":[{{"attributes":{{"POSITION":0,"TEXCOORD_0":1}},"indices":2,"material":0}}]}}],)"
        R"("materials":[{{"pbrMetallicRoughness":{{{}}}}}],{}"accessors":[{{"bufferView":0,"componentType":5126,"count":24,"type":"VEC3"}},{{"bufferView":1,"componentType":5126,"count":24,"type":"VEC2"}},)"
        R"({{"bufferView":2,"componentType":5123,"count":36,"type":"SCALAR"}}],"bufferViews":[{{"buffer":0,"byteLength":{}}},{{"buffer":0,"byteOffset":{},"byteLength":{}}},{{"buffer":0,"byteOffset":{},"byteLength":{}}}{}],)"
        R"("buffers":[{{"byteLength":{}}}]}})",
        png.empty() ? R"("baseColorFactor":[0.03,0.02,0.04,1])" : R"("baseColorTexture":{"index":0})", png.empty() ? "" : R"("textures":[{"source":0}],"images":[{"mimeType":"image/png","bufferView":3}],)",
        places.size(), places.size(), on_picture.size(), places.size() + on_picture.size(), indices.size(),
        png.empty() ? "" : std::format(R"(,{{"buffer":0,"byteOffset":{},"byteLength":{}}})", bin.size() - png.size(), png.size()), bin.size());
    json.resize((json.size() + 3) / 4 * 4, ' ');
    bin.resize((bin.size() + 3) / 4 * 4);
    std::string file = "glTF";
    put<std::uint32_t>(file, 2);
    put(file, static_cast<std::uint32_t>(12 + 8 + json.size() + 8 + bin.size()));
    put(file, static_cast<std::uint32_t>(json.size()));
    file += "JSON" + json;
    put(file, static_cast<std::uint32_t>(bin.size()));
    file += std::string("BIN\0", 4) + bin;
    return file;
}

inline std::string hat() { return boxAsGlb(0.24f, 0.2f, 0.24f, -0.04f); }
inline std::string plate() { return boxAsGlb(0.22f, 0.11f, 0.006f, -0.055f, plateAsPng()); }

constexpr const char* SCRIPT = R"(
content.addAttachment("test_attachments:hat", { model = "test_attachments:model_hat", on = AttachTo.RIDER, place = "head", for_everybody = true })
content.addAttachment("test_attachments:plate", {
    model = "test_attachments:model_plate", on = AttachTo.BIKE, place = "plate", position = { z = -0.03 }, for_everybody = true,
})
local BAT = "test_attachments:bat"
content.addAttachment(BAT, {
    model = "base:model_weapon_baseball_bat", on = AttachTo.RIDER, place = "back",
    position = { x = 0.05, y = -0.13, z = -0.18 }, turn = { y = -55, z = 90 },
})
events.onStep(function()
    for _, rider in ipairs(race.riders()) do
        if rider.place() == 1 then rider.attach(BAT) else rider.detach(BAT) end
    end
end)
)";

// Into the folder `mods`, as "test_attachments".
inline void write(const std::filesystem::path& mods) {
    const std::filesystem::path folder = mods / "test_attachments";
    std::filesystem::create_directories(folder / "models");
    std::ofstream(folder / "mod.json") << R"({ "id": "test_attachments", "version": 1, "name": "Attachments for tests", "kind": "gameplay", "needs": ["base"] })";
    std::ofstream(folder / "main.lua") << SCRIPT;
    std::ofstream(folder / "models/model_hat.glb", std::ios::binary) << hat();
    std::ofstream(folder / "models/model_plate.glb", std::ios::binary) << plate();
}

}  // namespace attachments_mod
