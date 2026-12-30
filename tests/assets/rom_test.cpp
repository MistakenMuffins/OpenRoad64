// The asset loader with the player's ROM: rom_test [ROM [number of damaged ROMs to try]].
#define NOMINMAX
#include <windows.h>
// After windows.h:
#include <psapi.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <map>
#include <random>
#include <set>
#include <string>
#include <thread>

#include "../check_test.hpp"
#include "../debug/quiet.hpp"
#include "assets/assets.hpp"
#include "assets/buildings.hpp"
#include "debug/log.hpp"
#include "read_file.hpp"

namespace {

using Bytes = std::vector<std::uint8_t>;
using Clock = std::chrono::steady_clock;

double millisecondsSince(Clock::time_point start) {
    return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}

double memoryInMegabytes(bool peak) {
    PROCESS_MEMORY_COUNTERS counters{};
    GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof counters);
    return static_cast<double>(peak ? counters.PeakPagefileUsage : counters.PagefileUsage) / (1024 * 1024);
}

bool isNumber(const Vec3f& v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }

// What the game may rely on, whatever the ROM's state.
bool isUsable(const Assets&, const Texture& texture) {
    return texture.width > 0 && texture.height > 0 && texture.frame_count > 0 && std::isfinite(texture.frame_seconds) &&
           texture.pixels.size() == texture.frameBytes() * texture.frame_count;
}

bool isUsable(const Assets& assets, const Model& model) {
    if (model.levels.empty() || !isNumber(model.lowest) || !isNumber(model.highest)) {
        return false;
    }
    for (const DetailLevel& level : model.levels) {
        for (std::size_t i = 0; i < level.bones.size(); i++) {
            if (level.bones[i].parent >= static_cast<int>(i) || (level.bones[i].parent < 0) != (i == 0) || !isNumber(level.bones[i].position)) {
                return false;
            }
        }
        for (const ModelPart& part : level.parts) {
            if (part.bone < 0 || part.bone >= static_cast<int>(level.bones.size()) || part.index_count % 3 != 0 ||
                std::size_t(part.first_index) + part.index_count > level.indices.size() ||
                (!part.texture.empty() && assets.textures.find(part.texture) == nullptr)) {
                return false;
            }
        }
        for (const Vertex& vertex : level.vertices) {
            if (!isNumber(vertex.position) || !isNumber(vertex.normal) || !std::isfinite(vertex.u) || !std::isfinite(vertex.v)) {
                return false;
            }
        }
        if (std::any_of(level.indices.begin(), level.indices.end(), [&](std::uint32_t index) { return index >= level.vertices.size(); })) {
            return false;
        }
    }
    return true;
}

bool isUsable(const Assets& assets, const Font& font) {
    return std::all_of(font.glyphs.begin(), font.glyphs.end(), [&](const auto& entry) {
        const Glyph& glyph = entry.second;
        const Texture* const texture = assets.textures.find(glyph.texture);
        return glyph.texture.empty() || texture == nullptr ||
               (glyph.left >= 0 && glyph.top >= 0 && glyph.width > 0 && glyph.height > 0);
    });
}

bool isUsable(const Assets&, const Track& track) {
    const auto is_place = [](const TrackPlace& place) { return std::isfinite(place.x) && std::isfinite(place.y) && std::isfinite(place.heading); };
    return !track.title.empty() && is_place(track.start) && is_place(track.finish);
}

bool isUsable(const Assets&, const Animation& animation) {
    // None, or two and more, with rising times from 0.
    const auto in_order = [](const auto& keys) {
        return keys.empty() || (keys.size() >= 2 && keys.front().time == 0 &&
                                std::ranges::adjacent_find(keys, [](const auto& a, const auto& b) { return a.time >= b.time; }) == keys.end());
    };
    return !animation.tracks.empty() && std::ranges::all_of(animation.tracks, [&](const BoneTrack& track) {
        return in_order(track.rotations) && in_order(track.positions) &&
               std::ranges::all_of(track.positions, [](const PositionKey& key) { return isNumber(key.position) && std::isfinite(key.original_span); });
    });
}

// All numbers in `list` are below `size`.
template <typename List>
bool areBelow(const List& list, std::size_t size) {
    return std::all_of(list.begin(), list.end(), [&](std::uint32_t number) { return number < size; });
}

