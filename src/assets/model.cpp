#include "model.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <limits>

#include "rom_mesh.hpp"

namespace {

// The largest in the ROM: 23 bones and some 2600 triangles.
constexpr int MAX_DEPTH = 32;
constexpr int MAX_THINGS = 1024;
constexpr std::size_t MAX_INDICES = 1 << 18;

constexpr std::int64_t OFFSET_UNIT = 8;  // many offsets count in 8 bytes

// --- The things in a model's tree (see N64Entity, N64Group ... in the decomp's model.h and node.c) ---

enum ThingType : std::uint32_t {
    THING_POLYSET = 0x10,  // triangles with one texture
    THING_SHAPE = 0x11,    // only holds others together
    THING_GROUP = 0x12,    // a bone
    THING_ENTITY = 0x13,   // the start of the tree
};

struct Entity {
    static constexpr std::int64_t CHILDREN = 0x40;

    int child_count = 0;
    int scale = 0;  // number in UNITS_PER_METRE
    Quat rotation;
    Vec3f position;

    explicit Entity(RomReader reader) {
        reader.skip(0xC);
        child_count = reader.u16();
        reader.skip(4);
        scale = reader.u16();
        reader.skip(4);
        rotation = readQuat(reader);
        position = readVec3(reader);
    }
};

struct Group {
    std::int64_t children = 0;  // where their list is, from the group's start
    int child_count = 0;
    bool is_wheel = false;
    Quat rotation;
    Vec3f position;

    explicit Group(RomReader reader) {
        reader.skip(0x10);
        child_count = reader.u16();
        reader.skip(4);
        is_wheel = reader.u16() == 1;
        const int extras_24 = reader.u16();  // two lists that no model has
        reader.skip(6);
        const int extras_16 = reader.u16();
        reader.skip(6);
        rotation = readQuat(reader);
        position = readVec3(reader);
        children = 0x58 + std::int64_t(extras_24) * 24 + std::int64_t(extras_16) * 16;
    }
};

struct Shape {
    static constexpr std::int64_t CHILDREN = 0x38;

    int child_count = 0;

    explicit Shape(RomReader reader) {
        reader.skip(0xC);
        child_count = reader.u16();
    }
};

// Each entry of a list of children: where the child is, from the entry; its size; 0.
constexpr std::int64_t CHILD_ENTRY_SIZE = 12;

struct Polyset {
    static constexpr std::int64_t MESHES = 0x28;
    static constexpr std::int64_t NO_TEXTURE = 0xFFFF;

    int mesh_count = 0;
    std::int64_t texture = 0;  // how far before the polyset it starts, in OFFSET_UNITs

    explicit Polyset(RomReader reader) {
        reader.skip(0xC);
        mesh_count = reader.u16();
        texture = reader.u16();
    }
};

// Models are stored in one of three scales (g_view_far_scales); the first one is only for the ground.
constexpr float UNITS_PER_METRE[] = {0, 100, 10};

// --- The conversion ---

class ModelConverter {
public:
    ModelConverter(RomBytes file, TextureSource source, const TextureTaker& take_texture)
        : m_file(file), m_source(source), m_take_texture(take_texture) {}

    DetailLevel convert(std::int64_t tree) {
        const Entity entity{RomReader(m_file, tree)};
        if (typeAt(tree) != THING_ENTITY || entity.scale < 1 || entity.scale >= static_cast<int>(std::size(UNITS_PER_METRE))) {
            throw DamagedData("a model's tree doesn't start as one");
        }
        m_units_per_metre = UNITS_PER_METRE[entity.scale];
        addBone(Bone::NONE, entity.position, entity.rotation, false);
        addChildren(tree + Entity::CHILDREN, entity.child_count, 0, 1);
        if (m_level.vertices.empty() != m_level.indices.empty()) {
            throw DamagedData("a model with corners but no triangles");
        }
        chooseSkinPictures();
        return std::move(m_level);
    }

private:
    std::uint32_t typeAt(std::int64_t offset) const { return RomReader(m_file, offset).u32(); }

