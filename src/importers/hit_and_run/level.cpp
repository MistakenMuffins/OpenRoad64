#include "level.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

#include "scene.hpp"

using namespace p3d;

namespace {

constexpr float FENCE_BELOW = 5, FENCE_ABOVE = 25;
constexpr int CYLINDER_SIDES = 8;

// What the game's kinds of ground are called in our maps, by their numbers.
constexpr std::array<const char*, 8> GROUND_NAMES = {"road", "grass", "dirt", "dirt", "water", "rock", "building", "dirt"};
constexpr std::uint8_t KIND_BITS = 0x7F;  // the other one: it is inside of a building
constexpr const char* WALL_NAME = "wall";

// The things that stand in several places: a branch of the scene with a matrix for each.
void addPlaces(const Chunk& chunk, const Matrix& outer, std::vector<Matrix>& places) {
    Matrix here = outer;
    if (chunk.kind == SCENE_PLACE) {
        Reader reader(chunk.data);
        reader.name();
        reader.u32();
        here = readMatrix(reader).then(outer);
    } else if (chunk.kind == SCENE_DRAWN) {
        places.push_back(here);
    }
    for (const Chunk& part : chunk.parts) {
        addPlaces(part, here, places);
    }
}

std::vector<Matrix> placesOf(const Chunk& thing) {
    std::vector<Matrix> places;
    for (const Chunk& part : thing.parts) {
        if (part.kind != ANIMATED_THING) {
            addPlaces(part, Matrix(), places);
        }
    }
    return places;
}

bool isPlacedThing(const Chunk& chunk) { return chunk.kind == BREAKABLES || chunk.kind == PLACED_THINGS || chunk.kind == STATIC_THINGS || chunk.kind == ANIMATED_THINGS; }

// --- What one crashes into ---

using Triangle = std::array<Vec3f, 3>;

Vec3f normalOf(const Triangle& t) { return RR_vec3Cross(RR_vec3Sub(t[1], t[0]), RR_vec3Sub(t[2], t[0])); }

class SolidShapes {
public:
    // The solid part of a thing around its own origin. `chunk` is any that has some inside.
    void read(const Chunk& chunk) {
        switch (chunk.kind) {
        case SOLID_BOX: addBox(chunk); break;
        case SOLID_CYLINDER: addCylinder(chunk); break;
        case SOLID_BALL: addBall(chunk); break;
        case MESH:
        case SKIN: break;
        default:
            for (const Chunk& part : chunk.parts) {
                read(part);
            }
        }
    }
    const std::vector<Triangle>& triangles() const { return m_triangles; }

private:
    static std::vector<Vec3f> vectorsOf(const Chunk& chunk, std::size_t count) {
        std::vector<Vec3f> vectors;
        for (const Chunk& part : chunk.parts) {
            if (part.kind == SOLID_VECTOR) {
                vectors.push_back(Reader(part.data).vec());
            }
        }
        vectors.resize(std::max(vectors.size(), count));
        return vectors;
    }
    // Four corners in a circle; `middle` is that of the whole shape, so that it faces away from there.
    void addSide(const Vec3f& middle, const Vec3f& a, const Vec3f& b, const Vec3f& c, const Vec3f& d) {
        for (Triangle triangle : {Triangle{a, b, c}, Triangle{a, c, d}}) {
            if (RR_vec3Dot(normalOf(triangle), RR_vec3Sub(triangle[0], middle)) < 0) {
                std::swap(triangle[1], triangle[2]);
            }
            m_triangles.push_back(triangle);
        }
    }
    void addBlock(const Vec3f& middle, const std::array<Vec3f, 3>& half) {
        for (std::size_t axis = 0; axis < 3; axis++) {
            const Vec3f &out = half[axis], &u = half[(axis + 1) % 3], &v = half[(axis + 2) % 3];
            for (const float side : {-1.0f, 1.0f}) {
                const Vec3f face = RR_vec3Add(middle, RR_vec3Scale(out, side));
                const Vec3f sum = RR_vec3Add(u, v), difference = RR_vec3Sub(u, v);
                addSide(middle, RR_vec3Add(face, sum), RR_vec3Add(face, difference), RR_vec3Sub(face, sum), RR_vec3Sub(face, difference));
            }
        }
    }
    void addBox(const Chunk& chunk) {
        const Vec3f sizes = Reader(chunk.data).vec();
        const std::vector<Vec3f> v = vectorsOf(chunk, 4);
        addBlock(v[0], {RR_vec3Scale(v[1], sizes.x), RR_vec3Scale(v[2], sizes.y), RR_vec3Scale(v[3], sizes.z)});
    }
    void addBall(const Chunk& chunk) {
        const float radius = Reader(chunk.data).f32();
        addBlock(vectorsOf(chunk, 1)[0], {Vec3f{radius, 0, 0}, Vec3f{0, radius, 0}, Vec3f{0, 0, radius}});
    }
    void addCylinder(const Chunk& chunk) {
        Reader reader(chunk.data);
        const float radius = reader.f32(), half_length = reader.f32();
        const std::vector<Vec3f> v = vectorsOf(chunk, 2);
        const Vec3f &middle = v[0], axis = v[1];
        Vec3f side = RR_vec3Cross(axis, std::fabs(axis.y) > 0.9f ? Vec3f{1, 0, 0} : Vec3f{0, 1, 0});
        RR_vec3Normalize(side);
        const Vec3f other = RR_vec3Cross(axis, side), along = RR_vec3Scale(axis, half_length);
        const auto rim = [&](int number) {
            const float angle = static_cast<float>(number) * 6.2831853f / CYLINDER_SIDES;
            return RR_vec3Add(middle, RR_vec3Add(RR_vec3Scale(side, std::cos(angle) * radius), RR_vec3Scale(other, std::sin(angle) * radius)));
        };
        for (int i = 0; i < CYLINDER_SIDES; i++) {
            const Vec3f a = rim(i), b = rim(i + 1);
            addSide(middle, RR_vec3Sub(a, along), RR_vec3Sub(b, along), RR_vec3Add(b, along), RR_vec3Add(a, along));
            for (const Vec3f& end : {along, RR_vec3Scale(along, -1)}) {
                addSide(middle, RR_vec3Add(middle, end), RR_vec3Add(a, end), RR_vec3Add(b, end), RR_vec3Add(b, end));
            }
        }
    }