bool isInside(const ListPart& part, std::size_t size) { return std::size_t(part.first) + part.count <= size; }

bool isUsable(const Assets& assets, const WorldCell& cell) {
    if (!cell.exists) {
        return cell.squares.empty() && cell.mesh.indices.empty() && cell.scenery.empty();
    }
    const GroundMesh& mesh = cell.mesh;
    if (cell.squares.size() != std::size_t(WorldCell::SQUARES) * WorldCell::SQUARES || mesh.colors.size() != mesh.vertices.size() * 4 ||
        !areBelow(mesh.indices, mesh.vertices.size()) || !areBelow(cell.wall_numbers, cell.walls.size()) ||
        !areBelow(cell.scenery_numbers, cell.scenery.size()) || !isNumber(cell.middle) || !isNumber(cell.lowest) || !isNumber(cell.highest)) {
        return false;
    }
    const auto all = [](const auto& list, auto is_right) { return std::all_of(list.begin(), list.end(), is_right); };
    return all(mesh.vertices, [](const Vertex& v) { return isNumber(v.position) && isNumber(v.normal) && std::isfinite(v.u) && std::isfinite(v.v); }) &&
           all(mesh.parts, [&](const GroundPart& part) {
               return part.index_count % 3 == 0 && isInside({part.first_index, part.index_count}, mesh.indices.size()) &&
                      static_cast<int>(part.surface) < SURFACE_COUNT && (part.texture.empty() || assets.textures.find(part.texture) != nullptr);
           }) &&
           all(cell.ground_triangles, [&](const auto& triangle) { return areBelow(triangle, cell.ground_corners.size()); }) &&
           all(cell.ground_groups, [&](const GroundGroup& group) {
               return isInside({group.first_triangle, group.triangle_count}, cell.ground_triangles.size()) && static_cast<int>(group.surface) < SURFACE_COUNT;
           }) &&
           all(cell.walls, [](const Wall& w) { return isNumber(w.a) && isNumber(w.b) && isNumber(w.c) && std::isfinite(w.height) && std::isfinite(w.thickness); }) &&
           all(cell.scenery, [&](const SceneryItem& item) {
               return item.kind >= 0 && item.kind < static_cast<int>(assets.world.object_kinds.size()) && isNumber(item.position) &&
                      std::isfinite(item.radius) && std::isfinite(item.height);
           }) &&
           all(cell.squares, [&](const CellSquare& square) {
               return isInside(square.ground, cell.ground_groups.size()) && isInside(square.walls, cell.wall_numbers.size()) &&
                      isInside(square.scenery, cell.scenery_numbers.size());
           });
}

bool isUsable(const Assets& assets, const WorldMap& world) {
    const std::vector<RoadNode>& nodes = world.roads.nodes;
    return world.cells.size() == std::size_t(world.width) * world.width &&
           std::all_of(world.cells.begin(), world.cells.end(), [&](const WorldCell& cell) { return isUsable(assets, cell); }) &&
           areBelow(world.roads.ends, nodes.size()) && std::all_of(nodes.begin(), nodes.end(), [&](const RoadNode& node) {
               return std::isfinite(node.x) && std::isfinite(node.y) && areBelow(node.next_roads, world.roads.ends.size());
           }) && std::all_of(world.pickup_places.begin(), world.pickup_places.end(), [](const PickupPlace& place) { return isNumber(place.position); });
}

bool areUsable(const Assets& assets) {
    const auto check = [&](const auto& list) {
        return std::all_of(list.begin(), list.end(), [&](const auto& entry) { return isUsable(assets, entry.value); });
    };
    return check(assets.models) && check(assets.textures) && check(assets.sprites) && check(assets.fonts) && check(assets.tracks) &&
           check(assets.animations) &&
           isUsable(assets, assets.world);
}

bool isSame(const Vertex& a, const Vertex& b) {
    return a.position.x == b.position.x && a.position.y == b.position.y && a.position.z == b.position.z && a.normal.x == b.normal.x &&
           a.normal.y == b.normal.y && a.normal.z == b.normal.z && a.u == b.u && a.v == b.v;
}

