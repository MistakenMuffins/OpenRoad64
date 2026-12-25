// The asset loader without a ROM: reading numbers, names, mods, and small data made by hand.
#include <algorithm>
#include <bit>
#include <cmath>
#include <random>
#include <set>
#include <string>

#include "../check_test.hpp"
#include "assets/assets.hpp"
#include "assets/mod_assets.hpp"
#include "debug/log.hpp"
#include "mods/mod_files.hpp"

namespace {

using Bytes = std::vector<std::uint8_t>;

// Not inlined: in the memory check build, a loop with a try block in it loses a little of the stack at
// every exception, and 100,000 of them used it up.
template <typename Function>
__declspec(noinline) bool isRefused(Function function) {
    try {
        function();
    } catch (const DamagedData&) {
        return true;
    }
    return false;
}

// Writes numbers as they are in the ROM.
struct Writer {
    Bytes bytes;

    Writer& u8(int value) { return bytes.push_back(static_cast<std::uint8_t>(value)), *this; }
    Writer& u16(int value) { return u8(value >> 8).u8(value); }
    Writer& u32(std::uint32_t value) { return u16(static_cast<int>(value >> 16)).u16(static_cast<int>(value & 0xFFFF)); }
    Writer& f32(float value) { return u32(std::bit_cast<std::uint32_t>(value)); }
    Writer& zeros(int count) { return bytes.resize(bytes.size() + count), *this; }
    Writer& text(std::string text, std::size_t size) {
        text.resize(size);
        bytes.insert(bytes.end(), text.begin(), text.end());
        return *this;
    }
    Writer& add(const Bytes& more) { return bytes.insert(bytes.end(), more.begin(), more.end()), *this; }
};

void change16(Bytes& bytes, std::size_t offset, int value) {
    bytes[offset] = static_cast<std::uint8_t>(value >> 8);
    bytes[offset + 1] = static_cast<std::uint8_t>(value);
}

void testReader() {
    const Bytes bytes = {0x12, 0x34, 0xFF, 0xFE, 0x3F, 0x80, 0, 0, 'a', 'b', 0, 'c', 0x7F, 0x80, 0, 0};
    RomReader reader(bytes);
    expect(reader.u16() == 0x1234 && reader.s16() == -2 && reader.f32() == 1.0f, "numbers are read highest byte first");
    expect(reader.text(4) == "ab", "a text ends at its 0");
    expect(isRefused([&] { reader.f32(); }), "infinity is refused");
    expect(isRefused([&] { reader.u8(); }), "reading past the end is refused");
    expect(isRefused([&] { RomReader(bytes, 17); }) && isRefused([&] { RomReader(bytes, -1); }), "starting outside is refused");
    expect(RomReader(bytes, 14).u16() == 0 && isRefused([&] { RomReader(bytes, 15).u16(); }), "the last two bytes, but not one more");
    expect(romPart(bytes, 16, 0).empty() && isRefused([&] { romPart(bytes, 1, INT64_MAX); }), "parts with huge sizes are refused");
    expect(!Rom::check({}) && !Rom::check(Bytes(ROM_SIZE)) && !Rom::check(Bytes(100, 0x80)), "other files aren't the ROM");
}

void testNames() {
    std::set<std::string> names;
    std::set<std::pair<AssetKind, int>> numbers;
    bool all_valid = true;
    for (const AssetName& asset : assetNames()) {
        const TextId id = baseId(asset.kind, asset.number);
        all_valid &= !id.empty() && isSafeModPath(assetPath(id) + ".png");
        names.insert(id.text());
        numbers.insert({asset.kind, asset.number});
    }
    expect(all_valid, "every name is valid as a TextId and as a file of a mod");
    expect(names.size() == assetNames().size() && numbers.size() == assetNames().size(), "no name and no number is there twice");
    expect(MODEL_BLIMP == 281 && baseId(MODEL_BLIMP).text() == "base:model_blimp", "MODEL_BLIMP is base:model_blimp");
    expect(assetPath(baseId(MODEL_BLIMP)) == "models/model_blimp", "its file in a mod is models/model_blimp.*");
    expect(assetPath(*TextId::parse("my_mod:sound_horn")) == "sounds/sound_horn", "later kinds follow the same rule");
    expect(baseId(AssetKind::MODEL, 4711).text() == "base:model_4711", "a number without a name gets one");
    expect(skinTexture(1, SkinPicture::TORSO) == baseId(TEXTURE_SKIN_CPNCARNAGE_TORSO), "a skin's pictures");
    expect(skinTexture(-1, SkinPicture::HEAD).empty() && skinTexture(SKIN_COUNT, SkinPicture::HEAD).empty(), "skins that don't exist");
}

void testMods() {
    std::vector<Mod> mods(3);
    mods[0].info.id = "first";
    mods[0].files = {{"models/model_blimp.glb", ""}, {"models/model_blimp_2.glb", ""}, {"models/model_chopper.glb", ""}};
    mods[1].info.id = "second";
    mods[1].files = {{"models/model_blimp.glb", ""}, {"models/model_chopper.glb", ""}, {"textures/texture_deer.png", ""}};
    mods[2].info.id = "third";
    mods[2].files = {{"main.lua", ""}, {"models/model_blimpy.glb", ""}, {"models/model_trophy_2.glb", ""}};
    expect(findModAsset(mods, baseId(MODEL_BLIMP)) == ModAsset{&mods[1], "models/model_blimp.glb"}, "the last mod that has the file wins");
    expect(findModAsset(mods, baseId(TEXTURE_DEER)).path == "textures/texture_deer.png", "also for textures");
    expect(findModAsset(mods, baseId(MODEL_TROPHY)).mod == nullptr, "no mod has it: the ROM's is used");
    expect(findModAsset(mods, *TextId::parse("first:model_chopper")).mod == &mods[0], "a mod's own model is only its own");
    expect(findModAsset(mods, *TextId::parse("gone:model_chopper")).mod == nullptr && findModAsset(mods, {}).mod == nullptr, "a mod that isn't there");
    expect(findFileProblem("models/model_blimp.glb", "glTF....").empty() && findFileProblem("textures/texture_deer.png", "\x89PNG....").empty(),
           "mods may have such files");
}

// 4 x 2 pixels of 4 bits in rows padded to 16, two frames. Pixel x of row y has colour 4y + x + frame.
Bytes makeTexture(int flags, int frames) {
    Writer w;
    w.u32(frames > 1 ? 0x17 : 0x16).u32(0).u32(0xFFFFFFFF).text("test.bmp", 20);
    w.u16(frames).u16(32).u16(flags).u16(16).f32(100).u32(4).u32(2).u16(0).u16(4).f32(0).u32(48);
    for (int frame = 0; frame < frames; frame++) {
        for (int y = 0; y < 2; y++) {
            w.u16((4 * y + frame) << 12 | (4 * y + 1 + frame) << 8 | (4 * y + 2 + frame) << 4 | (4 * y + 3 + frame)).zeros(6);
        }
        for (int color = 0; color < 16; color++) {
            w.u16(color << 11 | color << 6 | color << 1 | (color == 5 ? 0 : 1));
        }
    }
    return w.bytes;
}

const std::uint8_t* pixel(const Texture& texture, int x, int y, int frame = 0) {
    return &texture.pixels[texture.frameBytes() * frame + std::size_t(4) * (y * texture.width + x)];
}

void testTextures() {
    const Texture solid = convertTexture(makeTexture(0, 1), 0);
    expect(solid.width == 4 && solid.height == 2 && solid.original_name == "test.bmp" && solid.pixels.size() == 32, "a texture's size and name");
    expect(pixel(solid, 1, 1)[0] == 8 && pixel(solid, 3, 0)[0] == 57 && pixel(solid, 1, 0)[3] == 255, "its colours, the right way up");
    const Texture holes = convertTexture(makeTexture(0x4000, 2), 0);
    expect(holes.draw_mode == DrawMode::CUT_OUT && pixel(holes, 1, 0)[3] == 0 && pixel(holes, 2, 0)[3] == 255, "holes");
    expect(holes.frame_count == 2 && std::abs(holes.frame_seconds - 0.1f) < 1e-6f && pixel(holes, 0, 0, 1)[3] == 0, "frames");
    const Texture glass = convertTexture(makeTexture(0x8000, 1), 0);
    expect(glass.draw_mode == DrawMode::SEE_THROUGH && pixel(glass, 3, 0)[0] == 119 && pixel(glass, 3, 0)[3] == 119, "brightness is also alpha");

    const Bytes good = makeTexture(0, 2);
    const auto refuses = [&](std::size_t offset, int value) {
        Bytes bad = good;
        change16(bad, offset, value);
        return isRefused([&] { convertTexture(bad, 0); });
    };
    expect(refuses(2, 0x40) && refuses(0x36, 16) && refuses(0x36, 0), "another type or number of bits is refused");
    expect(refuses(0x2C, 0x7FFF) && refuses(0x32, 0) && refuses(0x32, 500), "wrong sizes are refused");
    expect(refuses(0x20, 0) && refuses(0x20, 3) && refuses(0x3C, 0x8000) && refuses(0x26, 0xFFFF), "frames and palettes outside are refused");
    bool all_refused = true;
    for (std::size_t size = 0; size < good.size(); size++) {
        all_refused &= isRefused([&] { convertTexture(RomBytes(good).first(size), 0); });
    }
    expect(all_refused, "a texture that ends too early is refused, wherever it ends");
}

// One bone with two rotations and three positions, then the end.
void testAnimations() {
    constexpr std::size_t FIRST_KEY = 0x10 + 0x20;
    Writer writer;
    writer.u32(0x1A).zeros(12);
    writer.u32(0x19).zeros(10).u8(2).u8(3).zeros(16);
    writer.u8(0).u8(0).u8(0).u8(127).u16(0).u16(0xCDCD);
    writer.u8(127).u8(0).u8(0).u8(0).u16(10).u16(0xCDCD);
    writer.u16(127).u16(0).u16(7).u16(0);
    writer.u16(254).u16(0).u16(9).u16(20);
    writer.u16(-127).u16(0).u16(9).u16(30);
    const Bytes good = writer.bytes;
    const Animation animation = convertAnimation(good, 4);
    expect(animation.tracks.size() == 1 && animation.length == 30, "an animation with one bone");
    const BoneTrack& track = animation.tracks[0];
    expect(track.rotations.size() == 2 && track.rotations[1].time == 10 && std::abs(track.rotations[1].rotation.x - 1) < 1e-5f, "its rotations");
    expect(track.positions.size() == 3 && track.positions[2].position.x == -127 && track.positions[2].time == 30, "and positions");
    // 10 - 0 from the rotations, then what follows them is taken for more: a position's z, 7 - 10.
    expect(track.positions[0].original_span == 10 && track.positions[1].original_span == -3, "the original's spans of time");
    expect(isRefused([&] { convertAnimation(good, 0); }), "one without bones is refused");

    const auto refuses = [&](std::size_t offset, int value) {
        Bytes bad = good;
        change16(bad, offset, value);
        return isRefused([&] { convertAnimation(bad, 4); });
    };
    expect(refuses(2, 0x19) && refuses(0x12, 0x1A), "wrong types are refused");
    expect(refuses(0x1E, 0x0103) && refuses(0x1E, 0xFF03) && refuses(0x1E, 0x7F7F), "one key alone, fewer than none and too many are refused");
    expect(refuses(FIRST_KEY + 8 + 4, 0) && refuses(FIRST_KEY + 4, 1) && refuses(FIRST_KEY + 16 + 14, 40), "keys out of order are refused");
    expect(refuses(FIRST_KEY + 2, 0), "a rotation of nothing is refused");
    bool all_refused = true;
    for (std::size_t size = 0; size < good.size(); size++) {
        all_refused &= isRefused([&] { convertAnimation(RomBytes(good).first(size), 4); });
    }
    expect(all_refused, "an animation that ends too early is refused, wherever it ends");
}

// One tiled sprite of 65 x 33 pixels in 8 bits, so four tiles; rows are padded to 72.
void testSprites() {
    Writer bank;
    bank.u32(0x20).u32(0x38).u32(0x38).zeros(20);
    bank.u32(0).u32(0x3C).u16(33).u16(65).u16(72).u16(8).u16(2).u16(0).u32(0);
    bank.u32(72 * 33).u32(0).u32(64 * 32).u32(72 * 32).u32(72 * 32 + 64);
    Writer data;
    for (const auto& [left, top, width, height] : {std::tuple(0, 0, 64, 32), {64, 0, 8, 32}, {0, 32, 64, 1}, {64, 32, 8, 1}}) {
        for (int y = height - 1; y >= 0; y--) {
            for (int x = 0; x < width; x++) {
                data.u8((left + x) / 4 + (top + y) * 4);
            }
        }
    }
    for (int color = 0; color < 256; color++) {
        data.u16(color << 6 | 1);  // red and green: the number
    }
    const auto expected = [](int x, int y) { return (x / 4 + y * 4) & 255; };
    const Texture sprite = convertSprite(bank.bytes, data.bytes, 0);
    bool is_right = countSprites(bank.bytes) == 1 && sprite.width == 65 && sprite.height == 33;
    for (int y = 0; y < 33 && is_right; y++) {
        for (int x = 0; x < 65; x++) {
            const int green = expected(x, y) & 31;
            is_right &= pixel(sprite, x, y)[1] == (green << 3 | green >> 2) && pixel(sprite, x, y)[0] >> 3 == expected(x, y) >> 5;
        }
    }
    expect(is_right, "a sprite's tiles are put together, the right way up");
    expect(isRefused([&] { convertSprite(bank.bytes, data.bytes, 1); }), "a sprite that isn't there is refused");
    expect(isRefused([&] { convertSprite(bank.bytes, RomBytes(data.bytes).first(100), 0); }), "pixels outside are refused");
    Bytes bad = bank.bytes;
    change16(bad, 0x38 + 4, 0x7FFF);
    expect(isRefused([&] { convertSprite(bad, data.bytes, 0); }), "tiles outside are refused");
}

// A texture, then a tree: the whole, a wheel 1 m to the right that is turned by 90 degrees, a triangle.
constexpr std::size_t TREE = 0x40 + 48;
constexpr std::size_t WHEEL = TREE + 0x40 + 12;
constexpr std::size_t POLYSET = WHEEL + 0x58 + 12;
constexpr std::size_t PADDING = (8 - POLYSET % 8) % 8;
constexpr std::size_t MESH = POLYSET + PADDING + 0x28;

Bytes makeModel() {
    Writer w;
    w.add(makeTexture(0, 1));
    w.u32(0x13).zeros(8).u16(1).zeros(4).u16(1).zeros(4).f32(0).f32(0).f32(0).f32(1).f32(0).f32(0).f32(50).zeros(12);
    w.u32(12).zeros(8);
    w.u32(0x12).zeros(12).u16(1).zeros(4).u16(1).u16(0).zeros(6).u16(0).zeros(6);
    w.f32(0).f32(0).f32(std::sqrt(0.5f)).f32(std::sqrt(0.5f)).f32(100).f32(0).f32(0).zeros(20);
    w.u32(static_cast<std::uint32_t>(12 + PADDING)).zeros(8 + static_cast<int>(PADDING));
    w.u32(0x10).zeros(8).u16(1).u16(static_cast<int>((POLYSET + PADDING) / 8)).zeros(24);
    w.u16(1).u16(3).u16(8 + 48 + 2).u16(48);
    for (const auto& [x, y, z] : {std::tuple(0, 0, 0), {200, 0, 0}, {0, 0, 100}}) {
        w.u16(x).u16(y).u16(z).u16(0).u16(x).u16(64 * 2 - 32).u8(0).u8(-127).u8(0).u8(255);
    }
    w.u16(0 << 10 | 1 << 5 | 2);
    return w.bytes;
}

void testModels() {
    const Bytes good = makeModel();
    std::vector<Texture> textures;
    const TextureTaker take = [&](Texture texture) {
        textures.push_back(std::move(texture));
        return *TextId::parse("base:texture_test");
    };
    Model model;
    model.levels.push_back(convertModel(good, TREE, TextureSource::OWN, take));
    const DetailLevel& level = model.levels[0];
    expect(level.bones.size() == 2 && level.bones[1].parent == 0 && level.bones[1].is_wheel && !level.bones[0].is_wheel, "a model's bones");
    expect(level.parts.size() == 1 && level.parts[0].bone == 1 && level.parts[0].index_count == 3 && textures.size() == 1 &&
               level.parts[0].texture.text() == "base:texture_test", "its part with its texture");
    expect(level.indices == std::vector<std::uint32_t>{0, 2, 1}, "the triangle is turned round");
    const Vertex& vertex = level.vertices[1];
    expect(vertex.position.x == 2 && vertex.normal.y == -1 && std::abs(vertex.u - (200 / 64.0f + 0.5f) / 4) < 1e-6f && std::abs(vertex.v) < 1e-6f,
           "metres, normals and places in the texture");
    const Vec3f at_rest = placeAtRest(level, 1, vertex.position);
    expect(std::abs(at_rest.x - 1) < 1e-5f && std::abs(at_rest.y - 2) < 1e-5f && std::abs(at_rest.z - 0.5f) < 1e-5f, "a point at rest");
    measureModel(model);
    expect(std::abs(model.highest.y - 2) < 1e-5f && std::abs(model.highest.z - 1.5f) < 1e-5f && std::abs(model.lowest.x - 1) < 1e-5f, "its size");

    const auto refuses = [&](std::size_t offset, int value) {
        Bytes bad = good;
        change16(bad, offset, value);
        return isRefused([&] { convertModel(bad, TREE, TextureSource::OWN, take); });
    };
    expect(refuses(TREE + 2, 0x12) && refuses(TREE + 0x12, 3) && refuses(TREE + 0x12, 0), "a tree that doesn't start as one is refused");
    expect(refuses(TREE + 0x40, 0x7FFF) && refuses(TREE + 0x40, 0x8000), "children outside are refused");
    expect(refuses(TREE + 0x42, 0xFFFF - 0x40 + 1), "a child that isn't one is refused");
    expect(refuses(TREE + 0xC, 0xFFFF) && refuses(WHEEL + 0x18, 0xFFFF), "lists that are too long are refused");
    expect(refuses(POLYSET + PADDING + 0xE, 0xFFF0), "a texture outside is refused");
    expect(refuses(MESH, 2) && refuses(MESH + 2, 2) && refuses(MESH + 4, 0xFFFF) && refuses(MESH + 6, 8), "meshes with wrong sizes are refused");
    expect(refuses(MESH + 8 + 48, 0 << 10 | 1 << 5 | 3), "a corner that doesn't exist is refused");
    {
        // The wheel is its own child: its offset leads back to its own start.
        Bytes loop = good;
        const std::uint32_t back = static_cast<std::uint32_t>(-0x58);
        change16(loop, WHEEL + 0x58, static_cast<int>(back >> 16));
        change16(loop, WHEEL + 0x5A, static_cast<int>(back & 0xFFFF));
        expect(isRefused([&] { convertModel(loop, TREE, TextureSource::OWN, take); }), "a tree that leads back into itself is refused");
    }

    std::mt19937 random(64);
    for (int i = 0; i < 100'000; i++) {
        Bytes bad = good;
        for (int change = 0; change < 3; change++) {
            bad[random() % bad.size()] = static_cast<std::uint8_t>(random());
        }
        bad.resize(random() % 4 == 0 ? random() % bad.size() : bad.size());
        textures.clear();
        isRefused([&] { convertModel(bad, TREE, TextureSource::OWN, take); });
    }
    expect(true, "100,000 damaged models: no crash");
}

// A cell with one part of two meshes, of which the second is never drawn, two lists of squares (keys 0
// and 6, which is x 2, y 1) and a box as a wall in square 0.
constexpr std::size_t PART = 0xF0 + 12;
constexpr std::size_t FIRST_MESH = PART + 0x18;
constexpr std::size_t MESH_SIZE = 8 + 3 * 16 + 4;
constexpr std::size_t SQUARE_LISTS = FIRST_MESH + 2 * MESH_SIZE;
constexpr std::size_t WALL_TABLE = SQUARE_LISTS + 0x14 + 12 + 12;

Bytes makeCell() {
    Writer w;
    w.u32(0x3F).zeros(8).u16(1).u16(1).u32(SQUARE_LISTS).u32(WALL_TABLE).zeros(4).f32(-500).f32(1500).zeros(0xF0 - 0x24);
    w.u32(12).zeros(8);
    w.zeros(0xC).u16(2).u16(1).u16(static_cast<int>(Surface::ROAD)).u16(7).zeros(4);
    for (const int z : {4, 100}) {
        w.u16(1).u16(3).u16(MESH_SIZE).u16(48);
        for (const auto& [x, y] : {std::pair(0, 0), {0, 101}, {200, 0}}) {
            w.u16(x).u16(y).u16(z).u16(0).u16(64 * 2 - 32).u16(-32).u8(10).u8(20).u8(30).u8(255);
        }
        w.u16(0 << 10 | 1 << 5 | 2).u16(0);
    }
    w.zeros(12).u32(2).u16(0x14).u16(0x14 + 12);
    w.u16(0).u8(0).u8(1).u16(FIRST_MESH + 8).u8(5).u8(1).u16(0 << 10 | 1 << 5 | 2).u16(0);
    w.u16(6).u8(0).u8(1).u16(FIRST_MESH + MESH_SIZE + 8).u8(13).u8(1).u16(1 << 10 | 2 << 5 | 0).u16(0);
    w.u16(128).zeros(126);                                  // the table: only square 0 has a list
    w.u16(0).u16(1).u16(0).u16(0).u16(12 + 24).u16(0);      // the list: one box
    w.f32(1.5f).u16(-3).u16(5).u16(7).u16(9).u16(11).u16(13).zeros(6).u16(1);
    w.u16(24);                                              // back to the box
    return w.bytes;
}

void testAreas() {
    WorldMap world;
    world.width = 5;
    world.cell_size = 1000;
    world.cells.resize(25);
    for (const int number : {0, 6, 7, 14, 20, 23}) {  // 0, 6 and 7 touch; 14 is x 2 y 4; 20 and 23 are alone
        world.cells[number].exists = true;
    }
    findAreas(world);
    const auto area = [&](int number) { return world.cells[number].area; };
    expect(area(0) == 0 && area(6) == 0 && area(7) == 0, "cells that touch, also at a corner, are one area");
    expect(area(14) == 1 && area(20) == 2 && area(23) == 3 && area(1) == WorldCell::NO_AREA, "others are not, and a gap has none");
    expect(world.areaAt(-600, -600) == 0 && world.areaAt(0, 500) == 1 && world.areaAt(0, 0) == WorldCell::NO_AREA &&
               world.areaAt(-626, 0) == WorldCell::NO_AREA && WorldMap().areaAt(0, 0) == WorldCell::NO_AREA,
           "the area at a place");
}

void testCells() {
    Texture texture;
    texture.width = 32;
    texture.height = 16;
    const GroundTextures textures = [&](int number) { return number == 7 ? &texture : nullptr; };
    const Bytes good = makeCell();
    const WorldCell cell = convertCell(good, textures);
    expect(cell.exists && cell.middle.x == -125 && cell.middle.y == 375, "a cell's place in metres");
    const GroundMesh& mesh = cell.mesh;
    expect(mesh.parts.size() == 1 && mesh.parts[0].index_count == 3 && mesh.parts[0].surface == Surface::ROAD &&
               mesh.parts[0].texture == baseId(AssetKind::TEXTURE, 7) && mesh.indices == std::vector<std::uint32_t>{0, 2, 1},
           "its ground, without what is never drawn");
    expect(mesh.vertices[1].position.y == 25.25f && mesh.vertices[1].position.z == 0.5f && mesh.vertices[0].normal.z == 1 && mesh.colors[1] == 20 &&
               mesh.vertices[0].u == 2 / 32.0f && mesh.vertices[0].v == 1,
           "exact places, colours and places in the texture");
    expect(cell.highest.x == 50 && cell.lowest.y == 0 && cell.highest.z == 0.5f, "its box");
    expect(cell.ground_corners.size() == 6 && cell.ground_corners[5].x == 200 && cell.ground_corners[5].z == 100 && cell.ground_triangles.size() == 2 &&
               cell.ground_triangles[1] == std::array<std::uint32_t, 3>{4, 5, 3} && cell.ground_groups[1].surface == Surface::WATER,
           "the physics' ground has everything, as it was stored");
    // Keys: x 0 y 0 is 0, x 3 y 0 is 5, x 2 y 1 is 6, x 0 y 2 is 8.
    expect(cell.square(0, 0).ground.first == 0 && cell.square(3, 0).ground.first == 0 && cell.square(2, 1).ground.first == 1 &&
               cell.square(0, 2).ground.first == 1 && cell.square(7, 7).ground.count == 1,
           "a square without a list has the one before");
    expect(cell.walls.size() == 1 && cell.square(0, 0).walls.count == 1 && cell.square(0, 1).walls.count == 0, "walls are in their squares");
    const Wall& wall = cell.walls[0];
    expect(wall.kind == WallKind::BOX && wall.a.x == -125.75f && wall.b.y == 377.25f && wall.b.z == 11 / 8.0f && wall.height == 13 / 8.0f && wall.thickness == 1.5f,
           "a wall's exact place in the world");

    const auto refuses = [&](std::size_t offset, int value) {
        Bytes bad = good;
        change16(bad, offset, value);
        return isRefused([&] { convertCell(bad, textures); });
    };
    expect(refuses(2, 0x3E) && refuses(0xC, 0xFFFF) && refuses(0xF0, 0x7FFF) && refuses(PART + 0xC, 0xFFFF), "a wrong type and parts outside are refused");
    expect(refuses(PART + 0x10, 15) && refuses(PART + 0x12, 8), "unknown surfaces and missing textures are refused");
    expect(refuses(SQUARE_LISTS + 0x14, 1) && refuses(SQUARE_LISTS + 0x14 + 12, 0) && refuses(SQUARE_LISTS + 0x14 + 12, 64) && refuses(SQUARE_LISTS + 14, 65),
           "squares in the wrong order are refused");
    expect(refuses(SQUARE_LISTS + 0x18, 8) && refuses(SQUARE_LISTS + 0x1C, 3), "triangles without corners are refused");
    expect(refuses(WALL_TABLE, 0xFFFF) && refuses(WALL_TABLE + 128 + 12 + 0x16, 0) && refuses(WALL_TABLE + 128 + 12 + 24, 0xFFFF), "wrong walls are refused");

    // Two trees, the second in a neighbour cell; square 9 (x 1, y 1) has both.
    const std::vector<ObjectKind> kinds = {{.model = baseId(MODEL_TREE_01), .group = ObjectGroup::TREES}};
    Writer w;
    w.u32(2).u32(0).zeros(18).u16(0x88 + 2 * 0x30 - 8 - 18).zeros(108);
    for (const float x : {1.0f, 2.0f}) {
        w.f32(0).f32(0).f32(0).f32(1).f32(x).f32(0).f32(0).f32(3).f32(4).zeros(12);
    }
    w.u16(2).u16(1).u32(0).u16(2 * 0x30 + 8).u16(0x30 + 10);
    WorldCell with_trees = cell;
    addScenery(with_trees, w.bytes, kinds);
    expect(with_trees.scenery.size() == 2 && with_trees.scenery[0].is_here && !with_trees.scenery[1].is_here && with_trees.scenery[1].position.x == 2 &&
               with_trees.scenery[0].faces_camera && with_trees.scenery[0].model == baseId(MODEL_TREE_01) && with_trees.square(1, 1).scenery.count == 2,
           "scenery, and what only reaches in from a neighbour cell");
    expect(isRefused([&] { addScenery(with_trees, w.bytes, {}); }) && with_trees.scenery.size() == 2, "an unknown kind is refused, and the cell stays as it was");

    std::mt19937 random(65);
    for (int i = 0; i < 100'000; i++) {
        Bytes bad = i % 2 == 0 ? good : w.bytes;
        for (int change = 0; change < 3; change++) {
            bad[random() % bad.size()] = static_cast<std::uint8_t>(random());
        }
        bad.resize(random() % 4 == 0 ? random() % bad.size() : bad.size());
        isRefused([&] { i % 2 == 0 ? void(convertCell(bad, textures)) : addScenery(with_trees, bad, kinds); });
    }
    expect(true, "100,000 damaged cells and sceneries: no crash");
}

void testRoads() {
    const auto make = [](int ends, int nodes, int junction_road) {
        Writer w;
        w.u32(ends).u16(1).u16(3).zeros(1020).u32(nodes);
        w.u8(5).u8(99).u16(junction_road).u16(0xFFFF).u16(0xFFFF).u16(0xFFFF).u32(0x7FFFFFFF).u16(0);  // rubbish at its end
        for (const int type : {2, 4, 3}) {
            w.u8(type).u8(0x89).u16(8).u8(20).u8(40).u8(0x4A).u8(0).f32(1.25f).f32(-2);
        }
        w.u8(5).u8(0).u16(0).u16(1).u16(0xFFFF).u16(0xFFFF).zeros(6);
        return w.bytes;
    };
    const RoadNetwork roads = convertRoads(make(2, 5, 1));
    expect(roads.ends == std::vector<int>{1, 3} && roads.nodes.size() == 5 && roads.nodes[0].next_roads == std::vector<int>{1} && roads.nodes[4].next_roads.size() == 2,
           "a road between two junctions");
    const RoadNode& node = roads.nodes[1];
    expect(node.type == RoadNodeType::ROAD_START && node.x == 1.25f && roadWidth(node.left_width) == 20 * 0.15f && innerShoulder(node.left_shoulder) == 10 * 0.3f &&
               outerShoulder(node.left_shoulder) == 2 && lanesRight(node.lanes) == 2 && lanesLeft(node.lanes) == 2 && (node.lanes & RoadNode::EXTRA_LANE) != 0,
           "its widths and lanes");
    expect(isRefused([&] { convertRoads(make(2, 5, 2)); }) && isRefused([&] { convertRoads(make(3, 5, 1)); }) && isRefused([&] { convertRoads(make(2, 4, 1)); }) &&
               isRefused([&] { convertRoads(make(2, 6, 1)); }),
           "roads that lead nowhere are refused");

    Writer list;
    list.u32(1).text("Test Run", 28).u8(3).u8(0).u8(0xFF).zeros(21).f32(1).f32(2).f32(3).f32(4).f32(5).f32(6);
    const Track track = convertTrack(list.bytes, 0);
    expect(countTracks(list.bytes) == 1 && track.title == "Test Run" && track.road_ends == std::vector<int>{3, 0} && track.start.heading == 3 && track.finish.x == 4, "a track");
    expect(isRefused([&] { convertTrack(list.bytes, 1); }) && isRefused([&] { convertTrack(list.bytes, -1); }), "tracks that don't exist are refused");

    const auto pickup = [](float kind) {
        Writer w;
        w.u32(1).f32(1).f32(2).f32(3).f32(kind);
        return w.bytes;
    };
    expect(convertPickupPlaces(pickup(11))[0].kind == PickupKind::BANANA && isRefused([&] { convertPickupPlaces(pickup(17)); }) &&
               isRefused([&] { convertPickupPlaces(pickup(0)); }),
           "things to pick up");
}

void testFonts() {
    Font font;
    font.glyphs[U'A'].advance = 7;
    font.glyphs[U'b'].advance = 8;
    expect(font.find(U'a') == font.find(U'A') && font.find(U'a')->advance == 7 && font.find(U'b')->advance == 8 && font.find(U'!') == nullptr,
           "a small letter that isn't there gives the capital");
    expect(isRefused([] { convertFont({}, RomFont::LARGE); }), "a font outside the ROM is refused");
}

void testEmptyRom() {
    int lines = 0;
    const int listener = addLogListener([&](const LogRecord& record) { lines += record.level == LOG_LEVEL_ERROR; });
    const Assets nothing = convertAssets({});
    removeLogListener(listener);
    expect(lines > 0 && lines == nothing.left_out, "each thing left out has its line in the log");
    const Assets zeros = convertAssets(Bytes(ROM_SIZE));
    expect(nothing.models.size() == 0 && nothing.left_out > 0 && zeros.models.size() == 0 && zeros.world.cells.empty() && zeros.tracks.size() == 0,
           "an empty ROM gives nothing, without a crash");
}

}  // namespace

int main() {
    testReader();
    testNames();
    testMods();
    testTextures();
    testAnimations();
    testSprites();
    testModels();
    testAreas();
    testCells();
    testRoads();
    testFonts();
    testEmptyRom();
    return finishTest("asset_test");
}