    int addBone(int parent, const Vec3f& position, const Quat& rotation, bool is_wheel) {
        m_level.bones.push_back({parent, toMetres(position), rotation, is_wheel});
        return static_cast<int>(m_level.bones.size()) - 1;
    }

    Vec3f toMetres(const Vec3f& v) const {
        return {v.x / m_units_per_metre, v.y / m_units_per_metre, v.z / m_units_per_metre};
    }

    void addChildren(std::int64_t list, int count, int bone, int depth) {
        for (int i = 0; i < count; i++) {
            const std::int64_t entry = list + i * CHILD_ENTRY_SIZE;
            addThing(entry + RomReader(m_file, entry).s32(), bone, depth);
        }
    }

    void addThing(std::int64_t offset, int bone, int depth) {
        // Damaged offsets can lead back to where they came from.
        if (depth > MAX_DEPTH || ++m_things > MAX_THINGS) {
            throw DamagedData("a model's tree has no end");
        }
        switch (const std::uint32_t type = typeAt(offset)) {
            case THING_GROUP: {
                const Group group{RomReader(m_file, offset)};
                const int new_bone = addBone(bone, group.position, group.rotation, group.is_wheel);
                addChildren(offset + group.children, group.child_count, new_bone, depth + 1);
                break;
            }
            case THING_SHAPE:
                addChildren(offset + Shape::CHILDREN, Shape(RomReader(m_file, offset)).child_count, bone, depth + 1);
                break;
            case THING_POLYSET:
                addPolyset(offset, bone);
                break;
            default:
                throw DamagedData(std::format("a thing of type {:#x} in a model", type));
        }
    }

    void addPolyset(std::int64_t offset, int bone) {
        const Polyset polyset{RomReader(m_file, offset)};
        ModelPart part;
        part.bone = bone;
        part.first_index = static_cast<std::uint32_t>(m_level.indices.size());

        // As large as the pictures of the skins that riders and pedestrians wear.
        int texture_width = m_source == TextureSource::WALKER_FAR ? 32 : 64;
        int texture_height = texture_width / 2;
        if ((m_source == TextureSource::OWN || m_source == TextureSource::MENU_RIDER) && polyset.texture != Polyset::NO_TEXTURE) {
            Texture texture = convertTexture(m_file, offset - polyset.texture * OFFSET_UNIT);
            texture_width = texture.width;
            texture_height = texture.height;
            part.texture = m_take_texture(std::move(texture));
        }

        std::int64_t mesh_offset = offset + Polyset::MESHES;
        for (int i = 0; i < polyset.mesh_count; i++) {
            const RomMesh mesh{RomReader(m_file, mesh_offset)};
            addMesh(romPart(m_file, mesh_offset, mesh.size), mesh, texture_width, texture_height);
            mesh_offset += mesh.size;
        }
        part.index_count = static_cast<std::uint32_t>(m_level.indices.size()) - part.first_index;
        m_level.parts.push_back(part);
    }

    void addMesh(RomBytes bytes, const RomMesh& mesh, int texture_width, int texture_height) {
        const auto first = static_cast<std::uint32_t>(m_level.vertices.size());
        RomReader reader(bytes, RomMesh::VERTICES);
        for (int i = 0; i < mesh.vertex_count; i++) {
            m_level.vertices.push_back(readVertex(reader, texture_width, texture_height));
        }
        if (m_level.indices.size() + std::size_t(3) * mesh.triangle_count > MAX_INDICES) {
            throw DamagedData("a model with far too many triangles");
        }
        for (int i = 0; i < mesh.triangle_count; i++) {
            // The game leaves out the side that is counterclockwise in the ROM, so turn them round.
            const std::array<int, 3> corners = readTriangle(reader, mesh.vertex_count);
            for (const int corner : {corners[0], corners[2], corners[1]}) {
                m_level.indices.push_back(first + corner);
            }
        }
    }