bool isSame(const Model& a, const Model& b) {
    return std::equal(a.levels.begin(), a.levels.end(), b.levels.begin(), b.levels.end(), [](const DetailLevel& x, const DetailLevel& y) {
        return x.indices == y.indices && x.bones.size() == y.bones.size() && x.parts.size() == y.parts.size() &&
               std::equal(x.vertices.begin(), x.vertices.end(), y.vertices.begin(), y.vertices.end(),
                          [](const Vertex& v, const Vertex& w) { return isSame(v, w); }) &&
               std::equal(x.parts.begin(), x.parts.end(), y.parts.begin(),
                          [](const ModelPart& p, const ModelPart& q) { return p.texture == q.texture && p.bone == q.bone && p.first_index == q.first_index; });
    });
}
bool isSame(const Texture& a, const Texture& b) { return a == b; }

bool isSame(const WorldMap& a, const WorldMap& b) {
    return a.width == b.width && a.roads.ends == b.roads.ends && std::equal(a.cells.begin(), a.cells.end(), b.cells.begin(), b.cells.end(), [](const WorldCell& x, const WorldCell& y) {
        return x.exists == y.exists && x.mesh.indices == y.mesh.indices && x.mesh.colors == y.mesh.colors && x.ground_triangles == y.ground_triangles &&
               x.wall_numbers == y.wall_numbers && x.scenery_numbers == y.scenery_numbers && x.scenery.size() == y.scenery.size() &&
               std::equal(x.mesh.vertices.begin(), x.mesh.vertices.end(), y.mesh.vertices.begin(), y.mesh.vertices.end(),
                          [](const Vertex& v, const Vertex& w) { return isSame(v, w); });
    });
}

template <typename T>
bool isSame(const ContentList<T>& a, const ContentList<T>& b) {
    return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](const auto& x, const auto& y) { return x.id == y.id && isSame(x.value, y.value); });
}

void testByteOrders(const Bytes& rom) {
    Bytes pairs = rom;
    Bytes fours = rom;
    for (std::size_t i = 0; i < rom.size(); i += 2) {
        std::swap(pairs[i], pairs[i + 1]);
    }
    for (std::size_t i = 0; i < rom.size(); i += 4) {
        std::reverse(fours.begin() + static_cast<std::ptrdiff_t>(i), fours.begin() + static_cast<std::ptrdiff_t>(i) + 4);
    }
    const auto gives_rom = [&](Bytes file) {
        const std::optional<Rom> checked = Rom::check(std::move(file));
        return checked && std::equal(rom.begin(), rom.end(), checked->bytes().begin(), checked->bytes().end());
    };
    expect(gives_rom(rom) && gives_rom(pairs) && gives_rom(fours), "all three byte orders give the same ROM");
    Bytes changed = rom;
    changed[0x1000000] ^= 1;
    expect(!Rom::check(changed) && !Rom::check(Bytes(rom.begin(), rom.end() - 1)), "one wrong bit or a missing byte is noticed");
}

