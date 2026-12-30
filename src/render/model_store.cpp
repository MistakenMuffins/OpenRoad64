#include <algorithm>
#include <cmath>
#include <format>
#include <limits>

#include "assets/model_pieces.hpp"
#include "debug/check.hpp"
#include "stores.hpp"

namespace {

constexpr std::uint64_t FIRST_VERTICES = 1 << 16;
constexpr std::uint64_t FIRST_INDICES = 1 << 18;
constexpr std::uint64_t FIRST_PARTS = 1 << 12;

// What is wrong with a model that a mod or a damaged file may bring.
struct BadModel : std::runtime_error {
    using std::runtime_error::runtime_error;
};

bool isNumber(const Vec3f& v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }

std::uint32_t packNormal(const Vec3f& normal) {
    const auto pack = [](float value) {
        return static_cast<std::uint32_t>(std::lround(std::clamp(value, -1.0f, 1.0f) * 511.0f)) & 0x3FF;
    };
    return pack(normal.x) | pack(normal.y) << 10 | pack(normal.z) << 20;
}

struct Box {
    Vec3f low = {std::numeric_limits<float>::max(), std::numeric_limits<float>::max(), std::numeric_limits<float>::max()};
    Vec3f high = {-low.x, -low.y, -low.z};

    void add(const Vec3f& p) {
        low = {std::min(low.x, p.x), std::min(low.y, p.y), std::min(low.z, p.z)};
        high = {std::max(high.x, p.x), std::max(high.y, p.y), std::max(high.z, p.z)};
    }
    bool isEmpty() const { return low.x > high.x; }
    Vec3f middle() const { return {(low.x + high.x) / 2, (low.y + high.y) / 2, (low.z + high.z) / 2}; }
};

float distance(const Vec3f& a, const Vec3f& b) { return std::hypot(a.x - b.x, a.y - b.y, a.z - b.z); }

}  // namespace

GpuBone boneMatrix(const Vec3f& position, const Quat& q) {
    return {
        1 - 2 * (q.y * q.y + q.z * q.z), 2 * (q.x * q.y - q.w * q.z), 2 * (q.x * q.z + q.w * q.y), position.x,
        2 * (q.x * q.y + q.w * q.z), 1 - 2 * (q.x * q.x + q.z * q.z), 2 * (q.y * q.z - q.w * q.x), position.y,
        2 * (q.x * q.z - q.w * q.y), 2 * (q.y * q.z + q.w * q.x), 1 - 2 * (q.x * q.x + q.y * q.y), position.z,
    };
}

GpuBone multiply(const GpuBone& a, const GpuBone& b) {
    return {
        a.xx * b.xx + a.xy * b.yx + a.xz * b.zx, a.xx * b.xy + a.xy * b.yy + a.xz * b.zy,
        a.xx * b.xz + a.xy * b.yz + a.xz * b.zz, a.xx * b.x + a.xy * b.y + a.xz * b.z + a.x,
        a.yx * b.xx + a.yy * b.yx + a.yz * b.zx, a.yx * b.xy + a.yy * b.yy + a.yz * b.zy,
        a.yx * b.xz + a.yy * b.yz + a.yz * b.zz, a.yx * b.x + a.yy * b.y + a.yz * b.z + a.y,
        a.zx * b.xx + a.zy * b.yx + a.zz * b.zx, a.zx * b.xy + a.zy * b.yy + a.zz * b.zy,
        a.zx * b.xz + a.zy * b.yz + a.zz * b.zz, a.zx * b.x + a.zy * b.y + a.zz * b.z + a.z,
    };
}

Vec3f transform(const GpuBone& m, const Vec3f& p) {
    return {m.xx * p.x + m.xy * p.y + m.xz * p.z + m.x, m.yx * p.x + m.yy * p.y + m.yz * p.z + m.y,
            m.zx * p.x + m.zy * p.y + m.zz * p.z + m.z};
}

ModelStore::ModelStore(Gpu& gpu, Uploader& uploader, const TextureStore& textures)
    : m_textures(textures),
      m_vertices(gpu, uploader, "vertices", sizeof(GpuVertex), FIRST_VERTICES, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT),
      m_indices(gpu, uploader, "indices", sizeof(std::uint32_t), FIRST_INDICES,
                VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT),
      m_parts(gpu, uploader, "parts", sizeof(GpuPart), FIRST_PARTS, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT),
      m_bones(gpu, uploader, "bones at rest", sizeof(GpuBone), FIRST_PARTS, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT) {}

// Where each bone is as long as nothing moves.
std::vector<GpuBone> ModelStore::bonesAtRest(const std::vector<Bone>& bones) {
    std::vector<GpuBone> at_rest;
    for (std::size_t i = 0; i < bones.size(); i++) {
        const Bone& bone = bones[i];
        if (bone.parent >= static_cast<int>(i) || (bone.parent < 0 && bone.parent != Bone::NONE)) {
            throw BadModel("a bone hangs on one that isn't before it");
        }
        const GpuBone matrix = boneMatrix(bone.position, bone.rotation);
        at_rest.push_back(bone.parent == Bone::NONE ? matrix : multiply(at_rest[bone.parent], matrix));
    }
    return at_rest;
}