    Vertex readVertex(RomReader& reader, int texture_width, int texture_height) const {
        const RomVertex stored(reader);
        Vertex vertex;
        vertex.position = toMetres({float(stored.x), float(stored.y), float(stored.z)});
        vertex.u = stored.u(texture_width);
        vertex.v = stored.v(texture_height);
        vertex.normal.x = static_cast<std::int8_t>(stored.extra[0]);
        vertex.normal.y = static_cast<std::int8_t>(stored.extra[1]);
        vertex.normal.z = static_cast<std::int8_t>(stored.extra[2]);
        const float length = std::sqrt(RR_vec3Dot(vertex.normal, vertex.normal));
        vertex.normal = length > 0 ? Vec3f{vertex.normal.x / length, vertex.normal.y / length, vertex.normal.z / length}
                                   : Vec3f{0, 0, 1};
        return vertex;
    }

    // As RR_instAddRider, RR_instAddMenuRider and RR_instAddProp give the pictures of a skin to the parts.
    void chooseSkinPictures() {
        for (ModelPart& part : m_level.parts) {
            switch (m_source) {
                case TextureSource::OWN:
                    break;
                case TextureSource::RIDER_NEAR:
                case TextureSource::MENU_RIDER:
                    part.skin = &part == &m_level.parts.back() ? SkinPicture::TORSO : SkinPicture::HEAD;
                    break;
                case TextureSource::WALKER_NEAR:
                    part.skin = SkinPicture::TORSO;
                    break;
                case TextureSource::RIDER_FAR:
                case TextureSource::WALKER_FAR:
                    part.skin = SkinPicture::FAR_AWAY;
                    break;
            }
        }
    }

    RomBytes m_file;
    TextureSource m_source;
    const TextureTaker& m_take_texture;
    DetailLevel m_level;
    float m_units_per_metre = 1;
    int m_things = 0;
};

Vec3f rotate(const Quat& q, const Vec3f& v) {
    // v + 2w(q x v) + 2q x (q x v)
    const Vec3f cross = {q.y * v.z - q.z * v.y, q.z * v.x - q.x * v.z, q.x * v.y - q.y * v.x};
    return {v.x + 2 * (q.w * cross.x + q.y * cross.z - q.z * cross.y),
            v.y + 2 * (q.w * cross.y + q.z * cross.x - q.x * cross.z),
            v.z + 2 * (q.w * cross.z + q.x * cross.y - q.y * cross.x)};
}

}  // namespace

DetailLevel convertModel(RomBytes file, std::int64_t tree, TextureSource source, const TextureTaker& take_texture) {
    return ModelConverter(file, source, take_texture).convert(tree);
}

Vec3f placeAtRest(const DetailLevel& level, int bone, Vec3f point) {
    for (; bone != Bone::NONE; bone = level.bones[bone].parent) {
        const Vec3f turned = rotate(level.bones[bone].rotation, point);
        const Vec3f& position = level.bones[bone].position;
        point = {turned.x + position.x, turned.y + position.y, turned.z + position.z};
    }
    return point;
}

void measureModel(Model& model) {
    if (model.levels.empty() || model.levels.front().indices.empty()) {
        return;
    }
    constexpr float LARGEST = std::numeric_limits<float>::max();
    Vec3f low = {LARGEST, LARGEST, LARGEST};
    Vec3f high = {-LARGEST, -LARGEST, -LARGEST};
    const DetailLevel& level = model.levels.front();
    for (const ModelPart& part : level.parts) {
        for (std::uint32_t i = part.first_index; i < part.first_index + part.index_count; i++) {
            const Vec3f point = placeAtRest(level, part.bone, level.vertices[level.indices[i]].position);
            low = {std::min(low.x, point.x), std::min(low.y, point.y), std::min(low.z, point.z)};
            high = {std::max(high.x, point.x), std::max(high.y, point.y), std::max(high.z, point.z)};
        }
    }
    model.lowest = low;
    model.highest = high;
}