    std::vector<Triangle> m_triangles;
};

void addSolid(GlbWriter& glb, const char* name, const Triangle& triangle, const Matrix& place = {}) {
    const bool is_turned = !place.isMirrored();
    const auto cornerOf = [&](std::size_t i) { return GlbCorner{toGlb(place.place(triangle[i])), 0, 0, {}}; };
    glb.addTriangle({name, "", GlbAlpha::SOLID, false}, {cornerOf(0), cornerOf(is_turned ? 2 : 1), cornerOf(is_turned ? 1 : 2)});
}

template <typename Use>
void forGround(const Chunk& chunk, Use use) {
    Reader reader(chunk.data);
    std::vector<std::uint32_t> numbers(std::min<std::size_t>(reader.u32(), chunk.data.size() / 4));
    for (std::uint32_t& number : numbers) {
        number = reader.u32();
    }
    std::vector<Vec3f> places(std::min<std::size_t>(reader.u32(), chunk.data.size() / 12));
    for (Vec3f& place : places) {
        place = reader.vec();
    }
    const Chunk* const kinds = chunk.find(SURFACE_KINDS);
    const Bytes kind_of = kinds != nullptr && kinds->data.size() > 8 ? kinds->data.subspan(8) : Bytes();
    for (std::size_t i = 0; i + 2 < numbers.size(); i += 3) {
        if (std::max({numbers[i], numbers[i + 1], numbers[i + 2]}) >= places.size()) {
            continue;
        }
        Triangle triangle = {places[numbers[i]], places[numbers[i + 1]], places[numbers[i + 2]]};
        if (normalOf(triangle).y < 0) {  // the game asks how high the ground is here, and doesn't care which way it faces
            std::swap(triangle[1], triangle[2]);
        }
        const std::size_t kind = i / 3 < kind_of.size() ? kind_of[i / 3] & KIND_BITS : 0;
        use(triangle, kind < GROUND_NAMES.size() ? GROUND_NAMES[kind] : GROUND_NAMES[0]);
    }
}

void addFences(GlbWriter& glb, const Chunk& fences) {
    for (const Chunk& fence : fences.parts) {
        if (fence.kind != FENCE) {
            continue;
        }
        Reader reader(fence.data);
        const Vec3f start = reader.vec(), end = reader.vec(), out = reader.vec();
        const float low = std::min(start.y, end.y) - FENCE_BELOW, high = std::max(start.y, end.y) + FENCE_ABOVE;
        const Vec3f a = {start.x, low, start.z}, b = {end.x, low, end.z}, c = {end.x, high, end.z}, d = {start.x, high, start.z};
        for (Triangle triangle : {Triangle{a, b, c}, Triangle{a, c, d}}) {
            if (RR_vec3Dot(normalOf(triangle), out) < 0) {
                std::swap(triangle[1], triangle[2]);
            }
            addSolid(glb, WALL_NAME, triangle);
        }
    }
}

void addSolidThing(GlbWriter& glb, const Chunk& thing) {
    constexpr std::uint32_t STANDS_FAST = 2;
    const Chunk* const behavior = thing.find(BEHAVIOR);
    if (behavior == nullptr || Reader(behavior->data).u32() != STANDS_FAST) {
        return;  // it breaks or falls over in that game, also in the middle of a race's way: here one rides through
    }
    SolidShapes shapes;
    shapes.read(thing);
    for (const Matrix& place : placesOf(thing)) {
        for (const Triangle& triangle : shapes.triangles()) {
            addSolid(glb, WALL_NAME, triangle, place);
        }
    }
}

// --- The light on whoever rides there ---

class GroundLight {
public:
    explicit GroundLight(const GlbWriter& seen) {
        seen.forEach([&](const GlbMaterial&, const std::array<GlbCorner, 3>& corners) {
            const Triangle triangle = {corners[0].place, corners[1].place, corners[2].place};
            const Vec3f normal = normalOf(triangle);
            if (normal.y > FLAT * RR_vec3Length(normal)) {
                std::ranges::for_each(corners, [&](const GlbCorner& corner) { add(corner); });
            }
        });
    }

