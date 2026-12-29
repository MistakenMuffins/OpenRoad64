#include "world_map.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <limits>
#include <unordered_map>

#include "asset_names.hpp"
#include "rom_mesh.hpp"

namespace {

constexpr std::size_t MAX_THINGS = 1 << 18;  // in one cell, of any kind; the ROM has a few thousand
constexpr int SQUARE_COUNT = WorldCell::SQUARES * WorldCell::SQUARES;

// Many offsets are counted from the place where they are stored, forwards or backwards.
std::int64_t followOffset16(RomBytes file, std::int64_t at) { return at + RomReader(file, at).u16(); }
std::int64_t followOffset32(RomBytes file, std::int64_t at) { return at + RomReader(file, at).s32(); }
std::int64_t followBack16(RomBytes file, std::int64_t at) { return at - RomReader(file, at).u16(); }

Surface toSurface(int number) {
    if (number >= SURFACE_COUNT) {
        throw DamagedData(std::format("a surface of type {}", number));
    }
    return static_cast<Surface>(number);
}

template <typename T>
void checkRoom(const std::vector<T>& list, std::size_t more) {
    if (list.size() + more > MAX_THINGS) {
        throw DamagedData("far too much in one cell");
    }
}

// Of each vertex, all its triangles' normals added up. Large triangles count more.
std::vector<Vec3f> normalSums(const GroundMesh& mesh) {
    std::vector<Vec3f> sums(mesh.vertices.size());
    for (std::size_t i = 0; i < mesh.indices.size(); i += 3) {
        const Vec3f& a = mesh.vertices[mesh.indices[i]].position;
        const Vec3f& b = mesh.vertices[mesh.indices[i + 1]].position;
        const Vec3f& c = mesh.vertices[mesh.indices[i + 2]].position;
        const Vec3f normal = RR_vec3Cross(RR_vec3Sub(b, a), RR_vec3Sub(c, a));
        for (std::size_t j = i; j < i + 3; j++) {
            sums[mesh.indices[j]] = RR_vec3Add(sums[mesh.indices[j]], normal);
        }
    }
    return sums;
}

Vec3f normalOf(const Vec3f& sum) {
    const float length = std::sqrt(RR_vec3Dot(sum, sum));
    return length > 0 ? RR_vec3Scale(sum, 1 / length) : Vec3f{0, 0, 1};
}

// --- A cell's file (see GridCellData, GridPart, GridBlock ... in the decomp's obj.h) ---

struct CellHeader {
    static constexpr std::uint32_t TYPE = 0x3F;
    static constexpr std::int64_t PARTS = 0xF0;
    static constexpr std::int64_t PART_ENTRY_SIZE = 12;  // offset, size, 0

    int part_count = 0;
    int wall_count = 0;
    std::int64_t squares = 0;  // where the lists of triangles are
    std::int64_t walls = 0;    // and those of walls; 0 if there are none
    float middle_x = 0;        // in ground units
    float middle_y = 0;

    explicit CellHeader(RomReader reader) {
        if (reader.u32() != TYPE) {
            throw DamagedData("it doesn't start as a piece of the world");
        }
        reader.skip(8);
        part_count = reader.u16();
        wall_count = reader.u16();
        squares = reader.s32();
        walls = reader.s32();
        reader.skip(4);
        middle_x = reader.f32();
        middle_y = reader.f32();
        // Then a rotation that turns nothing, room for the place in the scene, the box that we measure
        // ourselves, and a bit for each texture.
    }
};

// Triangles with the same texture and surface.
struct CellPart {
    static constexpr std::int64_t MESHES = 0x18;
    static constexpr int NO_TEXTURE = 0xFFFF;

    int mesh_count = 0;
    int drawn_count = 0;  // the others come last and are only for the physics
    Surface surface = Surface::NONE;
    int texture = 0;