// None belongs to a part yet: UINT32_MAX.
std::vector<GpuVertex> ModelStore::packVertices(const Source& source) {
    std::vector<GpuVertex> vertices(source.vertices.size());
    for (std::size_t i = 0; i < vertices.size(); i++) {
        const Vertex& from = source.vertices[i];
        if (!isNumber(from.position) || !std::isfinite(from.u) || !std::isfinite(from.v)) {
            throw BadModel("a vertex that is nowhere");
        }
        const std::uint8_t* const color = source.colors.empty() ? nullptr : &source.colors[i * 4];
        vertices[i] = {
            from.position.x, from.position.y, from.position.z, packNormal(from.normal), from.u, from.v,
            color == nullptr ? 0xFFFFFFFFu : color[0] | color[1] << 8 | color[2] << 16 | std::uint32_t(color[3]) << 24, UINT32_MAX,
        };
    }
    return vertices;
}

DrawKind ModelStore::drawKindOf(const Source& source, const Part& part) const {
    if (part.bone >= source.bones.size() || part.picture.slot < PartPicture::OWN || part.index_count % 3 != 0 ||
        part.first_index > source.indices.size() || part.index_count > source.indices.size() - part.first_index) {
        throw BadModel("a part with a wrong bone, slot or triangles");
    }
    // What an instance brings isn't known here. Drawn as cut out, solid ones look right too.
    const DrawMode mode = part.picture.slot != PartPicture::OWN ? DrawMode::CUT_OUT : m_textures.drawModeOf(part.picture.texture);
    return mode == DrawMode::SOLID ? DRAW_SOLID : mode == DrawMode::CUT_OUT ? DRAW_CUT_OUT : DRAW_SEE_THROUGH;
}

// Each vertex names its part, so that parts with different textures and bones are drawn at once.
void ModelStore::addTriangles(const Source& source, std::uint32_t part, std::vector<GpuVertex>& vertices, std::vector<std::uint32_t>& indices) {
    const Part& from = source.parts[part];
    for (std::uint32_t i = from.first_index; i < from.first_index + from.index_count; i++) {
        std::uint32_t index = source.indices[i];
        if (index >= source.vertices.size()) {
            throw BadModel("a triangle has a corner that doesn't exist");
        }
        const std::uint32_t with_piece = part | (source.pieces.empty() ? 0u : std::uint32_t(source.pieces[index]) << PIECE_SHIFT);
        if (vertices[index].part != UINT32_MAX && vertices[index].part != with_piece) {
            // Two parts share it: each needs its own.
            vertices.push_back(vertices[index]);
            index = static_cast<std::uint32_t>(vertices.size() - 1);
        }
        vertices[index].part = with_piece;
        indices.push_back(index);
    }
}

// Around each bone's triangles, and around the first level of the whole model: for finding out what is in view.
void ModelStore::findSpheres(const Source& source, const std::vector<GpuBone>& at_rest, ModelLevel& level, RenderModel& model) {
    const auto forEachCorner = [&source](auto use) {
        for (const Part& part : source.parts) {
            for (std::uint32_t i = part.first_index; i < part.first_index + part.index_count; i++) {
                use(part.bone, source.vertices[source.indices[i]].position);
            }
        }
    };
    std::vector<Box> bone_boxes(source.bones.size());
    Box box;
    forEachCorner([&](std::uint32_t bone, const Vec3f& position) {
        bone_boxes[bone].add(position);
        box.add(transform(at_rest[bone], position));
    });
    level.bone_spheres.assign(source.bones.size(), {{}, -1});
    for (std::size_t i = 0; i < bone_boxes.size(); i++) {
        if (!bone_boxes[i].isEmpty()) {
            level.bone_spheres[i] = {bone_boxes[i].middle(), 0};
        }
    }
    if (model.levels.empty()) {
        model.sphere = {box.isEmpty() ? Vec3f{} : box.middle(), 0};
    }
    forEachCorner([&](std::uint32_t bone, const Vec3f& position) {
        Sphere& sphere = level.bone_spheres[bone];
        sphere.radius = std::max(sphere.radius, distance(sphere.middle, position));
        model.sphere.radius = std::max(model.sphere.radius, distance(model.sphere.middle, transform(at_rest[bone], position)));
    });
}