    std::array<std::uint8_t, 4> at(const Vec3f& place) {
        const auto [known, is_new] = m_known.try_emplace(cellOf(place));
        if (is_new) {
            known->second = meanAround(known->first);
        }
        return known->second;
    }

private:
    using Cell = std::array<int, 3>;
    std::array<std::uint8_t, 4> meanAround(const Cell& middle) const {
        Sum sum;
        for (int reach = 1; reach <= FARTHEST && sum.count == 0; reach++) {
            for (int x = -reach; x <= reach; x++) {
                for (int y = -1; y <= 1; y++) {
                    for (int z = -reach; z <= reach; z++) {
                        if (const auto cell = m_cells.find({middle[0] + x, middle[1] + y, middle[2] + z}); cell != m_cells.end()) {
                            sum.add(cell->second);
                        }
                    }
                }
            }
        }
        std::array<std::uint8_t, 4> color = {255, 255, 255, 255};
        for (std::size_t i = 0; i < 3 && sum.count > 0; i++) {
            color[i] = static_cast<std::uint8_t>(255 - SHADE * (255 - sum.parts[i] / sum.count));
        }
        return color;
    }

    struct Sum {
        std::array<float, 3> parts{};
        float count = 0;
        void add(const Sum& other) {
            for (std::size_t i = 0; i < 3; i++) {
                parts[i] += other.parts[i];
            }
            count += other.count;
        }
    };
    static constexpr float FLAT = 0.7f, WIDTH = 4, HEIGHT = 3;  // metres
    static constexpr float SHADE = 0.35f;                       // how much of the ground's own shade counts
    static constexpr int FARTHEST = 3;                          // cells

    static Cell cellOf(const Vec3f& place) { return {static_cast<int>(std::floor(place.x / WIDTH)), static_cast<int>(std::floor(place.y / HEIGHT)), static_cast<int>(std::floor(place.z / WIDTH))}; }
    void add(const GlbCorner& corner) { m_cells[cellOf(corner.place)].add({{static_cast<float>(corner.color[0]), static_cast<float>(corner.color[1]), static_cast<float>(corner.color[2])}, 1}); }

    std::map<Cell, Sum> m_cells;
    std::map<Cell, std::array<std::uint8_t, 4>> m_known;
};

// --- The overview ---

constexpr int OVERVIEW_SIZE = 512;
constexpr float OVERVIEW_EDGE = 16;  // pixels

struct Overview {
    Picture picture = {OVERVIEW_SIZE, OVERVIEW_SIZE, std::vector<std::uint8_t>(std::size_t{4} * OVERVIEW_SIZE * OVERVIEW_SIZE)};
    std::vector<float> heights = std::vector<float>(std::size_t{OVERVIEW_SIZE} * OVERVIEW_SIZE, std::numeric_limits<float>::lowest());
    float left = 0, top = 0, scale = 1;  // pixels a metre

