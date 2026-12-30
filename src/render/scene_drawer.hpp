// Turns scenes and cameras into draw commands. Only for the renderer's own files.
#pragma once

#include <cstdint>
#include <map>
#include <span>
#include <utility>
#include <vector>

#include "gpu_types.hpp"
#include "lamp_tiles.hpp"
#include "pipelines.hpp"
#include "renderer.hpp"
#include "shadow_maps.hpp"
#include "stores.hpp"
#include "uploads.hpp"

// The part of an image that a view covers, in pixels.
struct PixelRect {
    int left = 0, top = 0, right = 0, bottom = 0;
    int width() const { return right - left; }
    int height() const { return bottom - top; }
};

class SceneDrawer {
public:
    SceneDrawer(TextureStore& textures, ModelStore& models);

    // Once a frame: puts everything in these scenes into the frame's memory. Views share it.
    void placeScenes(std::span<const Scene* const> scenes, FrameMemory& memory);

    // Commands of the same kind that follow each other.
    struct Run {
        PipelineKind kind;
        std::uint32_t first = 0;
        std::uint32_t count = 0;
    };
    struct ViewDraws {
        VkDeviceAddress view = 0;
        VkBuffer commands = VK_NULL_HANDLE;
        std::uint64_t commands_offset = 0;
        std::vector<Run> solid;
        std::vector<Run> cut_out;      // their edges are mixed with what is behind, so after all that is solid
        std::vector<Run> decals;       // the lowest layer first
        std::vector<Run> see_through;  // the farthest first
        std::uint32_t falling = 0;     // drops and flakes
        std::uint32_t lights = 0;      // of which the beams and glows are seen
        std::uint32_t halos = 0;
        bool windows_glow = false;     // those far away
        bool is_hot = false;           // the air shimmers
        std::uint64_t instances = 0;
        std::uint64_t triangles = 0;
    };
    // What this view sees. `picture_height` is that of the picture the view is a part of.
    // `depth_picture`: the number of the texture that will have the picture's depth, for the halos and the heat.
    // `shadows`: from prepareShadows() for the same view, and the map that they are drawn to; nothing without shadows. `lamp_map`:
    // the one for prepareLampShadows().
    ViewDraws prepareView(const View& view, const PixelRect& rect, const PixelRect& picture, const RenderSettings& settings,
                          FrameMemory& memory, std::uint32_t depth_picture, const ViewDraws* shadows = nullptr, std::uint32_t shadow_map = 0, std::uint32_t lamp_map = 0);
    // What the sun sees around a view.
    ViewDraws prepareShadows(const View& view, const RenderSettings& settings, FrameMemory& memory);
    // What the lamps near a view's camera see, those that light the most. prepareView() for the same view must come next. The
    // place in the list is the part of the map.
    std::vector<ViewDraws> prepareLampShadows(const View& view, const RenderSettings& settings, FrameMemory& memory);

private:
    // An instance, or a decal, with what is needed to choose what is drawn.
    struct Placed {
        double x, y, z;  // the middle of a sphere around it
        float radius;
        const RenderModel* model;  // null: not drawn
        std::int32_t level;  // or Instance::BY_DISTANCE
        std::int32_t decal_layer;
        bool is_see_through;
    };
    struct PlacedScene {
        std::uint32_t first_instance = 0, instance_count = 0;
        std::uint32_t first_sprite = 0, sprite_count = 0;
        std::uint32_t first_corner = 0, triangle_count = 0;  // the corners are among the sprites
    };
    struct Seen {
        std::uint32_t instance;
        const ModelLevel* level;
    };
    // Something that must be drawn after what lies behind it.
    struct Sorted {
        std::uint32_t item;            // instance, sprite or first corner of a triangle
        const ModelLevel* level;       // null: a sprite
        std::uint32_t first_index = 0;  // from the level's
        std::uint32_t index_count = 0;  // of a sprite: its corners
    };

    void placeInstance(const Instance& instance, const Scene& scene, Placed& placed, GpuInstance& out);
    void placeSprite(const Sprite& sprite, GpuSprite& out) const;
    void placeTriangle(const Triangle& triangle, GpuSprite* out) const;  // three of them
    std::uint32_t placePoses(const Instance& instance, const RenderModel& model, const Scene& scene, Sphere& sphere);
    // Where the shaders find everything.
    GpuView startView();
    void setLight(GpuView& out, const Scene& scene, const RenderSettings& settings) const;
    // The panorama: which part of it this view shows. `rect`: see prepareView().
    void setSky(GpuView& out, const View& view, const PixelRect& rect) const;
    void setWeather(GpuView& out, const View& view) const;
    // The lamps nearest to the camera, for all that they light and for their beams. `rect`: see prepareView().
    void setLamps(GpuView& out, const View& view, const PixelRect& rect, FrameMemory& memory);
    // Returns how many there are.
    std::uint32_t setHalos(GpuView& out, const View& view, FrameMemory& memory);
    // For the shadow map, whose middle is `middle`. `eye` is the player's camera: his levels of detail throw the shadows.
    void collectCasters(const PlacedScene& scene, const GpuView& sun, const Vec3d& middle, const Vec3d& eye, float detail_distance);
    void collectLampCasters(const PlacedScene& scene, const GpuView& lamp, const Vec3d& place, const Vec3d& eye, float detail_distance);
    void addSeen(std::uint32_t instance, const ModelLevel& level);
    // Turns what was collected into commands, and brings all of it to the card.
    ViewDraws arrange(GpuView& out, PipelineKind solid, PipelineKind cut_out, FrameMemory& memory);
    void collectInstances(const PlacedScene& scene, const GpuView& view, const Vec3d& eye, float detail_distance);
    void collectSprites(const PlacedScene& scene, const Scene& source, const GpuView& view, const Vec3d& eye);
    void collectTriangles(const PlacedScene& scene, const Scene& source, const GpuView& view, const Vec3d& eye);
    // Adds the commands for things in the order of their keys, the lowest first.
    void addSorted(std::vector<std::uint64_t>& keys, PipelineKind model_kind, std::vector<Run>& runs, ViewDraws& draws);

    TextureStore& m_textures;
    ModelStore& m_models;
    ModelId m_decal_model;

    // For one frame. Kept, so that they needn't be allocated anew.
    std::map<const Scene*, PlacedScene> m_scenes;
    std::vector<Placed> m_placed;
    std::vector<GpuBone> m_bones;
    VkDeviceAddress m_instances_address = 0;
    VkDeviceAddress m_sprites_address = 0;
    VkDeviceAddress m_bones_address = 0;

    // For one view.
    std::vector<Seen> m_seen;
    std::vector<std::uint32_t> m_level_counts;        // by ModelLevel::number
    std::vector<const ModelLevel*> m_levels_in_view;
    std::vector<Sorted> m_sorted;                     // decals and see-through things
    std::vector<std::uint64_t> m_decal_keys;          // the upper half sorts, the lower is the place in m_sorted
    std::vector<std::uint64_t> m_see_through_keys;
    std::vector<std::uint64_t> m_sort_space;
    std::vector<VkDrawIndexedIndirectCommand> m_commands;
    struct LampShadow {
        VkDeviceAddress view;
        std::uint32_t tile;
        float strength;
    };
    std::map<const Light*, LampShadow> m_lamp_shadows;  // of the lamps that have some
    std::vector<GpuLight> m_lamps;
    LampTiles m_lamp_tiles;
    std::vector<std::pair<float, GpuHalo>> m_halos;  // with their distances
    std::vector<std::uint32_t> m_drawn;               // for GpuView::drawn
};