void testContents(const Assets& assets) {
    // The original's tables: 373 numbers for models, two of them empty; 10 + 5 + 3 + 11 bikes; 6 bodies;
    // 13 weapons, 5 marks on the ground, 2 parts of the speedometer.
    expect(assets.left_out == 0, "nothing is left out");
    expect(assets.models.size() == 371 + 29 + 6 + 13 + 5 + 2, "426 models");
    const auto from = [&](int first, int last) {
        return std::count_if(assetNames().begin(), assetNames().end(), [&](const AssetName& asset) {
            return asset.kind == AssetKind::TEXTURE && asset.number >= first && asset.number <= last && assets.textures.find(baseId(asset.kind, asset.number)) != nullptr;
        });
    };
    expect(from(0, 999) == 926 && from(1000, 1299) == SKIN_COUNT * 4 && from(1300, 1304) == 5, "926 textures for the ground, 272 of skins, 5 of letters");
    expect(assets.bike_tunings.size() == 29, "29 bikes to ride");
    const BikeTuning* const first_bike = assets.bike_tunings.find(*TextId::parse("base:bike_dumoto_500"));
    expect(first_bike != nullptr && first_bike->bike.max_rpm == 8250 && first_bike->bike.max_gear == 5 && first_bike->bike.max_slide_time == 1.1f &&
               first_bike->body.mass == 175 && first_bike->body.friction_kind == FrictionKind::MACHINE && first_bike->body.sphere_count == 3,
           "the DuMoto 500's numbers are at their places");
    const BikeStats* const first_stats = assets.bike_stats.find(*TextId::parse("base:bike_dumoto_500"));
    expect(assets.bike_stats.size() == 29 && first_stats != nullptr && first_stats->acceleration == 3 && first_stats->handling == 20 && first_stats->durability == 40,
           "and so are the shop's ratings");
    expect(assets.sprites.size() == 212, "212 sprites (216 numbers, 4 of them empty)");
    const auto bones = [&](AnimNumber number) {
        const Animation* const animation = assets.animations.find(baseId(number));
        return animation == nullptr ? 0 : static_cast<int>(animation->tracks.size());
    };
    expect(assets.animations.size() == 85 + 24 && bones(ANIM_RIDER_SPORT_LEAN) == RIDER_BONE_COUNT && bones(ANIM_RIDER_SPORT_SLOW) == RIDER_BONE_COUNT &&
               bones(ANIM_WEAPON_SPORT_WEAPON) == 1 && bones(ANIM_WEAPON_SPORT_CHAIN) == WEAPON_BONE_COUNT,
           "85 animations of people and 24 of weapons");
    expect(areUsable(assets), "no index is out of range, no number endless");

    int missing = 0;
    int other_name = 0;
    std::size_t names = 0;
    for (const AssetName& asset : assetNames()) {
        if (asset.kind == AssetKind::SOUND || asset.kind == AssetKind::SONG) {
            continue;  // tests/audio/sound_rom_test.cpp
        }
        names++;
        const TextId id = baseId(asset.kind, asset.number);
        if (asset.kind == AssetKind::MODEL) {
            const Model* const model = assets.models.find(id);
            missing += model == nullptr;
            const Texture* const texture = model == nullptr ? nullptr : assets.textures.find(model->levels[0].parts[0].texture);
            other_name += texture != nullptr && texture->original_name != asset.original_name;
        } else if (asset.kind == AssetKind::FONT) {
            missing += assets.fonts.find(id) == nullptr;
        } else if (asset.kind == AssetKind::TRACK) {
            const Track* const track = assets.tracks.find(id);
            missing += track == nullptr;
            other_name += track != nullptr && track->title != asset.original_name;
        } else if (asset.kind == AssetKind::ANIM) {
            missing += assets.animations.find(id) == nullptr;
        } else {
            const Texture* const texture = (asset.kind == AssetKind::TEXTURE ? assets.textures : assets.sprites).find(id);
            missing += texture == nullptr;
            other_name += texture != nullptr && texture->original_name != asset.original_name;
        }
    }
    expect(missing == 0 && names == assets.models.size() + assets.textures.size() + assets.sprites.size() + assets.fonts.size() + assets.tracks.size() + assets.animations.size(),
           "every asset has its line in the list of names, and every line its asset");
    expect(other_name == 0, "the original's names are those in the list");

    const auto length = [&](ModelNumber number) {
        const Model* const model = assets.models.find(baseId(number));
        return model == nullptr ? 0.0f : std::max(model->highest.x - model->lowest.x, model->highest.y - model->lowest.y);
    };
    const auto height = [&](ModelNumber number) {
        const Model* const model = assets.models.find(baseId(number));
        return model == nullptr ? 0.0f : model->highest.z - model->lowest.z;
    };
    std::printf("      bike %.2f m, taxi %.2f m, train engine %.2f m long; pedestrian %.2f m, stop sign %.2f m, blimp %.2f m high\n",
                length(MODEL_BIKE_FIRECRACKER_900), length(MODEL_CAR_TAXI), length(MODEL_TRAIN_ENGINE), height(MODEL_PEDESTRIAN), height(MODEL_SIGN_STOP), height(MODEL_BLIMP));
    float largest = 0;
    for (const auto& entry : assets.models) {
        const Model& model = entry.value;
        largest = std::max({largest, model.highest.x - model.lowest.x, model.highest.y - model.lowest.y, model.highest.z - model.lowest.z});
    }
    std::printf("      the largest model: %.1f m\n", largest);
    expect(length(MODEL_BIKE_FIRECRACKER_900) > 1 && length(MODEL_BIKE_FIRECRACKER_900) < 3 && height(MODEL_PEDESTRIAN) > 1.4f && height(MODEL_PEDESTRIAN) < 2.2f && largest < 500, "sizes are sensible");
}