    float across(const Vec3f& place) const { return (place.x - left) * scale + OVERVIEW_EDGE; }
    float down(const Vec3f& place) const { return (top - place.z) * scale + OVERVIEW_EDGE; }

    void paint(int x, int y, const std::array<float, 3>& color) {
        std::uint8_t* const pixel = &picture.rgba[(static_cast<std::size_t>(y) * OVERVIEW_SIZE + static_cast<std::size_t>(x)) * 4];
        for (std::size_t i = 0; i < 3; i++) {
            pixel[i] = static_cast<std::uint8_t>(std::clamp(color[i], 0.0f, 255.0f));
        }
        pixel[3] = 255;
    }
    void add(const Triangle& triangle, std::array<float, 3> color) {
        Vec3f normal = normalOf(triangle);
        RR_vec3Normalize(normal);
        const float light = 0.55f + 0.45f * std::clamp(normal.y * 0.8f + normal.x * 0.4f + normal.z * 0.3f, 0.0f, 1.0f);
        for (float& part : color) {
            part *= light;
        }
        const std::array<float, 3> x = {across(triangle[0]), across(triangle[1]), across(triangle[2])}, y = {down(triangle[0]), down(triangle[1]), down(triangle[2])};
        const float area = (x[1] - x[0]) * (y[2] - y[0]) - (y[1] - y[0]) * (x[2] - x[0]);
        if (std::fabs(area) < 1e-4f) {
            return;
        }
        const auto first = [](const std::array<float, 3>& at) { return std::clamp(static_cast<int>(std::ceil(std::ranges::min(at) - 0.5f)), 0, OVERVIEW_SIZE); };
        const auto last = [](const std::array<float, 3>& at) { return std::clamp(static_cast<int>(std::floor(std::ranges::max(at) - 0.5f)), -1, OVERVIEW_SIZE - 1); };
        for (int row = first(y); row <= last(y); row++) {
            for (int column = first(x); column <= last(x); column++) {
                const float px = static_cast<float>(column) + 0.5f, py = static_cast<float>(row) + 0.5f;
                const float b = ((px - x[0]) * (y[2] - y[0]) - (py - y[0]) * (x[2] - x[0])) / area;
                const float c = ((x[1] - x[0]) * (py - y[0]) - (y[1] - y[0]) * (px - x[0])) / area;
                const float a = 1 - b - c;
                float& height = heights[static_cast<std::size_t>(row) * OVERVIEW_SIZE + static_cast<std::size_t>(column)];
                const float here = a * triangle[0].y + b * triangle[1].y + c * triangle[2].y;
                if (std::min({a, b, c}) >= -0.001f && here > height) {
                    height = here;
                    paint(column, row, color);
                }
            }
        }
    }
    void addLine(const Vec3f& from, const Vec3f& to, float thickness, const std::array<float, 3>& color) {
        const float x = across(from), y = down(from), dx = across(to) - x, dy = down(to) - y;
        const int steps = static_cast<int>(std::max(std::fabs(dx), std::fabs(dy)) * 2) + 1;
        const int reach = static_cast<int>(std::ceil(thickness));
        for (int i = 0; i <= steps; i++) {
            const float part = static_cast<float>(i) / static_cast<float>(steps), px = x + dx * part, py = y + dy * part;
            for (int oy = -reach; oy <= reach; oy++) {
                for (int ox = -reach; ox <= reach; ox++) {
                    const int column = static_cast<int>(px) + ox, row = static_cast<int>(py) + oy;
                    if (static_cast<float>(ox * ox + oy * oy) <= thickness * thickness && column >= 0 && row >= 0 && column < OVERVIEW_SIZE && row < OVERVIEW_SIZE) {
                        paint(column, row, color);
                    }
                }
            }
        }
    }
};

std::array<float, 3> overviewColor(std::string_view ground) {
    return ground == "road"    ? std::array<float, 3>{120, 120, 128}
           : ground == "grass" ? std::array<float, 3>{104, 150, 70}
           : ground == "water" ? std::array<float, 3>{70, 120, 180}
           : ground == "dirt"  ? std::array<float, 3>{190, 165, 115}
                               : std::array<float, 3>{170, 160, 150};
}

}  // namespace

Level::Level(GameDisc& disc, int number) {
    const std::string start = "art/l" + std::to_string(number);
    for (const std::string& name : disc.filesIn(start)) {
        const std::string rest = name.substr(start.size());
        // Its regions, the zones between them, and what is always there. The others are buildings from inside, and missions.
        const bool is_part = rest.starts_with("r") || rest.starts_with("z") || rest == "_terra.p3d";
        if (is_part && rest.ends_with(".p3d") && rest.find("_dam") == std::string::npos) {
            m_files.emplace_back(disc.read(name));
        }
    }
}

