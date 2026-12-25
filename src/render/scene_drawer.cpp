#include "scene_drawer.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <limits>

#include "debug/check.hpp"

namespace {

constexpr float N64_ROWS = 240;
constexpr float FURTHER = 3;     // times the original's distances
constexpr float HAZE = 8;        // for DrawDistance::NO_LIMIT: the fog starts at 2 km and is never complete
constexpr float NO_LIMIT = std::numeric_limits<float>::infinity();

float dot(const Vec3f& a, const Vec3f& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

Vec3f cross(const Vec3f& a, const Vec3f& b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }

Vec3f normalized(const Vec3f& v, const Vec3f& otherwise) {
    const float length = std::sqrt(dot(v, v));
    return length > 0 && std::isfinite(length) ? Vec3f{v.x / length, v.y / length, v.z / length} : otherwise;
}

// Splits a place into its cell and the rest, see CELL_SIZE.
void split(double value, std::int32_t& cell, float& rest) {
    const double whole = std::floor(value / static_cast<double>(CELL_SIZE));
    cell = static_cast<std::int32_t>(std::clamp(whole, -2147483648.0, 2147483647.0));
    rest = static_cast<float>(value - whole * static_cast<double>(CELL_SIZE));
}

template <typename T>
void setPlace(T& out, const Vec3d& position) {
    CHECK_FINITE(position.x, position.y, position.z);
    split(position.x, out.cell_x, out.x);
    split(position.y, out.cell_y, out.y);
    split(position.z, out.cell_z, out.z);
}

// Sorts by the upper halves; equal ones keep their order. For many keys much faster than std::sort,
// as it only counts: there may be a hundred thousand particles.
void sortKeys(std::vector<std::uint64_t>& keys, std::vector<std::uint64_t>& space) {
    constexpr std::size_t FEW = 512;
    if (keys.size() < FEW) {
        std::ranges::sort(keys);  // the lower halves are in the order of adding
        return;
    }
    constexpr int DIGIT_BITS = 11;
    constexpr std::uint32_t DIGITS = 1 << DIGIT_BITS;
    space.resize(keys.size());
    for (int shift = 32; shift < 64; shift += DIGIT_BITS) {
        std::uint32_t starts[DIGITS] = {};
        for (const std::uint64_t key : keys) {
            starts[key >> shift & (DIGITS - 1)]++;
        }
        std::uint32_t sum = 0;
        for (std::uint32_t& start : starts) {
            sum += std::exchange(start, sum);
        }
        for (const std::uint64_t key : keys) {
            space[starts[key >> shift & (DIGITS - 1)]++] = key;
        }
        keys.swap(space);
    }
}

// Sorts the farthest first.
std::uint32_t farthestFirst(float distance) { return ~std::bit_cast<std::uint32_t>(std::max(distance, 0.0f)); }

Mesh decalMesh() {
    Mesh mesh;
    for (const auto& [x, y] : {std::pair{-0.5f, -0.5f}, {0.5f, -0.5f}, {0.5f, 0.5f}, {-0.5f, 0.5f}}) {
        mesh.vertices.push_back({{x, y, 0}, {0, 0, 1}, x + 0.5f, 0.5f - y});
    }
    mesh.indices = {0, 1, 2, 0, 2, 3};
    mesh.parts = {{0, 6, {{}, 0}}};
    return mesh;
}

}  // namespace

void lookAt(Camera& camera, const Vec3d& target) {
    const double x = target.x - camera.eye.x;
    const double y = target.y - camera.eye.y;
    const double z = target.z - camera.eye.z;
    const double length = std::sqrt(x * x + y * y + z * z);
    if (length > 0) {
        camera.forward = {static_cast<float>(x / length), static_cast<float>(y / length), static_cast<float>(z / length)};
    }
}

SceneDrawer::SceneDrawer(TextureStore& textures, ModelStore& models)
    : m_textures(textures), m_models(models), m_decal_model(models.add(decalMesh(), "decal")) {}

// --- Scenes ---

void SceneDrawer::placeScenes(std::span<const Scene* const> scenes, FrameMemory& memory) {
    m_scenes.clear();
    m_placed.clear();
    m_bones.clear();
    std::size_t instance_count = 0;
    std::size_t sprite_count = 0;
    for (const Scene* const scene : scenes) {
        const auto [found, is_new] = m_scenes.try_emplace(scene);
        if (is_new) {
            found->second.first_instance = static_cast<std::uint32_t>(instance_count);
            found->second.instance_count = static_cast<std::uint32_t>(scene->instances.size() + scene->decals.size());
            found->second.first_sprite = static_cast<std::uint32_t>(sprite_count);
            found->second.sprite_count = static_cast<std::uint32_t>(scene->sprites.size());
            instance_count += found->second.instance_count;
            sprite_count += found->second.sprite_count;
        }
    }
    const auto instances = memory.allocate<GpuInstance>(instance_count);
    const auto sprites = memory.allocate<GpuSprite>(sprite_count);
    m_placed.resize(instance_count);
    for (const auto& [scene, placed] : m_scenes) {
        std::uint32_t number = placed.first_instance;
        for (const Instance& instance : scene->instances) {
            GpuInstance out = {};
            placeInstance(instance, *scene, m_placed[number], out);
            instances.data[number++] = out;  // in one go, as the frame's memory is slow to jump about in
        }
        for (const Decal& decal : scene->decals) {
            Instance instance;
            instance.model = m_decal_model;
            instance.position = decal.position;
            instance.rotation = decal.rotation;
            instance.scale = {decal.width, decal.height, 1};
            instance.light = decal.light;
            instance.decal_layer = decal.layer;
            GpuInstance out = {};
            placeInstance(instance, *scene, m_placed[number], out);
            out.textures = ONE_TEXTURE | m_textures.numberOf(decal.texture);
            instances.data[number++] = out;
        }
        for (std::uint32_t i = 0; i < placed.sprite_count; i++) {
            GpuSprite out = {};
            placeSprite(scene->sprites[i], out);
            sprites.data[placed.first_sprite + i] = out;
        }
    }
    const auto bones = memory.allocate<GpuBone>(m_bones.size());
    if (!m_bones.empty()) {
        std::memcpy(bones.data, m_bones.data(), m_bones.size() * sizeof(GpuBone));
    }
    m_instances_address = instances.address;
    m_sprites_address = sprites.address;
    m_bones_address = bones.address;
}

void SceneDrawer::placeInstance(const Instance& instance, const Scene& scene, Placed& placed, GpuInstance& out) {
    placed = {};
    const RenderModel* const model = m_models.find(instance.model);
    if (model == nullptr) {
        if (instance.model) {
            LOG_WARNING("render", "something to draw has a model that isn't there any more");
        }
        return;
    }
    CHECK(instance.scale.x > 0 && instance.scale.y > 0 && instance.scale.z > 0, "a model without a size", instance.scale.x,
          instance.scale.y, instance.scale.z);
    placed.model = model;
    placed.level = std::min(instance.level, static_cast<int>(model->levels.size()) - 1);
    placed.decal_layer = instance.decal_layer;
    placed.is_see_through = instance.light.alpha < 1;

    setPlace(out, instance.position);
    out.light = packColor(instance.light);
    out.glow = packColor(instance.glow);
    out.turn_x = instance.rotation.x;
    out.turn_y = instance.rotation.y;
    out.turn_z = instance.rotation.z;
    out.turn_w = instance.rotation.w;
    out.scale_x = instance.scale.x;
    out.scale_y = instance.scale.y;
    out.scale_z = instance.scale.z;
    out.flags = (instance.has_near_fog ? INSTANCE_NEAR_FOG : 0) | (instance.faces_eye ? INSTANCE_FACES_EYE : 0) |
                (instance.textures_stand_still ? INSTANCE_STILL_TEXTURES : 0);
    out.bones = model->first_bone;
    out.textures = ONE_TEXTURE | NO_TEXTURE;
    if (model->slot_count > 0 && instance.textures) {
        const RenderTextureSet* const set = m_textures.findSet(instance.textures);
        if (set != nullptr && set->count >= model->slot_count) {
            out.textures = set->first;
        } else {
            LOG_WARNING("render", "a model needs {} textures, but its set has {}", model->slot_count, set != nullptr ? set->count : 0);
        }
    }

    Sphere sphere = model->sphere;
    if (instance.first_pose != Instance::AT_REST) {
        const std::uint32_t first = placePoses(instance, *model, scene, sphere);
        if (first != Instance::AT_REST) {
            out.bones = OWN_BONES | first;
        }
    }
    const Vec3f scaled = {sphere.middle.x * instance.scale.x, sphere.middle.y * instance.scale.y, sphere.middle.z * instance.scale.z};
    const Vec3f middle = transform(boneMatrix({}, instance.rotation), scaled);
    placed.x = instance.position.x + middle.x;
    placed.y = instance.position.y + middle.y;
    placed.z = instance.position.z + middle.z;
    placed.radius = sphere.radius * std::max({instance.scale.x, instance.scale.y, instance.scale.z});
    if (instance.faces_eye) {
        // Where it turns to differs from view to view, so the sphere goes all round.
        placed.x = instance.position.x;
        placed.y = instance.position.y;
        placed.radius += std::hypot(middle.x, middle.y);
    }
}

// Works out where the bones are, and the sphere around the model in that pose. Returns the place of its bones.
std::uint32_t SceneDrawer::placePoses(const Instance& instance, const RenderModel& model, const Scene& scene, Sphere& sphere) {
    const auto first = static_cast<std::uint32_t>(m_bones.size());
    const bool has_all = instance.level == Instance::BY_DISTANCE;
    const int fixed_level = std::min(instance.level, static_cast<int>(model.levels.size()) - 1);
    const std::size_t pose_count = has_all ? model.bone_count : model.levels[fixed_level].bones.size();
    if (scene.poses.size() < pose_count || instance.first_pose > scene.poses.size() - pose_count) {
        LOG_WARNING("render", "a model needs {} poses from {} on, but the scene has {}", pose_count, instance.first_pose, scene.poses.size());
        return Instance::AT_REST;
    }
    // The parts count their bones from the model's first level, so a single level leaves a gap before it.
    m_bones.resize(m_bones.size() + model.bone_count);
    const BonePose* pose = &scene.poses[instance.first_pose];
    bool is_first = true;
    for (std::size_t number = 0; number < model.levels.size(); number++) {
        if (!has_all && static_cast<int>(number) != fixed_level) {
            continue;
        }
        const ModelLevel& level = model.levels[number];
        GpuBone* const bones = &m_bones[first + level.first_bone];
        Vec3f low;
        Vec3f high;
        bool is_empty = true;
        for (std::size_t i = 0; i < level.bones.size(); i++, pose++) {
            const GpuBone matrix = boneMatrix(pose->position, pose->rotation);
            const int parent = level.bones[i].parent;
            bones[i] = parent == Bone::NONE ? matrix : multiply(bones[parent], matrix);
            const Sphere& around = level.bone_spheres[i];
            if (is_first && around.radius >= 0) {
                const Vec3f p = transform(bones[i], around.middle);
                const float r = around.radius;
                low = is_empty ? Vec3f{p.x - r, p.y - r, p.z - r} : Vec3f{std::min(low.x, p.x - r), std::min(low.y, p.y - r), std::min(low.z, p.z - r)};
                high = is_empty ? Vec3f{p.x + r, p.y + r, p.z + r} : Vec3f{std::max(high.x, p.x + r), std::max(high.y, p.y + r), std::max(high.z, p.z + r)};
                is_empty = false;
            }
        }
        if (is_first && !is_empty) {
            sphere.middle = {(low.x + high.x) / 2, (low.y + high.y) / 2, (low.z + high.z) / 2};
            sphere.radius = std::hypot(high.x - low.x, high.y - low.y, high.z - low.z) / 2;
        }
        is_first = false;
    }
    return first;
}

void SceneDrawer::placeSprite(const Sprite& sprite, GpuSprite& out) const {
    setPlace(out, sprite.position);
    out.color = packColor(sprite.color);
    out.second_color = packColor(sprite.second_color);
    out.width = sprite.mirror_x ? -sprite.width : sprite.width;
    out.height = sprite.mirror_y ? -sprite.height : sprite.height;
    out.turn = sprite.turn;
    out.shrink = sprite.shrink;
    out.texture = m_textures.numberOf(sprite.texture);
    out.flags = static_cast<std::uint32_t>(sprite.colors);
    out.flags |= sprite.unit == SpriteUnit::METRES ? SPRITE_IN_METRES : 0;
    out.flags |= sprite.hidden_by_nearer ? 0 : SPRITE_ON_TOP;
    out.flags |= sprite.in_fog ? SPRITE_IN_FOG : 0;
    out.flags |= m_textures.drawModeOf(sprite.texture) == DrawMode::CUT_OUT ? SPRITE_CUT_OUT : 0;
}

// --- Views ---

void SceneDrawer::collectInstances(const PlacedScene& scene, const GpuView& view, const Vec3d& eye, float detail_distance) {
    // How far a sphere's middle may be outside each pair of the view's sides, times its radius.
    const float side_x = std::sqrt(view.zoom_x * view.zoom_x + 1);
    const float side_y = std::sqrt(view.zoom_y * view.zoom_y + 1);
    const Vec3f right = {view.right_x, view.right_y, view.right_z};
    const Vec3f up = {view.up_x, view.up_y, view.up_z};
    const Vec3f ahead = {view.ahead_x, view.ahead_y, view.ahead_z};
    for (std::uint32_t i = scene.first_instance; i < scene.first_instance + scene.instance_count; i++) {
        const Placed& placed = m_placed[i];
        if (placed.model == nullptr) {
            continue;
        }
        const Vec3f middle = {static_cast<float>(placed.x - eye.x), static_cast<float>(placed.y - eye.y), static_cast<float>(placed.z - eye.z)};
        const float distance = dot(middle, ahead);
        const float radius = placed.radius;
        if (distance + radius < view.near_limit || distance - radius > view.far_limit ||
            std::abs(dot(middle, right)) * view.zoom_x - distance > radius * side_x ||
            std::abs(dot(middle, up)) * view.zoom_y - distance > radius * side_y) {
            continue;
        }
        std::size_t number = 0;
        if (placed.level != Instance::BY_DISTANCE) {
            number = static_cast<std::size_t>(placed.level);
        } else if (placed.model->levels.size() > 1) {
            const float from_eye = std::sqrt(dot(middle, middle));
            const std::vector<float>& distances = placed.model->distances;
            while (number + 1 < placed.model->levels.size() && number < distances.size() && from_eye >= distances[number] * detail_distance) {
                number++;
            }
        }
        const ModelLevel& level = placed.model->levels[number];
        if (level.index_count == 0) {
            continue;
        }
        if (placed.decal_layer > 0) {
            // By layer, then the farthest first; that part of the distance is plenty.
            const std::uint64_t layer = std::min(placed.decal_layer, 0xFFFF);
            m_decal_keys.push_back((layer << 48) | (std::uint64_t(farthestFirst(distance) >> 16) << 32) | m_sorted.size());
            m_sorted.push_back({i, &level, 0, level.index_count});
            continue;
        }
        const std::uint32_t sorted_start = placed.is_see_through ? 0 : level.kind_start[DRAW_SEE_THROUGH];
        if (sorted_start < level.index_count) {
            m_see_through_keys.push_back(std::uint64_t(farthestFirst(distance)) << 32 | m_sorted.size());
            m_sorted.push_back({i, &level, sorted_start, level.index_count - sorted_start});
        }
        if (sorted_start > 0) {
            m_seen.push_back({i, &level});
            if (m_level_counts[level.number]++ == 0) {
                m_levels_in_view.push_back(&level);
            }
        }
    }
}

void SceneDrawer::collectSprites(const PlacedScene& scene, const Scene& source, const GpuView& view, const Vec3d& eye) {
    const Vec3f right = {view.right_x, view.right_y, view.right_z};
    const Vec3f up = {view.up_x, view.up_y, view.up_z};
    const Vec3f ahead = {view.ahead_x, view.ahead_y, view.ahead_z};
    for (std::uint32_t i = 0; i < scene.sprite_count; i++) {
        const Sprite& sprite = source.sprites[i];
        const Vec3f middle = {static_cast<float>(sprite.position.x - eye.x), static_cast<float>(sprite.position.y - eye.y),
                              static_cast<float>(sprite.position.z - eye.z)};
        const float distance = dot(middle, ahead);
        if (distance < view.near_limit || distance > view.far_limit) {
            continue;
        }
        // In sizes of the view: 1 is its edge.
        const float radius = std::hypot(sprite.width, sprite.height) / 2;
        const bool is_in_metres = sprite.unit == SpriteUnit::METRES;
        const float margin_x = is_in_metres ? radius * view.zoom_x / distance : radius * view.row_x;
        const float margin_y = is_in_metres ? radius * view.zoom_y / distance : radius * view.row_y;
        if (std::abs(dot(middle, right)) * view.zoom_x / distance > 1 + margin_x || std::abs(dot(middle, up)) * view.zoom_y / distance > 1 + margin_y) {
            continue;
        }
        // What nothing hides comes last, but still in the order of its distance.
        const float sorted_by = sprite.hidden_by_nearer ? distance : view.near_limit * (1 - view.near_limit / distance / 2);
        m_see_through_keys.push_back(std::uint64_t(farthestFirst(sorted_by)) << 32 | m_sorted.size());
        m_sorted.push_back({scene.first_sprite + i, nullptr});
    }
}

void SceneDrawer::addSorted(std::vector<std::uint64_t>& keys, PipelineKind model_kind, std::vector<Run>& runs, ViewDraws& draws) {
    sortKeys(keys, m_sort_space);
    bool was_sprite = false;
    for (const std::uint64_t key : keys) {
        const Sorted& sorted = m_sorted[static_cast<std::uint32_t>(key)];
        const bool is_sprite = sorted.level == nullptr;
        const auto place = static_cast<std::uint32_t>(m_drawn.size());
        m_drawn.push_back(sorted.item);
        draws.instances++;
        if (is_sprite && was_sprite) {
            m_commands.back().instanceCount++;  // sprites next to each other are one draw
            draws.triangles += 2;
            continue;
        }
        const PipelineKind kind = is_sprite ? PipelineKind::SPRITE : model_kind;
        if (runs.empty() || runs.back().kind != kind) {
            runs.push_back({kind, static_cast<std::uint32_t>(m_commands.size()), 0});
        }
        runs.back().count++;
        if (is_sprite) {
            // Read as a VkDrawIndirectCommand: 4 corners, 1 instance, from corner 0, from this instance.
            m_commands.push_back({4, 1, 0, static_cast<std::int32_t>(place), 0});
            draws.triangles += 2;
        } else {
            m_commands.push_back({sorted.index_count, 1, sorted.level->first_index + sorted.first_index,
                                  static_cast<std::int32_t>(sorted.level->first_vertex), place});
            draws.triangles += sorted.index_count / 3;
        }
        was_sprite = is_sprite;
    }
}

SceneDrawer::ViewDraws SceneDrawer::prepareView(const View& view, const PixelRect& rect, const PixelRect& picture,
                                                const RenderSettings& settings, FrameMemory& memory) {
    const Camera& camera = view.camera;
    const Scene& scene = *view.scene;
    CHECK(camera.near_limit > 0 && camera.view_angle > 0 && camera.view_angle < 180, "a camera that can't see", camera.near_limit,
          camera.view_angle);

    GpuView out = {};
    out.vertices = m_models.vertices().address;
    out.parts = m_models.parts().address;
    out.rest_bones = m_models.restBones().address;
    out.frame_bones = m_bones_address;
    out.instances = m_instances_address;
    out.sprites = m_sprites_address;
    out.textures = m_textures.list();
    out.texture_sets = m_textures.sets();

    Vec3d eye = camera.eye;
    split(eye.x, out.eye_cell_x, out.eye_x);
    split(eye.y, out.eye_cell_y, out.eye_y);
    split(eye.z, out.eye_cell_z, out.eye_z);
    const Vec3f ahead = normalized(camera.forward, {0, 1, 0});
    // Looking straight up or down, "up" doesn't say which way is right.
    const Vec3f right = normalized(cross(ahead, camera.up), std::abs(ahead.z) > 0.5f ? Vec3f{1, 0, 0} : normalized(cross(ahead, {0, 0, 1}), {1, 0, 0}));
    const Vec3f up = cross(right, ahead);
    out.ahead_x = ahead.x, out.ahead_y = ahead.y, out.ahead_z = ahead.z;
    out.right_x = right.x, out.right_y = right.y, out.right_z = right.z;
    out.up_x = up.x, out.up_y = up.y, out.up_z = up.z;

    constexpr float TO_RADIANS = 3.14159265f / 180;
    out.zoom_y = 1 / std::tan(camera.view_angle * TO_RADIANS / 2);
    out.zoom_x = out.zoom_y * static_cast<float>(rect.height()) / (static_cast<float>(rect.width()) * camera.stretch);
    out.near_limit = camera.near_limit;
    out.row_y = 2 * static_cast<float>(picture.height()) / (N64_ROWS * static_cast<float>(rect.height()));
    out.row_x = 2 * static_cast<float>(picture.height()) / (N64_ROWS * static_cast<float>(rect.width()));

    // The N64's depth is far / (far - near) * (1 - near / distance).
    const bool has_limit = camera.far_limit > camera.near_limit;
    out.depth_full = has_limit ? camera.far_limit / (camera.far_limit - camera.near_limit) : 1;
    out.depth_near = out.depth_full * camera.near_limit;
    // To see further, the fog's distances are stretched with the limit.
    float stretched = 1;
    out.far_limit = has_limit ? camera.far_limit : NO_LIMIT;
    float fog_depth_full = out.depth_full;
    if (settings.draw_distance == DrawDistance::FURTHER) {
        stretched = FURTHER;
        out.far_limit *= FURTHER;
    } else if (settings.draw_distance == DrawDistance::NO_LIMIT) {
        stretched = HAZE;
        out.far_limit = NO_LIMIT;
        fog_depth_full = 1;
    }
    if (scene.fog.is_on && scene.fog.end > scene.fog.start) {
        const float range = scene.fog.end - scene.fog.start;
        out.fog_full = (fog_depth_full - scene.fog.start) / range;
        out.fog_near = fog_depth_full * camera.near_limit * stretched / range;
        out.near_fog_full = out.fog_full;
        out.near_fog_near = out.fog_near;
        const float near_far = scene.fog.near_far_limit;
        if (settings.draw_distance == DrawDistance::N64 && has_limit && near_far > camera.near_limit && near_far < camera.far_limit) {
            const float full = near_far / (near_far - camera.near_limit);
            out.near_fog_full = (full - scene.fog.start) / range;
            out.near_fog_near = full * camera.near_limit / range;
        }
    }
    out.fog_color = packColor(scene.fog.color);
    out.tint = packColor(scene.tint);
    out.horizon = packColor(scene.background.horizon);
    out.above = packColor(scene.background.above);
    const Panorama& panorama = scene.background.panorama;
    if (const RenderTextureSet* const strips = m_textures.findSet(panorama.strips); strips != nullptr && strips->count > 0) {
        CHECK(panorama.strip_width > 0 && panorama.strip_height > 0, "a panorama without a size");
        out.sky_set = strips->first;
        out.sky_count = strips->count;
        out.strip_width = panorama.strip_width;
        out.strip_height = panorama.strip_height;
        const SkyPart sky = view.sky.value_or(SkyPart{std::atan2(ahead.y, ahead.x) / TO_RADIANS, ahead.z});
        CHECK(sky.width > 0 && sky.right > sky.left, "a view without a part of the sky", sky.left, sky.right);
        const float fitting = N64_ROWS * static_cast<float>(rect.width()) / static_cast<float>(rect.height());
        const float columns = (panorama.columns > 0 ? panorama.columns : fitting) * sky.width;
        out.sky_top = panorama.top + sky.rise * panorama.rows_by_pitch;
        out.sky_columns = columns * (sky.right - sky.left);
        const float ring = panorama.strip_width * static_cast<float>(strips->count);
        const float left = (panorama.first_heading - sky.heading) / 360 * ring + columns * (sky.left - 0.5f);
        // Never below 0, as the shader counts the strips from there.
        out.sky_left = left - std::floor(left / ring) * ring;
    }
    out.time_ms = static_cast<std::uint32_t>(static_cast<std::uint64_t>(std::max(scene.seconds, 0.0) * 1000));
    out.texture_filter = static_cast<std::uint32_t>(settings.texture_filter);
    out.smooth_distance = settings.smooth_distance;

    m_seen.clear();
    m_levels_in_view.clear();
    m_level_counts.assign(m_models.levels().size(), 0);
    m_sorted.clear();
    m_decal_keys.clear();
    m_see_through_keys.clear();
    m_commands.clear();
    m_drawn.clear();
    for (const Scene* const shown : {view.scene, view.only_here}) {
        if (shown != nullptr) {
            const PlacedScene& placed = m_scenes.at(shown);
            collectInstances(placed, out, eye, std::max(settings.detail_distance, 0.0f));
            collectSprites(placed, *shown, out, eye);
        }
    }

    // Where two surfaces are equally far away the later one is seen. So the order must stay the same from
    // frame to frame, whatever is in view.
    std::ranges::sort(m_levels_in_view, {}, &ModelLevel::number);

    ViewDraws draws;
    draws.instances = m_seen.size();
    // All instances of one level together: one command draws them.
    m_drawn.resize(m_seen.size());
    std::vector<std::uint32_t>& ends = m_level_counts;
    std::uint32_t start = 0;
    for (const auto kind : {DRAW_SOLID, DRAW_CUT_OUT}) {
        const auto first_command = static_cast<std::uint32_t>(m_commands.size());
        std::uint32_t first_instance = 0;
        for (const ModelLevel* const level : m_levels_in_view) {
            const std::uint32_t instance_count = kind == DRAW_SOLID ? ends[level->number] : ends[level->number] - first_instance;
            const std::uint32_t index_count = level->kind_start[kind + 1] - level->kind_start[kind];
            if (index_count > 0) {
                m_commands.push_back({index_count, instance_count, level->first_index + level->kind_start[kind],
                                      static_cast<std::int32_t>(level->first_vertex), first_instance});
                draws.triangles += std::uint64_t(index_count / 3) * instance_count;
            }
            first_instance += instance_count;
            if (kind == DRAW_SOLID) {
                ends[level->number] = first_instance;  // from now on, where this level's instances end
            }
        }
        const auto count = static_cast<std::uint32_t>(m_commands.size()) - first_command;
        if (count > 0) {
            const bool is_solid = kind == DRAW_SOLID;
            (is_solid ? draws.solid : draws.cut_out).push_back({is_solid ? PipelineKind::SOLID : PipelineKind::CUT_OUT, first_command, count});
        }
        start = first_instance;
    }
    CHECK(start == m_seen.size(), "instances got lost", start, m_seen.size());
    // From the last to the first, so that they keep their order.
    for (std::size_t i = m_seen.size(); i-- > 0;) {
        m_drawn[--ends[m_seen[i].level->number]] = m_seen[i].instance;
    }
    addSorted(m_decal_keys, PipelineKind::DECAL, draws.decals, draws);
    addSorted(m_see_through_keys, PipelineKind::SEE_THROUGH, draws.see_through, draws);

    const auto drawn = memory.allocate<std::uint32_t>(m_drawn.size());
    if (!m_drawn.empty()) {
        std::memcpy(drawn.data, m_drawn.data(), m_drawn.size() * sizeof(std::uint32_t));
    }
    out.drawn = drawn.address;
    const auto commands = memory.allocate<VkDrawIndexedIndirectCommand>(m_commands.size());
    if (!m_commands.empty()) {
        std::memcpy(commands.data, m_commands.data(), m_commands.size() * sizeof(VkDrawIndexedIndirectCommand));
    }
    draws.commands = commands.buffer;
    draws.commands_offset = commands.offset;
    const auto view_data = memory.allocate<GpuView>(1);
    *view_data.data = out;
    draws.view = view_data.address;
    return draws;
}