    explicit CellPart(RomReader reader) {
        reader.skip(0xC);
        mesh_count = reader.u16();
        drawn_count = reader.u16();
        surface = toSurface(reader.u16());
        texture = reader.u16();
    }
};

// The lists of triangles for the squares: their count, then an offset to each, from here.
struct SquareLists {
    static constexpr std::int64_t COUNT = 0xC;
    static constexpr std::int64_t OFFSETS = 0x10;
};

// The number of a square is made of the bits of x and y in turn, x first.
int squareNumber(int key) {
    int x = 0;
    int y = 0;
    for (int bit = 0; bit < 3; bit++) {
        x |= (key >> (2 * bit) & 1) << bit;
        y |= (key >> (2 * bit + 1) & 1) << bit;
    }
    return x * WorldCell::SQUARES + y;
}

class CellConverter {
public:
    CellConverter(RomBytes file, const GroundTextures& textures) : m_file(file), m_header(RomReader(file)), m_textures(textures) {}

    WorldCell convert() {
        m_cell.exists = true;
        // A quarter of these, and of the whole numbers below, can always be stored exactly.
        m_cell.middle = {m_header.middle_x / GROUND_UNITS_PER_METRE, m_header.middle_y / GROUND_UNITS_PER_METRE, 0};
        m_cell.squares.resize(SQUARE_COUNT);
        for (int i = 0; i < m_header.part_count; i++) {
            addPart(followOffset32(m_file, CellHeader::PARTS + i * CellHeader::PART_ENTRY_SIZE));
        }
        makeNormals();
        measure();
        addSquares();
        if (m_header.wall_count != 0 && m_header.walls != 0) {
            addWalls();
        }
        // There are thousands of cells, so spare room would add up.
        m_cell.mesh.vertices.shrink_to_fit();
        m_cell.mesh.colors.shrink_to_fit();
        m_cell.mesh.indices.shrink_to_fit();
        m_cell.ground_corners.shrink_to_fit();
        m_cell.ground_triangles.shrink_to_fit();
        m_cell.ground_groups.shrink_to_fit();
        m_cell.walls.shrink_to_fit();
        m_cell.wall_numbers.shrink_to_fit();
        return std::move(m_cell);
    }

private:
    void addPart(std::int64_t offset) {
        const CellPart part{RomReader(m_file, offset)};
        GroundMesh& mesh = m_cell.mesh;
        GroundPart converted;
        converted.surface = part.surface;
        converted.first_index = static_cast<std::uint32_t>(mesh.indices.size());

        // Without a texture the places in it don't matter.
        int texture_width = 1;
        int texture_height = 1;
        if (part.texture != CellPart::NO_TEXTURE && part.drawn_count > 0) {
            const Texture* const texture = m_textures(part.texture);
            if (texture == nullptr) {
                throw DamagedData(std::format("it needs texture {}, which is missing", part.texture));
            }
            texture_width = texture->width;
            texture_height = texture->height;
            converted.texture = baseId(AssetKind::TEXTURE, part.texture);
        }

        std::int64_t mesh_offset = offset + CellPart::MESHES;
        for (int i = 0; i < part.mesh_count; i++) {
            const RomMesh rom_mesh{RomReader(m_file, mesh_offset)};
            const RomBytes bytes = romPart(m_file, mesh_offset, rom_mesh.size);
            addCorners(mesh_offset, bytes, rom_mesh);
            if (i < part.drawn_count) {
                addMesh(bytes, rom_mesh, texture_width, texture_height);
            }
            mesh_offset += rom_mesh.size;
        }
        converted.index_count = static_cast<std::uint32_t>(mesh.indices.size()) - converted.first_index;
        if (converted.index_count > 0) {
            mesh.parts.push_back(converted);
        }
    }

    // The physics uses the same vertices, and names them by where they are in the file.
    void addCorners(std::int64_t mesh_offset, RomBytes bytes, const RomMesh& rom_mesh) {
        checkRoom(m_cell.ground_corners, rom_mesh.vertex_count);
        m_corners[mesh_offset + RomMesh::VERTICES] = {static_cast<std::uint32_t>(m_cell.ground_corners.size()), rom_mesh.vertex_count};
        RomReader reader(bytes, RomMesh::VERTICES);
        for (int i = 0; i < rom_mesh.vertex_count; i++) {
            const RomVertex vertex(reader);
            m_cell.ground_corners.push_back({static_cast<float>(vertex.x), static_cast<float>(vertex.y), static_cast<float>(vertex.z), {vertex.extra[0], vertex.extra[1], vertex.extra[2]}});
        }
    }

