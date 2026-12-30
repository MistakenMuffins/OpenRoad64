// What the game gave the renderer to draw, on the graphics card. Only for the renderer's own files.
#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "core/slot_list.hpp"
#include "gpu.hpp"
#include "gpu_types.hpp"
#include "renderer.hpp"
#include "uploads.hpp"

std::uint32_t packColor(const Rgba& color);

// Behind the IDs of scene.hpp.
struct RenderTexture {
    std::uint32_t number = 0;
    Image image;
    DrawMode draw_mode = DrawMode::SOLID;
};
struct RenderTextureSet {
    std::uint32_t first = 0;  // in the buffer of all sets
    std::uint32_t count = 0;
};

// All textures lie in one descriptor set, so that no draw has to choose any. A texture's number is
// its place in the set and in the list of GpuTexture.
class TextureStore {
public:
    TextureStore(Gpu& gpu, Uploader& uploader);
    ~TextureStore();
    TextureStore(const TextureStore&) = delete;
    TextureStore& operator=(const TextureStore&) = delete;

    TextureId add(const Texture& texture, std::string_view name);
    void remove(TextureId id);
    // Gives NO_TEXTURE for one that isn't there.
    std::uint32_t numberOf(TextureId id) const;
    DrawMode drawModeOf(TextureId id) const;

    TextureSetId addSet(std::span<const TextureId> textures);
    void removeSet(TextureSetId id);
    const RenderTextureSet* findSet(TextureSetId id) const { return m_sets.find(id); }

    // For pictures that the renderer itself draws and then reads.
    std::uint32_t addView(VkImageView view, std::uint32_t width, std::uint32_t height);
    void removeView(std::uint32_t number);

    void setAnisotropy(int anisotropy);

    VkDescriptorSetLayout layout() const { return m_layout; }
    VkDescriptorSet descriptors() const { return m_descriptors; }
    VkDeviceAddress list() const { return m_list.buffer().address; }
    VkDeviceAddress sets() const { return m_set_list.buffer().address; }

private:
    static constexpr int SAMPLER_COUNT = 8;

    void makeSamplers();
    void makeDescriptors(std::uint32_t capacity);
    void writeDescriptor(std::uint32_t number, VkImageView view);
    std::uint32_t addToList(const GpuTexture& info, VkImageView view);

    Gpu& m_gpu;
    Uploader& m_uploader;
    GrowingBuffer m_list;      // GpuTexture
    GrowingBuffer m_set_list;  // numbers of textures
    SlotList<RenderTexture> m_textures;
    SlotList<RenderTextureSet> m_sets;
    std::vector<VkImageView> m_views;  // by number

    VkDescriptorSetLayout m_layout = VK_NULL_HANDLE;
    VkDescriptorPool m_pool = VK_NULL_HANDLE;
    VkDescriptorSet m_descriptors = VK_NULL_HANDLE;
    std::uint32_t m_capacity = 0;
    std::array<VkSampler, SAMPLER_COUNT> m_samplers{};
    int m_anisotropy = 16;
};

struct Sphere {
    Vec3f middle;
    float radius = 0;
};

// The triangles that are drawn in the same way.
enum DrawKind { DRAW_SOLID, DRAW_CUT_OUT, DRAW_SEE_THROUGH, DRAW_KIND_COUNT };

struct ModelLevel {
    std::uint32_t number = 0;  // among all levels of all models
    std::uint32_t first_vertex = 0, vertex_count = 0;
    std::uint32_t first_index = 0, index_count = 0;
    std::uint32_t first_part = 0, part_count = 0;
    std::uint32_t first_bone = 0;  // among those of all levels of the model
    std::array<std::uint32_t, DRAW_KIND_COUNT + 1> kind_start{};  // from first_index; each kind ends where the next starts
    std::vector<Bone> bones;
    std::vector<Sphere> bone_spheres;  // around what hangs on each bone, from the bone; radius below 0: nothing
};

// A place and turn as a matrix.
GpuBone boneMatrix(const Vec3f& position, const Quat& rotation);
GpuBone multiply(const GpuBone& parent, const GpuBone& child);
Vec3f transform(const GpuBone& bone, const Vec3f& point);

struct RenderModel {
    std::vector<ModelLevel> levels;
    std::vector<float> distances;
    std::uint32_t first_bone = 0;  // at rest, those of all levels one after the other
    std::uint32_t bone_count = 0;
    Sphere sphere;                 // around all levels at rest
    std::uint32_t slot_count = 0;  // how many textures an instance must bring
};

// All vertices lie in one buffer and all indices in another, so that one command can draw many models.
class ModelStore {
public:
    ModelStore(Gpu& gpu, Uploader& uploader, const TextureStore& textures);

    ModelId add(const Model& model, const ModelOptions& options, std::string_view name);
    ModelId add(const Mesh& mesh, std::string_view name);
    void remove(ModelId id);
    const RenderModel* find(ModelId id) const { return m_models.find(id); }

    // By ModelLevel::number; null where there is none now.
    const std::vector<const ModelLevel*>& levels() const { return m_levels; }

    const Buffer& vertices() const { return m_vertices.buffer(); }
    const Buffer& indices() const { return m_indices.buffer(); }
    const Buffer& parts() const { return m_parts.buffer(); }
    const Buffer& restBones() const { return m_bones.buffer(); }

private:
    struct Part {
        std::uint32_t first_index;
        std::uint32_t index_count;
        std::uint32_t bone;
        PartPicture picture;
        bool is_road = false;
        bool has_seed = false;
    };
    struct Source {
        std::span<const Vertex> vertices;
        std::span<const std::uint8_t> colors;
        std::span<const std::uint32_t> indices;
        std::vector<Part> parts;
        std::vector<Bone> bones;
        std::vector<std::uint8_t> pieces = {};  // the number of each vertex's loose piece. Empty: there is only one
    };
    static std::vector<GpuBone> bonesAtRest(const std::vector<Bone>& bones);
    static std::vector<GpuVertex> packVertices(const Source& source);
    DrawKind drawKindOf(const Source& source, const Part& part) const;
    static void addTriangles(const Source& source, std::uint32_t part, std::vector<GpuVertex>& vertices, std::vector<std::uint32_t>& indices);
    static void findSpheres(const Source& source, const std::vector<GpuBone>& at_rest, ModelLevel& level, RenderModel& model);
    // Adds it to the model. The bones at rest of all levels are collected in `rest_bones`.
    void addLevel(const Source& source, RenderModel& model, std::vector<GpuBone>& rest_bones);
    void removeLevel(const ModelLevel& level);
    ModelId addModel(RenderModel model, const std::vector<GpuBone>& rest_bones);

    const TextureStore& m_textures;
    GrowingBuffer m_vertices;
    GrowingBuffer m_indices;
    GrowingBuffer m_parts;
    GrowingBuffer m_bones;
    SlotList<RenderModel> m_models;
    std::vector<const ModelLevel*> m_levels;
    std::vector<std::uint32_t> m_free_numbers;
};