void testWorld(const Assets& assets) {
    const WorldMap& world = assets.world;
    std::size_t cells = 0, triangles = 0, vertices = 0, corners = 0, physics_triangles = 0, walls = 0, scenery = 0, copies = 0;
    int misplaced = 0;
    int without_model = 0;
    const float cell_size = static_cast<float>(world.cell_size) / GROUND_UNITS_PER_METRE;
    for (int x = 0; x < world.width; x++) {
        for (int y = 0; y < world.width; y++) {
            const WorldCell& cell = world.cell(x, y);
            if (!cell.exists) {
                continue;
            }
            cells++;
            triangles += cell.mesh.indices.size() / 3;
            vertices += cell.mesh.vertices.size();
            corners += cell.ground_corners.size();
            physics_triangles += cell.ground_triangles.size();
            walls += cell.walls.size();
            const auto middle = [&](int column) { return (static_cast<float>(column) + 0.5f - static_cast<float>(world.width) / 2) * cell_size; };
            misplaced += cell.middle.x != middle(x) || cell.middle.y != middle(y);
            for (const SceneryItem& item : cell.scenery) {
                scenery += item.is_here;
                copies += !item.is_here;
                const bool is_inside = std::abs(item.position.x - cell.middle.x) <= cell_size / 2 && std::abs(item.position.y - cell.middle.y) <= cell_size / 2;
                misplaced += is_inside != item.is_here;
                without_model += assets.models.find(item.model) == nullptr;
            }
        }
    }
    std::printf("      %zu cells of %d x %d with %zu triangles, %zu vertices and %zu things; for the physics %zu corners, %zu triangles, %zu walls\n", cells,
                world.width, world.width, triangles, vertices, scenery, corners, physics_triangles, walls);
    expect(world.width == 70 && world.cell_size == 1000 && cells == 3289 && triangles == 213170 && scenery == 2718 && copies == 1539, "the whole world is there");
    expect(misplaced == 0, "cells lie where the grid says, and things in their cells");
    const auto others = std::ranges::find_if(world.object_kinds, &ObjectKind::only_moves);
    expect(without_model == 0 && others - world.object_kinds.begin() == 295, "everything beside the roads has its model");
    std::set<TextId> kinds;
    for (const ObjectKind& kind : world.object_kinds) {
        kinds.insert(kind.model);
    }
    expect(std::all_of(others, world.object_kinds.end(), [](const ObjectKind& kind) { return kind.only_moves; }) && std::ranges::all_of(assets.models, [&](const auto& model) { return kinds.contains(model.id); }), "and after those comes every other model, for scripts");
    expect(corners == 430598 && physics_triangles == 447353 && walls == 43465, "the physics has its ground and walls");
    expect(world.roads.ends.size() == 256 && world.roads.nodes.size() == 3054 && world.pickup_places.size() == 114, "128 roads and 114 things to pick up");

    const bool roads_fit = std::all_of(assets.tracks.begin(), assets.tracks.end(), [&](const auto& track) {
        return !track.value.road_ends.empty() && areBelow(track.value.road_ends, world.roads.ends.size());
    });
    expect(assets.tracks.size() == 58 && roads_fit, "58 tracks on roads that exist");
    std::map<int, int> tracks_in;  // by area
    bool stays = true;
    for (const auto& [id, track] : assets.tracks) {
        const int area = world.areaAt(track.start.x, track.start.y);
        tracks_in[area]++;
        stays &= area != WorldCell::NO_AREA && area == world.areaAt(track.finish.x, track.finish.y);
    }
    const int island = world.areaAt(assets.tracks[0].value.start.x, assets.tracks[0].value.start.y);
    expect(stays && tracks_in.size() == 6 && tracks_in[island] == 53, "53 tracks on the island, and 5 arenas with one each");

    std::string characters[3];
    int outside = 0;
    for (std::size_t i = 0; i < assets.fonts.size(); i++) {
        for (const auto& [character, glyph] : assets.fonts[static_cast<std::uint32_t>(i)].value.glyphs) {
            if (!glyph.texture.empty()) {
                characters[i % 3] += static_cast<char>(character);
                const Texture* const texture = assets.textures.find(glyph.texture);
                outside += texture == nullptr || glyph.left + glyph.width > texture->width || glyph.top + glyph.height > texture->height;
            }
        }
        std::printf("      %s: %s\n", assets.fonts[static_cast<std::uint32_t>(i)].id.text().c_str(), characters[i % 3].c_str());
    }
    expect(assets.fonts.size() == 3 && characters[1] == "+-.0123456789" && outside == 0, "three fonts, all letters inside their pictures");
}