    void addMesh(RomBytes bytes, const RomMesh& rom_mesh, int texture_width, int texture_height) {
        GroundMesh& mesh = m_cell.mesh;
        const auto first = static_cast<std::uint32_t>(mesh.vertices.size());
        RomReader reader(bytes, RomMesh::VERTICES);
        for (int i = 0; i < rom_mesh.vertex_count; i++) {
            const RomVertex stored(reader);
            Vertex vertex;
            vertex.position = {float(stored.x) / GROUND_UNITS_PER_METRE, float(stored.y) / GROUND_UNITS_PER_METRE,
                               float(stored.z) / (2 * GROUND_UNITS_PER_METRE)};
            vertex.u = stored.u(texture_width);
            vertex.v = stored.v(texture_height);
            mesh.vertices.push_back(vertex);
            mesh.colors.insert(mesh.colors.end(), stored.extra.begin(), stored.extra.end());
        }
        checkRoom(mesh.indices, std::size_t(3) * rom_mesh.triangle_count);
        for (int i = 0; i < rom_mesh.triangle_count; i++) {
            const std::array<int, 3> corners = readTriangle(reader, rom_mesh.vertex_count);
            for (const int corner : {corners[0], corners[2], corners[1]}) {
                mesh.indices.push_back(first + corner);
            }
        }
    }

    void makeNormals() {
        const std::vector<Vec3f> sums = normalSums(m_cell.mesh);
        for (std::size_t i = 0; i < sums.size(); i++) {
            m_cell.mesh.vertices[i].normal = normalOf(sums[i]);
        }
    }

    void measure() {
        const std::vector<Vertex>& vertices = m_cell.mesh.vertices;
        if (vertices.empty()) {
            return;
        }
        Vec3f low = vertices[0].position;
        Vec3f high = low;
        for (const Vertex& vertex : vertices) {
            const Vec3f& point = vertex.position;
            low = {std::min(low.x, point.x), std::min(low.y, point.y), std::min(low.z, point.z)};
            high = {std::max(high.x, point.x), std::max(high.y, point.y), std::max(high.z, point.z)};
        }
        m_cell.lowest = low;
        m_cell.highest = high;
    }

    // The original looks for a square's list by its key and takes the one before if there is none
    // (RR_objFindItem); here every square already has the list that it finds.
    void addSquares() {
        const std::uint32_t count = RomReader(m_file, m_header.squares + SquareLists::COUNT).u32();
        if (count > SQUARE_COUNT) {
            throw DamagedData(std::format("{} lists for {} squares", count, SQUARE_COUNT));
        }
        int next_key = 0;  // that has no list yet
        ListPart list;
        const auto fill = [&](int up_to) {
            for (; next_key < up_to; next_key++) {
                m_cell.squares[squareNumber(next_key)].ground = list;
            }
        };
        RomReader offsets(m_file, m_header.squares + SquareLists::OFFSETS);
        for (std::uint32_t i = 0; i < count; i++) {
            RomReader reader(m_file, m_header.squares + offsets.u16());
            const int key = reader.u16();
            if (key >= SQUARE_COUNT || (i == 0 ? key != 0 : key <= next_key)) {
                throw DamagedData("the lists of its squares are in the wrong order");
            }
            fill(key);
            list = addGroups(reader);
        }
        fill(SQUARE_COUNT);
    }