void ModelStore::addLevel(const Source& source, RenderModel& model, std::vector<GpuBone>& rest_bones) {
    if (!source.colors.empty() && source.colors.size() != source.vertices.size() * 4) {
        throw BadModel("not one colour for each vertex");
    }
    ModelLevel level;
    level.first_bone = static_cast<std::uint32_t>(rest_bones.size());
    level.part_count = static_cast<std::uint32_t>(source.parts.size());
    level.bones = source.bones;
    const std::vector<GpuBone> at_rest = bonesAtRest(source.bones);
    std::vector<GpuVertex> vertices = packVertices(source);

    std::vector<std::uint32_t> indices;
    indices.reserve(source.indices.size());
    std::vector<GpuPart> parts(source.parts.size());
    for (int kind = 0; kind < DRAW_KIND_COUNT; kind++) {
        level.kind_start[kind] = static_cast<std::uint32_t>(indices.size());
        for (std::uint32_t p = 0; p < parts.size(); p++) {
            const Part& part = source.parts[p];
            if (kind != drawKindOf(source, part)) {
                continue;
            }
            parts[p].bone = level.first_bone + part.bone;
            if (part.picture.slot != PartPicture::OWN) {
                const std::uint32_t slot = static_cast<std::uint32_t>(part.picture.slot);
                parts[p].texture = FROM_INSTANCE | slot;
                model.slot_count = std::max(model.slot_count, slot + 1);
            } else {
                parts[p].texture = m_textures.numberOf(part.picture.texture);
            }
            parts[p].texture |= (part.is_road ? PART_IS_ROAD : 0) | (part.has_seed ? PART_HAS_SEED : 0);
            addTriangles(source, p, vertices, indices);
        }
    }
    level.kind_start[DRAW_KIND_COUNT] = static_cast<std::uint32_t>(indices.size());
    level.index_count = static_cast<std::uint32_t>(indices.size());
    level.vertex_count = static_cast<std::uint32_t>(vertices.size());
    findSpheres(source, at_rest, level, model);

    level.first_part = m_parts.add(std::span<const GpuPart>(parts));
    for (GpuVertex& vertex : vertices) {
        vertex.part = vertex.part == UINT32_MAX ? 0 : level.first_part + vertex.part;
    }
    level.first_vertex = m_vertices.add(std::span<const GpuVertex>(vertices));
    level.first_index = m_indices.add(std::span<const std::uint32_t>(indices));
    rest_bones.insert(rest_bones.end(), at_rest.begin(), at_rest.end());
    model.levels.push_back(std::move(level));
}

ModelId ModelStore::add(const Model& model, const ModelOptions& options, std::string_view name) {
    RenderModel entry;
    entry.distances = options.level_distances;
    std::vector<GpuBone> rest_bones;
    try {
        if (model.levels.empty() || !options.picture_of) {
            throw BadModel("it has no levels, or nobody knows its pictures");
        }
        for (const DetailLevel& level : model.levels) {
            Source source = {level.vertices, {}, level.indices, {}, level.bones};
            for (const ModelPart& part : level.parts) {
                source.parts.push_back({part.first_index, part.index_count, static_cast<std::uint32_t>(part.bone), options.picture_of(part)});
            }
            if (entry.levels.empty()) {
                source.pieces = findPieces(level).of_corners;
            }
            addLevel(source, entry, rest_bones);
        }
    } catch (const BadModel& problem) {
        LOG_ERROR("render", "model {} can't be used: {}", name, problem.what());
        for (const ModelLevel& level : entry.levels) {
            removeLevel(level);
        }
        return {};
    }
    return addModel(std::move(entry), rest_bones);
}

ModelId ModelStore::add(const Mesh& mesh, std::string_view name) {
    RenderModel entry;
    Source source = {mesh.vertices, mesh.colors, mesh.indices, {}, {Bone{}}};
    for (const Mesh::Part& part : mesh.parts) {
        source.parts.push_back({part.first_index, part.index_count, 0, part.picture, part.is_road, part.has_seed});
    }
    std::vector<GpuBone> rest_bones;
    try {
        addLevel(source, entry, rest_bones);
    } catch (const BadModel& problem) {
        LOG_ERROR("render", "mesh {} can't be used: {}", name, problem.what());
        return {};
    }
    return addModel(std::move(entry), rest_bones);
}

ModelId ModelStore::addModel(RenderModel model, const std::vector<GpuBone>& rest_bones) {
    model.first_bone = m_bones.add(std::span<const GpuBone>(rest_bones));
    model.bone_count = static_cast<std::uint32_t>(rest_bones.size());
    for (ModelLevel& level : model.levels) {
        if (m_free_numbers.empty()) {
            level.number = static_cast<std::uint32_t>(m_levels.size());
            m_levels.push_back(nullptr);
        } else {
            level.number = m_free_numbers.back();
            m_free_numbers.pop_back();
        }
    }
    const ModelId id = m_models.add(std::move(model));
    for (const ModelLevel& level : m_models.find(id)->levels) {
        m_levels[level.number] = &level;
    }
    return id;
}

void ModelStore::removeLevel(const ModelLevel& level) {
    m_vertices.remove(level.first_vertex, level.vertex_count);
    m_indices.remove(level.first_index, level.index_count);
    m_parts.remove(level.first_part, level.part_count);
}

void ModelStore::remove(ModelId id) {
    const RenderModel* const model = m_models.find(id);
    if (model == nullptr) {
        return;
    }
    for (const ModelLevel& level : model->levels) {
        removeLevel(level);
        m_levels[level.number] = nullptr;
        m_free_numbers.push_back(level.number);
    }
    m_bones.remove(model->first_bone, model->bone_count);
    m_models.remove(id);
}