// Where a ROM is most interesting to damage: just behind what looks like the start of something.
std::vector<std::size_t> findHeaders(const Bytes& rom) {
    std::vector<std::size_t> headers;
    const auto search = [&](std::size_t start, std::size_t end) {
        for (std::size_t i = start; i < end; i += 4) {
            const int type = rom[i + 3];
            if (rom[i] == 0 && rom[i + 1] == 0 && rom[i + 2] == 0 && ((type >= 0x10 && type <= 0x1A) || (type >= 0x40 && type <= 0x47))) {
                headers.push_back(i);
            }
        }
    };
    search(0xB7900, 0x162A00);     // bikes
    search(0x162A00, 0x18B280);    // animations of people
    search(0x12F77C0, 0x12FA240);  // and of weapons
    search(0x18B280, 0x190000);    // decals, the start of the track file
    search(0xF6C440, 0x1265C40);   // skins, letters, models
    search(0x12FA240, 0x1303200);  // weapons
    for (std::size_t i = 0x1E08690; i < 0x1E0A7B0; i += 0x20) {
        headers.push_back(i);  // sprites
    }
    // The world's cells: their headers are found by their type, 0x3F, their parts by 0x3D. Then lists
    // that are short enough to damage anywhere.
    for (std::size_t i = 0x190000; i < 0xF6C440; i += 4) {
        if (rom[i] == 0 && rom[i + 1] == 0 && rom[i + 2] == 0 && (rom[i + 3] == 0x3F || rom[i + 3] == 0x3D)) {
            headers.push_back(i);
        }
    }
    for (const auto& [start, end] : {std::pair(0x9DDC0, 0x9E680), {0xAA4C0, 0xB7900}, {0x1265C40, 0x12F77C0}, {0x1303200, 0x1305500}}) {
        for (int i = start; i < end; i += 0x60) {
            headers.push_back(static_cast<std::size_t>(i));
        }
    }
    return headers;
}

// Converts ROMs with random damage. What comes out must still be usable.
int countUnusable(const Bytes& rom, const std::vector<std::size_t>& headers, unsigned seed, int tries, long long& left_out) {
    std::mt19937 random(seed);
    Bytes damaged = rom;
    int unusable = 0;
    for (int i = 0; i < tries; i++) {
        std::vector<std::size_t> places(1 + random() % 200);
        for (std::size_t& place : places) {
            place = random() % 4 == 0 ? random() % rom.size() : headers[random() % headers.size()] + random() % 0x60;
            damaged[place] = static_cast<std::uint8_t>(random() % 3 == 0 ? 0xFF : random());
        }
        const Assets assets = convertAssets(damaged);
        left_out += assets.left_out;
        unusable += !areUsable(assets);
        for (const std::size_t place : places) {
            damaged[place] = rom[place];
        }
    }
    return unusable;
}

void testDamage(const Bytes& rom, int tries) {
    constexpr int THREADS = 4;
    setLogLevel(static_cast<LogLevel>(LOG_LEVEL_ERROR + 1));  // a line for each damaged asset would be far too many
    const std::vector<std::size_t> headers = findHeaders(rom);
    std::vector<std::thread> threads;
    int unusable[THREADS] = {};
    long long left_out[THREADS] = {};
    for (int i = 0; i < THREADS; i++) {
        threads.emplace_back([&, i] { unusable[i] = countUnusable(rom, headers, static_cast<unsigned>(i), tries / THREADS, left_out[i]); });
    }
    for (std::thread& thread : threads) {
        thread.join();
    }
    std::printf("      %d damaged ROMs, %lld assets left out\n", tries, left_out[0] + left_out[1] + left_out[2] + left_out[3]);
    expect(std::count(unusable, unusable + THREADS, 0) == THREADS, "damaged ROMs never crash it, and what comes out is usable");
}

}  // namespace