    ListPart addGroups(RomReader& reader) {
        reader.skip(1);
        const int count = reader.u8();
        const ListPart list = {static_cast<std::uint32_t>(m_cell.ground_groups.size()), static_cast<std::uint32_t>(count)};
        for (int i = 0; i < count; i++) {
            const auto corners = m_corners.find(reader.u16());
            if (corners == m_corners.end()) {
                throw DamagedData("triangles without corners");
            }
            GroundGroup group;
            group.surface = toSurface(reader.u8());
            group.first_triangle = static_cast<std::uint32_t>(m_cell.ground_triangles.size());
            group.triangle_count = reader.u8();
            checkRoom(m_cell.ground_triangles, group.triangle_count);
            for (std::uint32_t j = 0; j < group.triangle_count; j++) {
                const std::array<int, 3> triangle = readTriangle(reader, corners->second.count);
                const std::uint32_t first = corners->second.first;
                m_cell.ground_triangles.push_back({first + triangle[0], first + triangle[1], first + triangle[2]});
            }
            if (group.triangle_count % 2 != 0) {
                reader.skip(2);
            }
            m_cell.ground_groups.push_back(group);
        }
        return list;
    }

    // For each square an offset to its list, 0 for none (WallList in the decomp's collide_game.c). A list
    // has a part for each kind of wall. Most walls are in the lists of several squares.
    void addWalls() {
        constexpr int KIND_COUNT = 3;
        std::unordered_map<std::int64_t, std::uint32_t> known;
        for (int square = 0; square < SQUARE_COUNT; square++) {
            const std::int64_t entry = m_header.walls + 2 * square;
            const std::int64_t list = followOffset16(m_file, entry);
            if (list == entry) {
                continue;
            }
            RomReader reader(m_file, list);
            int counts[KIND_COUNT];
            for (int& count : counts) {
                count = std::max<int>(reader.s16(), 0);
            }
            ListPart& walls = m_cell.squares[square].walls;
            walls.first = static_cast<std::uint32_t>(m_cell.wall_numbers.size());
            for (int kind = 0; kind < KIND_COUNT; kind++) {
                const std::int64_t part = list + reader.s16();
                checkRoom(m_cell.wall_numbers, counts[kind]);
                for (int i = 0; i < counts[kind]; i++) {
                    const std::int64_t offset = followBack16(m_file, part + 2 * i);
                    const auto [found, is_new] = known.try_emplace(offset, static_cast<std::uint32_t>(m_cell.walls.size()));
                    if (is_new) {
                        m_cell.walls.push_back(readWall(offset));
                    }
                    if (m_cell.walls[found->second].kind != static_cast<WallKind>(kind)) {
                        throw DamagedData("a wall is in the list of another kind");
                    }
                    m_cell.wall_numbers.push_back(found->second);
                }
            }
            walls.count = static_cast<std::uint32_t>(m_cell.wall_numbers.size()) - walls.first;
        }
    }

    // These are the numbers that RR_collideStaticRun makes from the stored ones. Nothing is rounded: they
    // are whole numbers of ground units, heights of half ones.
    Wall readWall(std::int64_t offset) const {
        constexpr std::int64_t KIND = 0x16;
        RomReader reader(m_file, offset);
        const int kind = RomReader(m_file, offset + KIND).u16();
        if (kind > static_cast<int>(WallKind::TRIANGLE)) {
            throw DamagedData(std::format("a wall of kind {}", kind));
        }
        const float thickness = reader.f32();
        const auto along = [&](float middle) { return (reader.s16() + middle) / GROUND_UNITS_PER_METRE; };
        const auto height = [&] { return float(reader.s16()) / (2 * GROUND_UNITS_PER_METRE); };
        const auto place = [&](Vec3f& point) {
            point.x = along(m_header.middle_x);
            point.y = along(m_header.middle_y);
        };
        Wall wall;
        wall.kind = static_cast<WallKind>(kind);
        switch (wall.kind) {
            case WallKind::SHEET:
                place(wall.a);
                place(wall.b);
                wall.a.z = height();
                wall.b.z = height();
                wall.height = height();
                break;
            case WallKind::BOX:
                place(wall.a);
                place(wall.b);
                wall.a.z = wall.b.z = height();
                wall.height = height();
                wall.thickness = thickness;
                break;
            case WallKind::TRIANGLE:
                for (Vec3f* const corner : {&wall.a, &wall.b, &wall.c}) {
                    place(*corner);
                    corner->z = height();
                }
                break;
        }
        return wall;
    }

