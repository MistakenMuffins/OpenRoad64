// The reader of .glb files, without a ROM: right files, wrong ones, and thousands of damaged ones.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <format>
#include <string>
#include <vector>

#include "../check_test.hpp"
#include "../moving_glb.hpp"
#include "assets/fit_model.hpp"
#include "assets/model_places.hpp"
#include "assets/glb.hpp"
#include "assets/inflated_size.hpp"
#include "game/core/random.hpp"

namespace {

using Bytes = std::vector<std::uint8_t>;

// --- Putting files together ---

template <typename T>
void put(std::string& out, T value) {
    char bytes[sizeof(T)];
    std::memcpy(bytes, &value, sizeof(T));
    out.append(bytes, sizeof(T));
}
void putBig(std::string& out, std::uint32_t value) {
    for (int shift = 24; shift >= 0; shift -= 8) {
        out += static_cast<char>(value >> shift & 255);
    }
}

std::string glb(std::string json, std::string bin) {
    json.resize((json.size() + 3) / 4 * 4, ' ');
    bin.resize((bin.size() + 3) / 4 * 4);
    std::string file = "glTF";
    put<std::uint32_t>(file, 2);
    put<std::uint32_t>(file, static_cast<std::uint32_t>(12 + 8 + json.size() + 8 + bin.size()));
    put<std::uint32_t>(file, static_cast<std::uint32_t>(json.size()));
    file += "JSON" + json;
    put<std::uint32_t>(file, static_cast<std::uint32_t>(bin.size()));
    file += std::string("BIN\0", 4) + bin;
    return file;
}

// A PNG whose data aren't packed at all. The reader doesn't look at the sums that belong to it.
std::string png(std::uint32_t width, std::uint32_t height, std::size_t data_size) {
    std::string file = "\x89PNG\r\n\x1A\n";
    putBig(file, 13);
    file += "IHDR";
    putBig(file, width);
    putBig(file, height);
    file += std::string("\x08\x06\0\0\0", 5);
    putBig(file, 0);
    std::string data = "\x78\x01";
    data += '\x01';
    put<std::uint16_t>(data, static_cast<std::uint16_t>(data_size));
    put<std::uint16_t>(data, static_cast<std::uint16_t>(~data_size));
    data += std::string(data_size, '\x7F');
    putBig(file, static_cast<std::uint32_t>(data.size()));
    file += "IDAT" + data;
    putBig(file, 0);
    putBig(file, 0);
    file += "IEND";
    putBig(file, 0);
    return file;
}

// With one more part behind the PNG's start or, with `at_end`, before its end.
std::string pngWith(std::string file, std::string_view kind, const std::string& data, bool at_end) {
    constexpr std::size_t START = 8 + 25, END = 12;
    std::string part;
    putBig(part, static_cast<std::uint32_t>(data.size()));
    part += std::string(kind) + data;
    putBig(part, 0);
    return file.insert(at_end ? file.size() - END : START, part);
}

// One triangle and a picture. Each part of the description can be given another text.
struct Example {
    std::string scene = R"("scene":0,"scenes":[{"nodes":[0]}])";
    std::string nodes = R"([{"mesh":0}])";
    std::string attributes = R"({"POSITION":0,"TEXCOORD_0":1})";
    std::string more = "";  // for the triangles
    std::string materials = R"([{"pbrMetallicRoughness":{"baseColorTexture":{"index":0}}}])";
    std::string indices = R"({"bufferView":2,"componentType":5123,"count":3,"type":"SCALAR"})";
    std::string positions = R"({"bufferView":0,"componentType":5126,"count":3,"type":"VEC3"})";
    std::string images = R"([{"name":"felt","bufferView":3}])";
    std::string rest = "";
    std::string picture = png(2, 2, 18);
    std::uint8_t index_bytes = 2;
    std::size_t floats_before = 9;  // with more than these 9 there are zeros behind them