// Whole buildings again, from the triangles of the ground.
void testBuildings(const Assets& assets) {
    const std::vector<Building> buildings = findBuildings(assets.world);
    std::set<TextId> pictures;
    bool are_whole = true;
    for (const Building& building : buildings) {
        for (const ModelPart& part : building.model.levels.front().parts) {
            pictures.insert(part.texture);
        }
        const Vec3f lowest = building.model.lowest, highest = building.model.highest;
        are_whole &= pictures.contains(building.texture) && lowest.z == 0 && highest.z > 0 && std::abs(lowest.x + highest.x) < 0.01f && std::abs(lowest.y + highest.y) < 0.01f;
    }
    std::printf("      %zu different buildings with %zu pictures\n", buildings.size(), pictures.size());
    expect(buildings.size() > 100 && are_whole, "each building stands on the ground, around its middle");
    expect(std::ranges::all_of(wallTextures(assets.world), [&](const WallTexture& wall) { return pictures.contains(wall.id) || usualWindows(*assets.textures.find(wall.id)).empty(); }),
           "every wall with windows is on one of them");
}

// Every bike that somebody rides has loose wheels and more.
void testPieces(const Assets& assets) {
    std::size_t least = MOST_LOOSE_PIECES, most = 0;
    for (const auto& [id, tuning] : assets.bike_tunings) {
        const auto found = assets.model_pieces.find(*TextId::parse("base:model_" + id.text().substr(5)));
        const std::vector<ThingPiece> pieces = found != assets.model_pieces.end() ? found->second : std::vector<ThingPiece>();
        least = std::min(least, pieces.size());
        most = std::max(most, pieces.size());
        // The wheels of the DMG 750 don't turn, so nothing tells that they are some.
        expect(std::ranges::count(pieces, true, &ThingPiece::is_wheel) == (id.text() == "base:bike_dmg_750" ? 0 : 2), (id.text() + ": both wheels are pieces of their own").c_str());
    }
    std::printf("      the bikes have %zu to %zu pieces\n", least, most);
}

int main(int argc, char** argv) {
    keepErrorsQuiet();
    const std::string path = argc > 1 ? argv[1] : TEST_ROM;
    if (path.empty()) {
        std::printf("skipped: no ROM. Give it as an argument, or to CMake as OR64_TEST_ROM.\n");
        return 0;
    }
    const double memory_before = memoryInMegabytes(false);
    Clock::time_point start = Clock::now();
    Bytes file = readWholeFile(path);
    const double read_time = millisecondsSince(start);
    start = Clock::now();
    std::optional<Assets> assets = loadAssets(std::move(file));
    const double load_time = millisecondsSince(start);
    if (!assets) {
        std::printf("WRONG %s isn't the ROM of Road Rash 64 (USA)\n", path.c_str());
        return 1;
    }
    std::printf("      reading %.0f ms, checking and converting %.0f ms; %.1f MB kept, %.1f MB at most\n", read_time, load_time,
                memoryInMegabytes(false) - memory_before, memoryInMegabytes(true) - memory_before);
    testContents(*assets);
    testWorld(*assets);
    testBuildings(*assets);
    testPieces(*assets);

    file = readWholeFile(path);
    testByteOrders(file);
    const std::optional<Rom> rom = Rom::check(std::move(file));
    const Bytes bytes(rom->bytes().begin(), rom->bytes().end());
    start = Clock::now();
    const Assets again = convertAssets(bytes);
    std::printf("      converting alone: %.0f ms\n", millisecondsSince(start));
    expect(isSame(assets->models, again.models) && isSame(assets->textures, again.textures) && isSame(assets->sprites, again.sprites) && isSame(assets->world, again.world), "converting twice gives the same");
    testDamage(bytes, argc > 2 ? std::atoi(argv[2]) : 1000);
    return finishTest("rom_test");
}