    struct Corners {
        std::uint32_t first = 0;
        int count = 0;
    };

    RomBytes m_file;
    CellHeader m_header;
    const GroundTextures& m_textures;
    WorldCell m_cell;
    std::unordered_map<std::int64_t, Corners> m_corners;  // of each mesh, by where its vertices are
};

// --- The scenery of a cell (SceneryBlock, SceneryList and SceneryItem in the decomp's scenery.h) ---

struct SceneryFile {
    static constexpr std::int64_t LISTS = 8;     // an offset for each square, 0 for none
    static constexpr std::int64_t ITEMS = 0x88;
    static constexpr std::int64_t ITEM_SIZE = 0x30;
    static constexpr std::int64_t LIST_NUMBERS = 8;  // from a list's start
};

SceneryItem readSceneryItem(RomReader reader, const std::vector<ObjectKind>& kinds) {
    SceneryItem item;
    item.is_here = false;  // until it is found in a list as one to draw
    item.rotation = readQuat(reader);
    item.position = readVec3(reader);
    item.radius = reader.f32();
    item.height = reader.f32();
    reader.skip(4);
    item.kind = reader.u16();
    if (item.kind >= static_cast<int>(kinds.size())) {
        throw DamagedData(std::format("an object of kind {}", item.kind));
    }
    item.model = kinds[item.kind].model;
    item.faces_camera = kinds[item.kind].group == ObjectGroup::TREES;
    return item;
}

}  // namespace

WorldCell convertCell(RomBytes file, const GroundTextures& textures) {
    return CellConverter(file, textures).convert();
}

void addScenery(WorldCell& cell, RomBytes file, const std::vector<ObjectKind>& kinds) {
    std::vector<SceneryItem> items;
    std::vector<std::uint32_t> numbers;
    std::vector<ListPart> lists(SQUARE_COUNT);

    const std::int64_t item_count = RomReader(file).s32();
    if (item_count < 0 || item_count > static_cast<std::int64_t>(MAX_THINGS)) {
        throw DamagedData(std::format("{} objects", item_count));
    }
    for (std::int64_t i = 0; i < item_count; i++) {
        items.push_back(readSceneryItem(RomReader(file, SceneryFile::ITEMS + i * SceneryFile::ITEM_SIZE), kinds));
    }
    for (int square = 0; square < SQUARE_COUNT; square++) {
        const std::int64_t entry = SceneryFile::LISTS + 2 * square;
        const std::int64_t list = followOffset16(file, entry);
        if (list == entry) {
            continue;
        }
        RomReader reader(file, list);
        const int count = reader.u16();
        const int drawn_count = reader.u16();
        checkRoom(numbers, count);
        lists[square] = {static_cast<std::uint32_t>(numbers.size()), static_cast<std::uint32_t>(count)};
        for (int i = 0; i < count; i++) {
            const std::int64_t offset = followBack16(file, list + SceneryFile::LIST_NUMBERS + 2 * i) - SceneryFile::ITEMS;
            const std::int64_t number = offset / SceneryFile::ITEM_SIZE;
            if (offset < 0 || offset % SceneryFile::ITEM_SIZE != 0 || number >= item_count) {
                throw DamagedData("a square with an object that doesn't exist");
            }
            numbers.push_back(static_cast<std::uint32_t>(number));
            items[number].is_here |= i < drawn_count;
        }
    }

    // Only now is it sure that all of it is right.
    cell.scenery = std::move(items);
    cell.scenery_numbers = std::move(numbers);
    cell.squares.resize(SQUARE_COUNT);
    for (int square = 0; square < SQUARE_COUNT; square++) {
        cell.squares[square].scenery = lists[square];
    }
}