    std::string file() const {
        std::string bin;
        for (const float value : {1.0f, 2.0f, 3.0f, /**/ 2.0f, 2.0f, 3.0f, /**/ 1.0f, 4.0f, 3.0f}) {
            put(bin, value);
        }
        bin.resize(floats_before * sizeof(float));
        const std::size_t places_size = bin.size();
        for (const float value : {0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.5f}) {
            put(bin, value);
        }
        const std::size_t indices_at = bin.size();
        for (const int index : {0, 1, 2}) {
            bin += static_cast<char>(index);
            bin.append(index_bytes - 1u, '\0');
        }
        bin.resize((bin.size() + 3) / 4 * 4);
        const std::size_t picture_at = bin.size();
        bin += picture;
        const std::string json = std::format(
            R"({{"asset":{{"version":"2.0"}},{},"nodes":{},"meshes":[{{"name":"cap","primitives":[{{"attributes":{},"indices":2,"material":0{}}}]}}],)"
            R"("materials":{},"textures":[{{"source":0}}],"images":{},"accessors":[{},{{"bufferView":1,"componentType":5126,"count":3,"type":"VEC2"}},{}],)"
            R"("bufferViews":[{{"buffer":0,"byteLength":{}}},{{"buffer":0,"byteOffset":{},"byteLength":24}},{{"buffer":0,"byteOffset":{},"byteLength":{}}},{{"buffer":0,"byteOffset":{},"byteLength":{}}}],"buffers":[{{"byteLength":{}}}]{}}})",
            scene, nodes, attributes, more, materials, images, positions, indices, places_size, places_size, indices_at, picture_at - indices_at, picture_at, picture.size(), bin.size(), rest);
        return glb(json, bin);
    }
};

// Instead of a real one: as large as the PNG says, half of it can be seen through.
std::optional<GlbPixels> pretendToRead(std::span<const std::uint8_t> png) {
    GlbPixels pixels = {png[19] | png[18] << 8, png[23] | png[22] << 8, {}};
    for (int i = 0; i < pixels.width * pixels.height; i++) {
        pixels.rgba.insert(pixels.rgba.end(), {255, 128, 0, static_cast<std::uint8_t>(i % 2 == 0 ? 100 : 200)});
    }
    return pixels;
}

std::optional<GlbModel> read(const Example& example) {
    std::string problem;
    std::optional<GlbModel> model = readGlb(example.file(), pretendToRead, problem);
    if (!model) {
        std::printf("      %s\n", problem.c_str());
    }
    return model;
}
bool isAt(const Vec3f& a, const Vec3f& b) { return RR_vec3Distance(a, b) < 1e-4f; }

// Which way the first triangle looks, by the order of its corners.
Vec3f front(const DetailLevel& level) {
    const auto corner = [&](std::size_t i) { return level.vertices[level.indices[i]].position; };
    Vec3f normal = RR_vec3Cross(RR_vec3Sub(corner(1), corner(0)), RR_vec3Sub(corner(2), corner(0)));
    RR_vec3Normalize(normal);
    return normal;
}

void testGoodFile() {
    const std::optional<GlbModel> read_model = read({});
    expect(read_model && read_model->model.levels.size() == 1 && read_model->model.levels[0].bones.size() == 1, "a file with one triangle is read");
    if (!read_model) {
        return;
    }
    const DetailLevel& level = read_model->model.levels[0];
    expect(level.vertices.size() == 3 && isAt(level.vertices[0].position, {3, 1, 2}), "z of the file is ahead, x left and y up");
    expect(isAt(front(level), {1, 0, 0}) && isAt(level.vertices[0].normal, {1, 0, 0}), "what looks along z in the file looks ahead");
    expect(level.vertices[1].u == 1 && level.vertices[2].v == 0.5f, "the places on the picture are kept");
    expect(isAt(read_model->model.lowest, {3, 1, 2}) && isAt(read_model->model.highest, {3, 2, 4}), "it is measured");
    const Texture& texture = read_model->textures[0];
    expect(level.parts.size() == 1 && level.parts[0].texture == glbTexture(0) && texture.width == 2 && texture.pixels.size() == 16 && texture.draw_mode == DrawMode::SOLID && texture.pixels[3] == 255,
           "its picture comes along, and is solid whatever its alpha says");
}

// Parts of their own, animations, and what replaces one of the game's.
void testMovingFiles() {
    std::string problem;
    const std::vector<TestNode> mill = {{"tower", -1, {0, 0, 0}, 1}, {"blades", 0, {0, 3, 0}, 1}};
    const std::optional<GlbModel> still = readGlb(movingGlb(mill, ""), pretendToRead, problem);
    expect(still && still->model.levels[0].bones.size() == 1 && !still->model.movesByItself(), "what never moves is one piece");
    const std::vector<std::string> blades = {"blades"};
    const std::optional<GlbModel> apart = readGlb(movingGlb(mill, ""), pretendToRead, problem, blades);
    expect(apart && apart->model.levels[0].bones.size() == 2 && isAt(apart->model.levels[0].bones[1].position, {0, 0, 3}) && apart->bone_names[1] == "blades", "a part that is asked for stays apart");
    expect(apart && still && isAt(apart->model.highest, still->model.highest), "and is where it was");
    const std::optional<GlbModel> moving = readGlb(movingGlb(mill, "blades"), pretendToRead, problem);
    expect(moving && moving->model.motions.size() == 1 && moving->model.movesByItself() && moving->model.motions[0].seconds == 1, "an animated object is a part that moves");

    std::vector<TestNode> body;
    for (const std::string_view name : RIDER_BONE_NAMES) {
        body.push_back({std::string(name), body.empty() ? -1 : 0, {0, 1, 0}, 0});
    }
    DetailLevel skeleton;
    skeleton.bones.resize(RIDER_BONE_NAMES.size() + 1);
    for (std::size_t bone = 1; bone < skeleton.bones.size(); bone++) {
        skeleton.bones[bone].parent = bone == 1 ? 0 : 1;
        skeleton.bones[bone].position = {0, 0, 1};
        skeleton.bones[bone].rotation = {0, 0, 0, 1};
    }
    skeleton.bones[0].rotation = {0, 0, 0, 1};
    const std::string fist = movingGlb(body, "right_forearm");
    const std::optional<Animation> animation = readGlbAnimation(fist, {&skeleton, RIDER_BONE_NAMES}, "", problem);
    expect(problem.empty(), "an animation of a rider");
    expect(animation && animation->tracks.size() == RIDER_BONE_NAMES.size() && animation->seconds == 1 && std::ranges::count(animation->moves, true) == 1 &&
               animation->moves[BONE_RIGHT_FOREARM - 1],
           "only the bone that moves counts, although all have keys");
    // One long list of keys that many movements use: a small file, but 16 GB when it is read.
    std::string long_list;
    constexpr int KEYS = 100'000;
    for (int i = 0; i < KEYS; i++) {
        put(long_list, static_cast<float>(i) / KEYS);
    }
    for (int i = 0; i < KEYS; i++) {
        for (const float value : {0.0f, 0.0f, 0.0f, 1.0f}) {
            put(long_list, value);
        }
    }
    std::string channels;
    for (int i = 0; i < 7000; i++) {
        channels += (i > 0 ? "," : "") + std::string(R"({"sampler":0,"target":{"node":0,"path":"rotation"}})");
    }
    const std::string heavy = std::format(
        R"({{"asset":{{"version":"2.0"}},"scene":0,"scenes":[{{"nodes":[0]}}],"nodes":[{{"name":"torso"}}],"animations":[{{"samplers":[{{"input":0,"output":1}}],"channels":[{}]}}],)"
        R"("accessors":[{{"bufferView":0,"componentType":5126,"count":{},"type":"SCALAR"}},{{"bufferView":1,"componentType":5126,"count":{},"type":"VEC4"}}],)"
        R"("bufferViews":[{{"buffer":0,"byteLength":{}}},{{"buffer":0,"byteOffset":{},"byteLength":{}}}],"buffers":[{{"byteLength":{}}}]}})",
        channels, KEYS, KEYS, KEYS * 4, KEYS * 4, KEYS * 16, KEYS * 20);
    expect(!readGlbAnimation(glb(heavy, long_list), {nullptr, RIDER_BONE_NAMES}, "", problem) && problem.find("too many keys") != std::string::npos, "a small file with a mountain of keys is refused");
    const std::optional<Animation> checked = readGlbAnimation(fist, {nullptr, RIDER_BONE_NAMES}, "", problem);
    expect(checked && checked->seconds == 1, "it can be checked without a body");
    expect(!readGlbAnimation(movingGlb({{"box", -1, {}, 1}}, "box"), {nullptr, RIDER_BONE_NAMES}, "", problem) && !problem.empty(), "one that moves none of his bones is refused");

    const std::vector<TestNode> man = {{"torso", -1, {0, 1, 0}, 1}, {"head", 0, {0, 1, 0}, 1}, {"hat", 1, {0, 1, 0}, 1}};
    std::optional<GlbModel> rider = readGlb(movingGlb(man, ""), pretendToRead, problem, std::vector<std::string>{RIDER_BONE_NAMES.begin(), RIDER_BONE_NAMES.end()});
    expect(rider.has_value(), "a rider is read");
    if (rider) {
        const Vec3f highest = rider->model.highest;
        fitToSkeleton(*rider, skeleton, RIDER_BONE_NAMES, BONE_TORSO);
        const DetailLevel& level = rider->model.levels[0];
        const auto on = [&](int bone) { return std::ranges::any_of(level.parts, [bone](const ModelPart& part) { return part.bone == bone; }); };
        expect(level.bones.size() == skeleton.bones.size() && on(BONE_TORSO) && on(BONE_HEAD) && isAt(rider->model.highest, highest), "it gets the game's bones and stays as it was");
    }

    Model original;
    original.levels.push_back({});
    original.levels[0].bones = {skeleton.bones[0]};
    for (const Vec3f& corner : {Vec3f{10, 20, 5}, Vec3f{14, 20, 5}, Vec3f{10, 22, 7}}) {
        Vertex vertex = {};
        vertex.position = corner;
        original.levels[0].indices.push_back(static_cast<std::uint16_t>(original.levels[0].vertices.size()));
        original.levels[0].vertices.push_back(vertex);
    }
    ModelPart part;
    part.first_index = 0;
    part.index_count = 3;
    original.levels[0].parts.push_back(part);
    measureModel(original);
    Model own = readGlb(movingGlb({{"box", -1, {0, 0, 0}, 1}}, ""), pretendToRead, problem)->model;
    standLike(own, original, 90, true);
    expect(isAt(own.levels[0].bones[0].position, {12, 21, 5}) && own.front == 90.0f && std::abs(own.lowest.x - 11) < 1e-4f, "one in its place stands and looks like the original");
}

void testNames() {
    std::string problem;
    const std::vector<TestNode> mill = {{"tower", -1, {0, 0, 0}, 1}, {"animation_blades", 0, {0, 3, 0}, 1}, {"tower_collision.001", 0, {1, 0.5f, 0}, 2}};
    const std::optional<GlbModel> read = checkGlb(movingGlb(mill, ""), problem);
    expect(read && read->collision && isAt(read->collision->lowest, {0, 1, 0.5f}) && isAt(read->collision->highest, {0, 3, 2.5f}), "an object called _collision says what one crashes into");
    expect(read && read->model.highest.y == 1 && read->model.levels[0].vertices.size() == 6, "and nobody sees it");
    expect(read && read->model.turns.size() == 1 && read->bone_names[static_cast<std::size_t>(read->model.turns[0].bone)] == "animation_blades" && isAt(read->model.turns[0].axis, {1, 0, 0}) &&
               std::fabs(read->model.turns[0].speed - 1.5708f) < 0.001f && !read->model.turns[0].with_wind,
           "one called animation_ turns by itself");

    std::vector<TestNode> told = mill;
    told[1].more = R"(,"extras":{"speed":-180,"axis":"up","wind":1})";
    const std::optional<GlbModel> other = checkGlb(movingGlb(told, ""), problem);
    expect(other && other->model.turns.size() == 1 && isAt(other->model.turns[0].axis, {0, 0, 1}) && std::fabs(other->model.turns[0].speed + 3.14159f) < 0.001f && other->model.turns[0].with_wind,
           "as its own properties say");
    told[1].more = R"(,"extras":{"axis":[0,2,0]})";
    const std::optional<GlbModel> numbers = checkGlb(movingGlb(told, ""), problem);
    expect(numbers && isAt(numbers->model.turns[0].axis, {0, 1, 0}), "an axis can be three numbers");
    for (const char* const wrong : {R"("speed":99999)", R"("speed":"fast")", R"("axis":"sideways")", R"("axis":[0,0,0])", R"("axis":[1,2])"}) {
        told[1].more = std::format(",\"extras\":{{{}}}", wrong);
        problem.clear();
        expect(!checkGlb(movingGlb(told, ""), problem) && !problem.empty(), wrong);
    }

    const std::optional<GlbModel> animated = checkGlb(movingGlb(mill, "animation_blades"), problem);
    expect(animated && animated->model.motions.size() == 1 && animated->model.turns.empty(), "one with an animation of its own does only that");
    const std::optional<GlbModel> ground = checkGlb(movingGlb(mill, ""), problem, {}, GROUND_LIMITS);
    expect(ground && !ground->collision && ground->model.turns.empty() && ground->model.levels[0].vertices.size() == 9, "in the ground of a map these are names like any other");
    expect(!checkGlb(movingGlb({{"_collision", -1, {0, 0, 0}, 1}}, ""), problem), "there has to be something to see too");
    expect(!checkGlb(movingGlb({{"tower", -1, {0, 0, 0}, 1}, {"_collision", -1, {0, 90, 0}, 50}}, ""), problem), "and it can't be anywhere");
}

void testLightsAndEmitters() {
    std::string problem;
    // The triangle of each looks ahead (z in the file).
    const std::vector<TestNode> tower = {{"tower", -1, {0, 0, 0}, 1},           {"animation_head", 0, {0, 8, 0}, 1},      {"lamp_Spotlight", 1, {0, 0, 1}, 0.5f, R"(,"extras":{"angle":10,"reach":60,"intensity":5,"color":"#0080ff"})"},
                                         {"top_redblink", 0, {0, 9, 0}, 0.2f},  {"top_white_blink.002", 0, {0, 9, 1}, 0, R"(,"extras":{"seconds":3})"}, {"ball_glow", 0, {2, 1, 0}, 2},
                                         {"chimney_particleEmitter", 0, {0, 5, 0}, 0, R"(,"extras":{"effect":"sparks"})"}, {"afterglow", 0, {0, 0, 0}, 1}};
    const std::optional<GlbModel> read = checkGlb(movingGlb(tower, ""), problem);
    expect(read && problem.empty() && read->model.lights.size() == 4 && read->model.emitters.size() == 1, "lights and what smokes, by their names");
    if (!read || read->model.lights.size() != 4 || read->model.emitters.empty()) {
        std::printf("      %s\n", problem.c_str());
        return;
    }
    expect(read->model.levels[0].vertices.size() == 9, "nobody sees those objects, but one that is only called afterglow");
    const ObjectLight &spot = read->model.lights[0], &red = read->model.lights[1], &white = read->model.lights[2], &glow = read->model.lights[3];
    expect(spot.kind == LightKind::SPOT && isAt(spot.position, {1, 0.25f, 8.25f}) && isAt(spot.way, {1, 0, 0}) && spot.angle == 10 && spot.reach == 60 && spot.intensity == 5 && spot.color == LightColor{0, 128, 255}, "a spotlight shines the way its face looks");
    expect(spot.bone == read->model.turns.at(0).bone && red.bone == 0, "and belongs to the part that it is on");
    expect(red.kind == LightKind::BLINKER && red.color.red == 255 && red.color.green < 60 && red.blink_seconds == 1 && red.intensity == 1, "one that blinks red");
    expect(white.kind == LightKind::BLINKER && white.color == LightColor{255, 255, 255} && white.blink_seconds == 3 && isAt(white.position, {1, 0, 9}), "an empty is good for it too");
    expect(glow.kind == LightKind::GLOW && glow.glow == 2 && isAt(glow.position, {0, 3, 2}) && glow.color.isUsual(), "a glow is as large as its object");
    const ModelEmitter& emitter = read->model.emitters[0];
    expect(isAt(emitter.position, {0, 0, 5}) && isAt(emitter.way, {0, 0, 1}) && emitter.settings.find("sparks") != std::string::npos, "an empty emits along its own z axis");

    for (const char* const wrong : {R"("reach":5000)", R"("intensity":-1)", R"("angle":0)", R"("color":"red")", R"("size":"big")", R"("size":-1)"}) {
        problem.clear();
        expect(!checkGlb(movingGlb({{"tower", -1, {}, 1}, {"_spotlight", -1, {}, 1, std::format(",\"extras\":{{{}}}", wrong)}}, ""), problem) && !problem.empty(), wrong);
    }
    std::vector<TestNode> many = {{"tower", -1, {}, 1}};
    for (std::size_t i = 0; i <= MOST_OBJECT_LIGHTS; i++) {
        many.push_back({"_glow", -1, {}, 0});
    }
    expect(!checkGlb(movingGlb(many, ""), problem), "there can't be any number of them");
}

void testKindsOfFile() {
    for (const int bytes : {1, 2, 4}) {
        Example example;
        example.index_bytes = static_cast<std::uint8_t>(bytes);
        example.indices = std::format(R"({{"bufferView":2,"componentType":{},"count":3,"type":"SCALAR"}})", bytes == 1 ? 5121 : bytes == 2 ? 5123 : 5125);
        const auto model = read(example);
        expect(model && model->model.levels[0].indices == std::vector<std::uint32_t>{0, 1, 2}, std::format("numbers of corners with {} bits", bytes * 8).c_str());
    }

    Example moved;
    moved.scene = R"("scenes":[{"nodes":[1]}])";
    moved.nodes = R"([{"mesh":0,"scale":[2,2,2]},{"translation":[10,0,0],"rotation":[0,0,0.70710678,0.70710678],"children":[0,2]},{"name":"empty"}])";
    auto model = read(moved);
    // (1, 2, 3) * 2, turned from x to y: (-4, 2, 6), moved: (6, 2, 6).
    expect(model && isAt(model->model.levels[0].vertices[0].position, {6, 6, 2}), "nodes in nodes move, turn and scale");

    Example matrix;
    matrix.nodes = R"([{"mesh":0,"matrix":[-1,0,0,0, 0,1,0,0, 0,0,1,0, 5,0,0,1]}])";
    model = read(matrix);
    expect(model && isAt(model->model.levels[0].vertices[0].position, {3, 4, 2}) && isAt(front(model->model.levels[0]), {1, 0, 0}),
           "a mirrored mesh still shows its front");

    Example twice;
    twice.nodes = R"([{"children":[1,2]},{"mesh":0},{"mesh":0,"translation":[0,1,0]}])";
    model = read(twice);
    expect(model && model->model.levels[0].vertices.size() == 6 && model->model.levels[0].parts.size() == 1, "two things with one mesh are drawn as one part");

    Example colored;
    colored.materials = R"([{"pbrMetallicRoughness":{"baseColorFactor":[0.2158605,0,1,0.5]},"alphaMode":"BLEND","doubleSided":true}])";
    model = read(colored);
    expect(model && model->textures[0].width == 1 && model->textures[0].pixels == Bytes{128, 0, 255, 128} && model->textures[0].draw_mode == DrawMode::SEE_THROUGH,
           "a plain colour, as Blender shows it, that one sees through");
    expect(model && model->model.levels[0].indices == std::vector<std::uint32_t>{0, 1, 2, 0, 2, 1}, "a material with two sides gets both");

    Example with_text;
    with_text.picture = pngWith(with_text.picture, "tEXt", "Software", false);
    expect(read(with_text).has_value(), "a picture with more in it than is needed");

    Example holes;
    holes.materials = R"([{"pbrMetallicRoughness":{"baseColorTexture":{"index":0}},"alphaMode":"MASK"}])";
    model = read(holes);
    expect(model && model->textures[0].draw_mode == DrawMode::CUT_OUT && model->textures[0].pixels[3] == 0 && model->textures[0].pixels[7] == 255, "a picture with holes");
}

// --- Wrong files ---

void refuses(const Example& example, std::string_view expected) {
    std::string problem, problem_of_check;
    const bool is_refused = !readGlb(example.file(), pretendToRead, problem) && !checkGlb(example.file(), problem_of_check);
    const bool is_right = is_refused && problem == problem_of_check && problem.find(expected) != std::string::npos;
    expect(is_right, std::format("refused: {}", expected).c_str());
    if (!is_right) {
        std::printf("      it said: %s\n", problem.c_str());
    }
}

template <typename Change>
void refusesWith(std::string_view expected, const Change& change) {
    Example example;
    change(example);
    refuses(example, expected);
}

void testWrongFiles() {
    refusesWith("is 2000 x 2 pixels", [](Example& e) { e.picture = png(2000, 2, 100); });
    refusesWith("the picture 'felt' is no PNG", [](Example& e) { e.picture = std::string(100, 'x'); });
    refusesWith("the picture 'felt' is damaged", [](Example& e) { e.picture = png(2, 2, 5000); });
    // Apple's PNGs are packed in another way, so what is measured would not be what gets unpacked.
    refusesWith("the picture 'felt' is damaged", [](Example& e) { e.picture = pngWith(e.picture, "CgBI", std::string(4, '\0'), false); });
    refusesWith("the picture 'felt' is damaged", [](Example& e) { e.picture = pngWith(e.picture, "IDAT", std::string(5000, '\0'), true); });
    refusesWith("is in another file", [](Example& e) { e.images = R"([{"uri":"felt.png"}])"; });
    refusesWith("Draco", [](Example& e) { e.rest = R"(,"extensionsRequired":["KHR_draco_mesh_compression"])"; });
    refusesWith("points or lines", [](Example& e) { e.more = R"(,"mode":1)"; });
    refusesWith("no UV map", [](Example& e) { e.attributes = R"({"POSITION":0})"; });
    refusesWith("in two places at once", [](Example& e) { e.nodes = R"([{"mesh":0,"children":[0]}])"; });
    refusesWith("only 1", [](Example& e) { e.nodes = R"([{"mesh":7}])"; });
    refusesWith("further than 100 metres", [](Example& e) { e.nodes = R"([{"mesh":0,"scale":[1000,1,1]}])"; });
    refusesWith("no rotation", [](Example& e) { e.nodes = R"([{"mesh":0,"rotation":[0,0,0,0]}])"; });
    refusesWith("no triangle", [](Example& e) { e.nodes = R"([{}])"; });
    refusesWith("no scene", [](Example& e) { e.scene = R"("scene":0)"; });
    refusesWith("its triangles are damaged", [](Example& e) { e.indices = R"({"bufferView":2,"componentType":5123,"count":300,"type":"SCALAR"})"; });
    refusesWith("the triangles of the mesh 'cap' are damaged", [](Example& e) {  // the third corner isn't there
        e.positions = R"({"bufferView":0,"componentType":5126,"count":2,"type":"VEC3"})";
        e.materials = "[{}]";
    });
    refusesWith("are damaged", [](Example& e) { e.positions = R"({"bufferView":0,"componentType":5126,"count":4,"type":"VEC3"})"; });
    refusesWith("are damaged", [](Example& e) { e.positions = R"({"bufferView":0,"componentType":5126,"count":4294967295,"type":"VEC3"})"; });
    refusesWith("whole number", [](Example& e) { e.positions = R"({"bufferView":0,"componentType":5126,"count":-3,"type":"VEC3"})"; });
    refusesWith("stored in a way", [](Example& e) { e.positions = R"({"bufferView":0,"componentType":5126,"count":3,"type":"VEC3","sparse":{}})"; });
    refusesWith("mapping node", [](Example& e) {
        e.materials = R"([{"pbrMetallicRoughness":{"baseColorTexture":{"index":0,"extensions":{"KHR_texture_transform":{}}}}}])";
    });
    refusesWith("at most 1000 are allowed", [](Example& e) {
        e.nodes = R"([{"mesh":0})";
        for (int i = 0; i < 1000; i++) {
            e.nodes += ",{}";
        }
        e.nodes += "]";
    });
    refusesWith("more than 65536 corners", [](Example& e) {
        // Few bytes, but drawn 900 times.
        e.nodes = R"([{"children":[1)";
        std::string users;
        for (int i = 1; i < 900; i++) {
            e.nodes += i > 1 ? std::format(",{}", i) : "";
            users += R"(,{"mesh":0})";
        }
        e.nodes += "]}" + users + "]";
        e.positions = R"({"bufferView":0,"componentType":5126,"count":100,"byteOffset":0,"type":"VEC3"})";
        e.attributes = R"({"POSITION":0})";
        e.materials = "[{}]";
        e.floats_before = 100 * 3;
    });

    std::string problem;
    expect(!checkGlb("", problem) && !checkGlb("glTF", problem) && problem.find("glTF Binary") != std::string::npos, "what is no .glb says what to export");
    const std::string file = Example().file();
    bool all_refused = true;
    for (std::size_t size = 0; size < file.size(); size++) {
        all_refused = all_refused && !checkGlb(std::string_view(file).substr(0, size), problem);
    }
    expect(all_refused, "a file that is cut off anywhere");
}

// Whatever happens to a file, it is refused with a reason, or what comes out can be drawn.
bool isDrawable(const GlbModel& glb) {
    if (glb.model.levels.size() != 1) {
        return false;
    }
    const DetailLevel& level = glb.model.levels[0];
    const auto is_part_right = [&](const ModelPart& part) {
        return part.bone == 0 && part.index_count % 3 == 0 && part.first_index + std::size_t{part.index_count} <= level.indices.size() &&
               std::ranges::any_of(glb.textures, [&](const Texture& texture) { return glbTexture(static_cast<std::size_t>(&texture - glb.textures.data())) == part.texture; });
    };
    return level.vertices.size() <= MAX_GLB_CORNERS && !level.indices.empty() && level.indices.size() <= MAX_GLB_TRIANGLES * 3 &&
           std::ranges::all_of(level.indices, [&](std::uint32_t index) { return index < level.vertices.size(); }) && std::ranges::all_of(level.parts, is_part_right) &&
           std::ranges::all_of(level.vertices, [](const Vertex& v) {
               return std::abs(v.position.x) <= MAX_GLB_SIZE && std::abs(v.position.y) <= MAX_GLB_SIZE && std::abs(v.position.z) <= MAX_GLB_SIZE && std::isfinite(v.normal.x + v.u + v.v);
           }) &&
           std::ranges::all_of(glb.textures, [](const Texture& t) { return t.width > 0 && t.width <= MAX_GLB_PICTURE && t.pixels.size() == t.frameBytes(); });
}

void testDamagedFiles() {
    constexpr int ROUNDS = 60'000;
    const std::string INTERESTING = "0123456789-.e[]{},:\"";
    std::vector<std::string> files = {Example().file()};
    Example nodes;
    nodes.nodes = R"([{"mesh":0,"scale":[2,2,2],"children":[1]},{"translation":[1,0,0],"rotation":[0,0,0,1],"children":[2]},{"mesh":0,"matrix":[1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1]}])";
    nodes.materials = R"([{"pbrMetallicRoughness":{"baseColorTexture":{"index":0,"texCoord":0},"baseColorFactor":[1,0.5,0,1]},"alphaMode":"MASK","alphaCutoff":0.25,"doubleSided":true}])";
    files.push_back(nodes.file());
    Random random;
    int read_count = 0;
    bool all_right = true;
    for (int round = 0; round < ROUNDS; round++) {
        std::string file = files[static_cast<std::size_t>(round) % files.size()];
        const int changes = 1 + RR_randI(random, 4);
        for (int i = 0; i < changes; i++) {
            const auto at = static_cast<std::size_t>(RR_randI(random, static_cast<int>(file.size())));
            // Letters among letters, so that the description often stays readable.
            const bool is_json = at >= 20 && file[at] >= ' ' && file[at] <= '~';
            file[at] = is_json ? INTERESTING[static_cast<std::size_t>(RR_randI(random, static_cast<int>(INTERESTING.size())))] : static_cast<char>(RR_randI(random, 256));
        }
        std::string problem;
        const std::optional<GlbModel> model = readGlb(file, pretendToRead, problem);
        read_count += model ? 1 : 0;
        all_right = all_right && (model ? isDrawable(*model) : !problem.empty());
    }
    std::printf("      %d of %d damaged files could still be read\n", read_count, ROUNDS);
    expect(all_right && read_count > 100 && read_count < ROUNDS / 2, "damaged files are refused, or give something that can be drawn");
}

// --- How large packed data become ---

// Made with zlib: 100,000 zeros, 300 letters, and "abc" six times.
constexpr std::uint8_t ZEROS[] = {
    120, 218, 237, 193, 49, 1, 0, 0, 0, 194, 160, 245, 79, 109, 13, 15, 160, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 128, 87, 3, 134,
    175, 0, 1,
};
constexpr std::uint8_t LETTERS[] = {
    120, 218, 213, 141, 193, 17, 0, 65, 8, 194, 106, 211, 81, 31, 116, 161, 174, 253, 183, 112, 105, 227, 126, 12, 16, 176, 246,
    205, 211, 212, 139, 142, 45, 84, 62, 111, 91, 191, 28, 189, 194, 139, 43, 84, 210, 179, 115, 82, 117, 225, 5, 132, 58, 233,
    217, 56, 169, 96, 99, 2, 66, 236, 249, 24, 43, 185, 130, 13, 150, 11, 149, 244, 236, 215, 111, 31, 214, 245, 98, 110,
};
constexpr std::uint8_t SHORT[] = {0x78, 0xda, 0x4b, 0x4c, 0x4a, 0x4e, 0x44, 0x45, 0x0, 0x41, 0x7c, 0x6, 0xe5};

void testInflatedSize() {
    expect(inflatedSize(ZEROS, 100'000) == 100'000 && inflatedSize(LETTERS, 1000) == 300 && inflatedSize(SHORT, 1000) == 18, "how large packed data become");
    expect(!inflatedSize(ZEROS, 99'999) && !inflatedSize(SHORT, 17), "what becomes too large is noticed");
    expect(!inflatedSize(std::span(LETTERS).first(40), 1000) && !inflatedSize({}, 1000), "so is what is cut off");
    Random random;
    for (int round = 0; round < 20'000; round++) {
        Bytes damaged(std::begin(LETTERS), std::end(LETTERS));
        damaged[static_cast<std::size_t>(2 + RR_randI(random, static_cast<int>(damaged.size()) - 2))] = static_cast<std::uint8_t>(RR_randI(random, 256));
        (void)inflatedSize(damaged, 1000);
    }
    expect(true, "damaged ones do no harm");
}

}  // namespace

int main() {
    testGoodFile();
    testMovingFiles();
    testNames();
    testLightsAndEmitters();
    testKindsOfFile();
    testWrongFiles();
    testInflatedSize();
    testDamagedFiles();
    return finishTest("glb_test");
}