GlbWriter Level::seenGround() const {
    SceneLooks looks;
    for (std::size_t i = 0; i < m_files.size(); i++) {
        looks.add(m_files[i], i);
    }
    GlbWriter glb(true);
    for (std::size_t i = 0; i < m_files.size(); i++) {
        for (const Chunk& chunk : m_files[i].chunks()) {
            if (chunk.kind == STATIC_WORLD) {
                for (const Chunk& mesh : chunk.parts) {
                    if (mesh.kind == MESH) {
                        addMesh(glb, looks, i, mesh, Matrix());
                    }
                }
            } else if (isPlacedThing(chunk)) {
                std::vector<PlacedMesh> meshes;
                for (const Chunk& part : chunk.parts) {
                    if (part.kind == MESH) {
                        meshes.push_back({&part, Matrix()});
                    } else if (const Chunk* const composite = part.kind == ANIMATED_THING ? part.find(COMPOSITE) : nullptr) {
                        meshes = meshesOf(*composite, part.parts);
                    }
                }
                for (const Matrix& place : placesOf(chunk)) {
                    for (const PlacedMesh& mesh : meshes) {
                        addMesh(glb, looks, i, *mesh.mesh, mesh.place.then(place));
                    }
                }
            }
        }
    }
    return glb;
}

GlbWriter Level::solidGround(const GlbWriter& seen) const {
    GroundLight light(seen);
    GlbWriter bare(false);
    for (const File& file : m_files) {
        for (const Chunk& chunk : file.chunks()) {
            if (chunk.kind == GROUND) {
                forGround(chunk, [&](const Triangle& triangle, const char* name) { addSolid(bare, name, triangle); });
            } else if (chunk.kind == FENCES) {
                addFences(bare, chunk);
            } else if (chunk.kind == STATIC_SOLIDS) {
                SolidShapes shapes;
                shapes.read(chunk);
                for (const Triangle& triangle : shapes.triangles()) {
                    addSolid(bare, WALL_NAME, triangle);
                }
            } else if (isPlacedThing(chunk)) {
                addSolidThing(bare, chunk);
            }
        }
    }
    GlbWriter glb(true);
    bare.forEach([&](const GlbMaterial& material, std::array<GlbCorner, 3> corners) {
        for (GlbCorner& corner : corners) {
            corner.color = light.at(corner.place);
        }
        glb.addTriangle(material, corners);
    });
    return glb;
}

Picture Level::overview(const std::vector<std::vector<Vec3f>>& ways) const {
    struct Piece {
        Triangle triangle;
        const char* name;
    };
    std::vector<Piece> pieces;
    for (const File& file : m_files) {
        for (const Chunk& chunk : file.chunks()) {
            if (chunk.kind == GROUND) {
                forGround(chunk, [&](const Triangle& triangle, const char* name) { pieces.push_back({triangle, name}); });
            }
        }
    }
    Overview view;
    float right = std::numeric_limits<float>::lowest(), bottom = std::numeric_limits<float>::max();
    view.left = bottom;
    view.top = right;
    for (const Piece& piece : pieces) {
        for (const Vec3f& corner : piece.triangle) {
            view.left = std::min(view.left, corner.x);
            right = std::max(right, corner.x);
            bottom = std::min(bottom, corner.z);
            view.top = std::max(view.top, corner.z);
        }
    }
    const float room = OVERVIEW_SIZE - 2 * OVERVIEW_EDGE, width = std::max(right - view.left, 1.0f), height = std::max(view.top - bottom, 1.0f);
    view.scale = room / std::max(width, height);
    view.left -= (room / view.scale - width) / 2;
    view.top += (room / view.scale - height) / 2;
    for (const Piece& piece : pieces) {
        view.add(piece.triangle, overviewColor(piece.name));
    }
    for (const auto& [thickness, color] : {std::pair{2.4f, std::array<float, 3>{40, 40, 46}}, std::pair{1.5f, std::array<float, 3>{245, 225, 110}}}) {
        for (const std::vector<Vec3f>& way : ways) {
            for (std::size_t i = 0; i + 1 < way.size(); i++) {
                view.addLine(way[i], way[i + 1], thickness, color);
            }
        }
    }
    return std::move(view.picture);
}