// DfFile, DfEnt and DfSub in the decomp's road.h.
std::vector<ObjectKind> convertObjectKinds(RomBytes file) {
    constexpr int GROUP_SIZES[] = {13, 55, 75, 107, 41, 77};  // of ObjectGroup: how many models each has
    constexpr int PICKUP_TAG = 0xDEAD;
    constexpr std::size_t SHAPE_SIZE = 16;
    constexpr std::size_t PART_SIZE = 14;
    constexpr int MAX_KINDS = 10'000;

    RomReader reader(file);
    reader.skip(4);
    const int count = reader.s32();
    if (count < 0 || count > MAX_KINDS) {
        throw DamagedData(std::format("{} kinds of objects", count));
    }
    std::vector<ObjectKind> kinds;
    for (int i = 0; i < count; i++) {
        const int shape_count = reader.u8();
        const int part_count = reader.u8();  // always 0
        reader.skip(1);
        int model = reader.u8();
        const int group = reader.u8();
        reader.skip(3);
        if (shape_count == 0 || group >= static_cast<int>(std::size(GROUP_SIZES)) || model >= GROUP_SIZES[group]) {
            throw DamagedData(std::format("object kind {} makes no sense", i));
        }
        for (int before = 0; before < group; before++) {
            model += GROUP_SIZES[before];
        }
        ObjectKind kind;
        kind.model = baseId(AssetKind::MODEL, model);
        kind.group = static_cast<ObjectGroup>(group);
        reader.skip(6);
        kind.width_cm = reader.s16();
        kind.depth_cm = reader.s16();
        kind.height_cm = reader.s16();
        kind.is_box = reader.u16() != 0;
        kind.is_pickup = reader.u16() == PICKUP_TAG;
        reader.skip((shape_count - 1) * SHAPE_SIZE + part_count * PART_SIZE);  // the game uses only the first shape
        kinds.push_back(std::move(kind));
    }
    return kinds;
}

// TrackRoads, PathNode and Junction in the decomp's path.h.
RoadNetwork convertRoads(RomBytes file) {
    constexpr int END_ROOM = 512;
    constexpr int MAX_NODES = 100'000;
    constexpr int ROADS_PER_JUNCTION = 4;

    RoadNetwork roads;
    RomReader reader(file);
    const int end_count = reader.s32();
    if (end_count < 0 || end_count > END_ROOM || end_count % 2 != 0) {
        throw DamagedData(std::format("{} ends of roads", end_count));
    }
    for (int i = 0; i < END_ROOM; i++) {
        const int end = reader.s16();
        if (i < end_count) {
            roads.ends.push_back(end);
        }
    }
    const int node_count = reader.s32();
    if (node_count < 0 || node_count > MAX_NODES) {
        throw DamagedData(std::format("{} nodes of roads", node_count));
    }
    for (int i = 0; i < node_count; i++) {
        RoadNode node;
        const int type = reader.u8();
        if (type < static_cast<int>(RoadNodeType::POINT) || type > static_cast<int>(RoadNodeType::JUNCTION)) {
            throw DamagedData(std::format("a road node of type {}", type));
        }
        node.type = static_cast<RoadNodeType>(type);
        if (node.type == RoadNodeType::JUNCTION) {
            reader.skip(1);
            for (int j = 0; j < ROADS_PER_JUNCTION; j++) {
                const int road = reader.s16();
                if (road >= end_count) {
                    throw DamagedData("a junction with a road that doesn't exist");
                }
                if (road >= 0) {
                    node.next_roads.push_back(road);
                }
            }
            reader.skip(6);
        } else {
            node.lanes = reader.u8();
            node.flags = reader.u16();
            node.left_width = reader.u8();
            node.right_width = reader.u8();
            node.left_shoulder = reader.u8();
            node.right_shoulder = reader.u8();
            node.x = reader.f32();
            node.y = reader.f32();
        }
        roads.nodes.push_back(std::move(node));
    }
    for (std::size_t i = 0; i < roads.ends.size(); i++) {
        // There is a junction before and after each road.
        if (roads.ends[i] < 1 || roads.ends[i] + 1 >= node_count || (i % 2 != 0 && roads.ends[i] < roads.ends[i - 1])) {
            throw DamagedData("a road that ends nowhere");
        }
    }
    return roads;
}

// SpawnList and SpawnPoint in the decomp's load.h.
std::vector<PickupPlace> convertPickupPlaces(RomBytes file) {
    constexpr int MAX_PLACES = 10'000;

    RomReader reader(file);
    const int count = reader.s32();
    if (count < 0 || count > MAX_PLACES) {
        throw DamagedData(std::format("{} places", count));
    }
    std::vector<PickupPlace> places;
    for (int i = 0; i < count; i++) {
        PickupPlace place;
        place.position = readVec3(reader);
        const float kind = reader.f32();
        if (!(kind >= 1 && kind <= static_cast<float>(PickupKind::CHAIN))) {
            throw DamagedData(std::format("a pickup of kind {}", kind));
        }
        place.kind = static_cast<PickupKind>(static_cast<int>(kind));
        places.push_back(place);
    }
    return places;
}

// --- Normals ---

void joinNormals(WorldMap& world) {
    struct Corner {
        std::int64_t place;  // the same number for the same place in the world
        Vec3f sum;
        Vertex* vertex;
    };
    std::vector<Corner> corners;
    for (WorldCell& cell : world.cells) {
        const std::vector<Vec3f> sums = normalSums(cell.mesh);
        for (std::size_t i = 0; i < sums.size(); i++) {
            Vertex& vertex = cell.mesh.vertices[i];
            const Vec3f at = RR_vec3Add(cell.middle, vertex.position);
            constexpr std::int64_t RANGE = 1 << 21;
            const auto whole = [](float metres) { return std::llround(metres * 2 * GROUND_UNITS_PER_METRE) & (RANGE - 1); };
            corners.push_back({(whole(at.x) * RANGE + whole(at.y)) * RANGE + whole(at.z), sums[i], &vertex});
        }
    }
    std::ranges::stable_sort(corners, {}, &Corner::place);
    for (auto first = corners.begin(); first != corners.end();) {
        const auto last = std::find_if(first, corners.end(), [&](const Corner& corner) { return corner.place != first->place; });
        for (auto corner = first; corner != last; ++corner) {
            Vec3f sum;
            for (auto other = first; other != last; ++other) {
                // What looks the other way, such as the underside of a bridge, stays apart.
                if (RR_vec3Dot(corner->sum, other->sum) > 0) {
                    sum = RR_vec3Add(sum, other->sum);
                }
            }
            corner->vertex->normal = normalOf(sum);
        }
        first = last;
    }
}

// --- Areas ---

int WorldMap::areaAt(float x, float y) const {
    if (cell_size <= 0) {
        return WorldCell::NO_AREA;
    }
    const auto column = [this](float metres) {
        return std::floor(metres * GROUND_UNITS_PER_METRE / static_cast<float>(cell_size) + static_cast<float>(width) / 2);
    };
    const float cell_x = column(x);
    const float cell_y = column(y);
    const bool is_inside = cell_x >= 0 && cell_y >= 0 && cell_x < static_cast<float>(width) && cell_y < static_cast<float>(width);
    return is_inside ? cell(static_cast<int>(cell_x), static_cast<int>(cell_y)).area : WorldCell::NO_AREA;
}

void findAreas(WorldMap& world) {
    for (WorldCell& cell : world.cells) {
        cell.area = WorldCell::NO_AREA;
    }
    int area_count = 0;
    std::vector<int> to_visit;
    const auto visit = [&](int number) {
        WorldCell& cell = world.cells[number];
        if (cell.exists && cell.area == WorldCell::NO_AREA) {
            cell.area = area_count;
            to_visit.push_back(number);
        }
    };
    for (int first = 0; first < static_cast<int>(world.cells.size()); first++) {
        visit(first);
        if (to_visit.empty()) {
            continue;
        }
        while (!to_visit.empty()) {
            const int x = to_visit.back() / world.width;
            const int y = to_visit.back() % world.width;
            to_visit.pop_back();
            // Those that only touch at a corner count too.
            for (int near_x = std::max(x - 1, 0); near_x <= std::min(x + 1, world.width - 1); near_x++) {
                for (int near_y = std::max(y - 1, 0); near_y <= std::min(y + 1, world.width - 1); near_y++) {
                    visit(near_x * world.width + near_y);
                }
            }
        }
        area_count++;
    }
}
