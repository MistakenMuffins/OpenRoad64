#include "scene_drawer.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <limits>

#include "debug/check.hpp"
#include "vectors.hpp"

namespace {

constexpr float N64_ROWS = 240;
constexpr float FURTHER = 3;     // times the original's distances
constexpr float HAZE = 8;        // for DrawDistance::NO_LIMIT: the fog starts at 2 km and is never complete
constexpr float SHADOW_REACH = SHADOW_BLOCK * SHADOW_MAP_SIZE / 2;  // from the middle of the map to its edge
constexpr float SHADOW_AHEAD = SHADOW_REACH * 0.7f;  // the middle lies so far in front of the camera
constexpr float SHADOW_DEPTH = 400;                  // before and behind that, as the sun looks
constexpr float LOWEST_LIGHT = 0.2f;                 // the sine of the height below which the sun gets no stronger on slopes
constexpr float NO_LIMIT = std::numeric_limits<float>::infinity();
constexpr float TO_RADIANS = 3.14159265f / 180;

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

void setEye(GpuView& out, const Vec3d& eye) {
    split(eye.x, out.eye_cell_x, out.eye_x);
    split(eye.y, out.eye_cell_y, out.eye_y);
    split(eye.z, out.eye_cell_z, out.eye_z);
}

// Which way a view looks, each with length 1.
struct ViewAxes {
    Vec3f right, up, ahead;
};
void setAxes(GpuView& out, const ViewAxes& axes) {
    out.right_x = axes.right.x, out.right_y = axes.right.y, out.right_z = axes.right.z;
    out.up_x = axes.up.x, out.up_y = axes.up.y, out.up_z = axes.up.z;
    out.ahead_x = axes.ahead.x, out.ahead_y = axes.ahead.y, out.ahead_z = axes.ahead.z;
}
ViewAxes axesOf(const GpuView& view) {
    return {{view.right_x, view.right_y, view.right_z}, {view.up_x, view.up_y, view.up_z}, {view.ahead_x, view.ahead_y, view.ahead_z}};
}

// Which of a model's levels is shown from that far away.
const ModelLevel& levelAt(const RenderModel& model, std::int32_t wanted, float from_eye, float detail_distance) {
    if (wanted != Instance::BY_DISTANCE) {
        return model.levels[static_cast<std::size_t>(wanted)];
    }
    std::size_t number = 0;
    while (number + 1 < model.levels.size() && number < model.distances.size() && from_eye >= model.distances[number] * detail_distance) {
        number++;
    }
    return model.levels[number];
}

constexpr float THICK_START = 12, THICK_END = 80;  // metres: where the thickest fog begins, and where nothing is left to see
constexpr float MOST_SIGHT = 6000;  // from there on the fog comes nearer if there was no end

// Fog is full - near / distance, so these say where it begins and ends. `thickness`: see Fog.
void thicken(float& full, float& near_part, float thickness) {
    const float start = near_part / full;
    const float end = full > 1 ? std::min(near_part / (full - 1), MOST_SIGHT) : MOST_SIGHT;
    const float new_start = start * std::pow(std::min(THICK_START / start, 1.0f), thickness);
    const float new_end = end * std::pow(std::min(THICK_END / end, 1.0f), thickness);
    near_part = 1 / (1 / new_start - 1 / new_end);
    full = near_part / new_start;
}

// How far one sees, and how much of that the fog hides, which goes by the N64's depth.
void setDepthAndFog(GpuView& out, const Camera& camera, const Fog& fog, DrawDistance draw_distance) {
    out.near_limit = camera.near_limit;
    // The N64's depth is far / (far - near) * (1 - near / distance).
    const bool has_limit = camera.far_limit > camera.near_limit;
    out.depth_full = has_limit ? camera.far_limit / (camera.far_limit - camera.near_limit) : 1;
    out.depth_near = out.depth_full * camera.near_limit;
    // To see further, the fog's distances are stretched with the limit.
    float stretched = 1;
    out.far_limit = has_limit ? camera.far_limit : NO_LIMIT;
    float fog_depth_full = out.depth_full;
    if (draw_distance == DrawDistance::FURTHER) {
        stretched = FURTHER;
        out.far_limit *= FURTHER;
    } else if (draw_distance == DrawDistance::NO_LIMIT) {
        stretched = HAZE;
        out.far_limit = NO_LIMIT;
        fog_depth_full = 1;
    }
    if (fog.is_on && fog.end > fog.start) {
        const float range = fog.end - fog.start;
        out.fog_full = (fog_depth_full - fog.start) / range;
        out.fog_near = fog_depth_full * camera.near_limit * stretched / range;
        out.near_fog_full = out.fog_full;
        out.near_fog_near = out.fog_near;
        const float near_far = fog.near_far_limit;
        if (draw_distance == DrawDistance::N64 && has_limit && near_far > camera.near_limit && near_far < camera.far_limit) {
            const float full = near_far / (near_far - camera.near_limit);
            out.near_fog_full = (full - fog.start) / range;
            out.near_fog_near = full * camera.near_limit / range;
        }
        if (fog.thickness > 0 && out.fog_full > 0 && out.near_fog_full > 0) {
            thicken(out.fog_full, out.fog_near, fog.thickness);
            thicken(out.near_fog_full, out.near_fog_near, fog.thickness);
        }
    }
}

Rgba multiply(const Rgba& a, const Rgba& b) { return {a.red * b.red, a.green * b.green, a.blue * b.blue, a.alpha * b.alpha}; }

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

// From the middle of a lamp's cone to the corner of its puddle that is the furthest from there, in degrees.
float poolAngle(const Light& light) {
    if (light.pool.strength <= 0) {
        return 0;
    }
    const Vec3f to = normalized(light.direction, {1, 0, 0}), along = normalized(light.pool_along, {1, 0, 0}), right = normalized(cross(along, {0, 0, 1}), {0, 1, 0});
    const Vec3f up = cross(right, along);
    float least = 1;
    for (const float y : {light.pool.ahead - light.pool.half_length, light.pool.ahead + light.pool.half_length}) {
        const float x = light.pool.half_width, z = -light.pool.height;
        const Vec3f corner = {along.x * y + right.x * x + up.x * z, along.y * y + right.y * x + up.y * z, along.z * y + right.z * x + up.z * z};
        least = std::min(least, dot(normalized(corner, to), to));
    }
    return std::acos(std::clamp(least, -1.0f, 1.0f)) / TO_RADIANS;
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
            found->second.first_corner = static_cast<std::uint32_t>(sprite_count);
            found->second.triangle_count = static_cast<std::uint32_t>(scene->triangles.size());
            sprite_count += 3 * scene->triangles.size();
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
        for (std::uint32_t i = 0; i < placed.triangle_count; i++) {
            placeTriangle(scene->triangles[i], &sprites.data[placed.first_corner + 3 * i]);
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
    out.light = packColor(instance.ignores_light ? Rgba{1, 1, 1, instance.light.alpha} : instance.light);
    out.glow = packColor(instance.glow);
    out.turn_x = instance.rotation.x;
    out.turn_y = instance.rotation.y;
    out.turn_z = instance.rotation.z;
    out.turn_w = instance.rotation.w;
    out.scale_x = instance.scale.x;
    out.scale_y = instance.scale.y;
    out.scale_z = instance.scale.z;
    out.flags = (instance.has_near_fog ? INSTANCE_NEAR_FOG : 0) | (instance.faces_eye ? INSTANCE_FACES_EYE : 0) |
                (instance.textures_stand_still ? INSTANCE_STILL_TEXTURES : 0) | (instance.has_one_shade ? INSTANCE_ONE_SHADE : 0) |
                (instance.ignores_light ? INSTANCE_IGNORES_LIGHT : 0) | (instance.has_dark_blinkers ? INSTANCE_DARK_BLINKERS : 0);
    out.hidden_pieces = instance.hidden_pieces;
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
    out.radius = placed.radius;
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
    out.flags |= sprite.ignores_light ? SPRITE_IGNORES_LIGHT : 0;
    out.flags |= sprite.catches_light && sprite.stands_along ? SPRITE_CATCHES_LIGHT : 0;
    if (sprite.stands_along) {
        out.flags |= SPRITE_STANDS;
        out.along_x = sprite.stands_along->x, out.along_y = sprite.stands_along->y;
    }
    out.flags |= m_textures.drawModeOf(sprite.texture) == DrawMode::CUT_OUT ? SPRITE_CUT_OUT : 0;
}

void SceneDrawer::placeTriangle(const Triangle& triangle, GpuSprite* out) const {
    for (const Triangle::Corner& corner : triangle.corners) {
        GpuSprite placed = {};
        setPlace(placed, corner.position);
        placed.color = packColor(corner.color);
        placed.width = corner.u;
        placed.height = corner.v;
        placed.texture = m_textures.numberOf(triangle.texture);
        placed.flags = SPRITE_TRIANGLE | (triangle.in_fog ? SPRITE_IN_FOG : 0);
        placed.flags |= m_textures.drawModeOf(triangle.texture) == DrawMode::CUT_OUT ? SPRITE_CUT_OUT : 0;
        *out++ = placed;
    }
}

// --- Views ---

void SceneDrawer::collectInstances(const PlacedScene& scene, const GpuView& view, const Vec3d& eye, float detail_distance) {
    // How far a sphere's middle may be outside each pair of the view's sides, times its radius.
    const float side_x = std::sqrt(view.zoom_x * view.zoom_x + 1);
    const float side_y = std::sqrt(view.zoom_y * view.zoom_y + 1);
    const auto [right, up, ahead] = axesOf(view);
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
        const ModelLevel& level = levelAt(*placed.model, placed.level, std::sqrt(dot(middle, middle)), detail_distance);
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
            addSeen(i, level);
        }
    }
}

void SceneDrawer::addSeen(std::uint32_t instance, const ModelLevel& level) {
    m_seen.push_back({instance, &level});
    if (m_level_counts[level.number]++ == 0) {
        m_levels_in_view.push_back(&level);
    }
}

// What may throw a shadow into the map. See-through things don't.
void SceneDrawer::collectCasters(const PlacedScene& scene, const GpuView& sun, const Vec3d& middle, const Vec3d& eye, float detail_distance) {
    const auto [right, up, ahead] = axesOf(sun);
    for (std::uint32_t i = scene.first_instance; i < scene.first_instance + scene.instance_count; i++) {
        const Placed& placed = m_placed[i];
        if (placed.model == nullptr || placed.decal_layer > 0 || placed.is_see_through) {
            continue;
        }
        const Vec3f place = {static_cast<float>(placed.x - middle.x), static_cast<float>(placed.y - middle.y), static_cast<float>(placed.z - middle.z)};
        if (std::abs(dot(place, right)) > SHADOW_REACH + placed.radius || std::abs(dot(place, up)) > SHADOW_REACH + placed.radius ||
            std::abs(dot(place, ahead)) > SHADOW_DEPTH + placed.radius) {
            continue;
        }
        const auto from_eye = static_cast<float>(std::hypot(placed.x - eye.x, placed.y - eye.y, placed.z - eye.z));
        const ModelLevel& level = levelAt(*placed.model, placed.level, from_eye, detail_distance);
        if (level.kind_start[DRAW_SEE_THROUGH] > 0) {
            addSeen(i, level);
        }
    }
}

// The same for a lamp's part of the map. What is around the lamp itself doesn't count: the bike, the car or the post it is on.
void SceneDrawer::collectLampCasters(const PlacedScene& scene, const GpuView& lamp, const Vec3d& place, const Vec3d& eye, float detail_distance) {
    const float side = std::sqrt(lamp.zoom_x * lamp.zoom_x + 1);
    const auto [right, up, ahead] = axesOf(lamp);
    for (std::uint32_t i = scene.first_instance; i < scene.first_instance + scene.instance_count; i++) {
        const Placed& placed = m_placed[i];
        if (placed.model == nullptr || placed.decal_layer > 0 || placed.is_see_through) {
            continue;
        }
        const Vec3f middle = {static_cast<float>(placed.x - place.x), static_cast<float>(placed.y - place.y), static_cast<float>(placed.z - place.z)};
        const float radius = placed.radius, distance_sq = dot(middle, middle);
        if (distance_sq <= radius * radius || distance_sq >= (lamp.far_limit + radius) * (lamp.far_limit + radius)) {
            continue;
        }
        const float distance = dot(middle, ahead);
        if (distance + radius < lamp.near_limit || std::abs(dot(middle, right)) * lamp.zoom_x - distance > radius * side ||
            std::abs(dot(middle, up)) * lamp.zoom_y - distance > radius * side) {
            continue;
        }
        const auto from_eye = static_cast<float>(std::hypot(placed.x - eye.x, placed.y - eye.y, placed.z - eye.z));
        const ModelLevel& level = levelAt(*placed.model, placed.level, from_eye, detail_distance);
        if (level.kind_start[DRAW_SEE_THROUGH] > 0) {
            addSeen(i, level);
        }
    }
}

void SceneDrawer::collectSprites(const PlacedScene& scene, const Scene& source, const GpuView& view, const Vec3d& eye) {
    const auto [right, up, ahead] = axesOf(view);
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
        const bool is_grid = sprite.catches_light && sprite.stands_along && view.light_count > 0;
        m_sorted.push_back({scene.first_sprite + i, nullptr, 0, is_grid ? FOG_GRID_CORNERS : 4});
    }
}

void SceneDrawer::collectTriangles(const PlacedScene& scene, const Scene& source, const GpuView& view, const Vec3d& eye) {
    const float side_x = std::sqrt(view.zoom_x * view.zoom_x + 1);
    const float side_y = std::sqrt(view.zoom_y * view.zoom_y + 1);
    const auto [right, up, ahead] = axesOf(view);
    for (std::uint32_t i = 0; i < scene.triangle_count; i++) {
        std::array<Vec3f, 3> corners;
        Vec3f middle;
        for (std::size_t c = 0; c < corners.size(); c++) {
            const Vec3d& place = source.triangles[i].corners[c].position;
            corners[c] = {static_cast<float>(place.x - eye.x), static_cast<float>(place.y - eye.y), static_cast<float>(place.z - eye.z)};
            middle = {middle.x + corners[c].x / 3, middle.y + corners[c].y / 3, middle.z + corners[c].z / 3};
        }
        float radius = 0;
        for (const Vec3f& corner : corners) {
            radius = std::max(radius, std::hypot(corner.x - middle.x, corner.y - middle.y, corner.z - middle.z));
        }
        const float distance = dot(middle, ahead);
        if (distance + radius < view.near_limit || distance - radius > view.far_limit ||
            std::abs(dot(middle, right)) * view.zoom_x - distance > radius * side_x || std::abs(dot(middle, up)) * view.zoom_y - distance > radius * side_y) {
            continue;
        }
        m_see_through_keys.push_back(std::uint64_t(farthestFirst(distance)) << 32 | m_sorted.size());
        m_sorted.push_back({scene.first_corner + 3 * i, nullptr, 0, 3});
    }
}

void SceneDrawer::addSorted(std::vector<std::uint64_t>& keys, PipelineKind model_kind, std::vector<Run>& runs, ViewDraws& draws) {
    sortKeys(keys, m_sort_space);
    std::uint32_t last_corners = 0;  // of the sprite before; 0: it was a model
    for (const std::uint64_t key : keys) {
        const Sorted& sorted = m_sorted[static_cast<std::uint32_t>(key)];
        const bool is_sprite = sorted.level == nullptr;
        const auto place = static_cast<std::uint32_t>(m_drawn.size());
        m_drawn.push_back(sorted.item);
        draws.instances++;
        if (is_sprite && last_corners == sorted.index_count) {
            m_commands.back().instanceCount++;  // sprites of a kind next to each other are one draw
            draws.triangles += sorted.index_count - 2;
            continue;
        }
        const PipelineKind kind = is_sprite ? PipelineKind::SPRITE : model_kind;
        if (runs.empty() || runs.back().kind != kind) {
            runs.push_back({kind, static_cast<std::uint32_t>(m_commands.size()), 0});
        }
        runs.back().count++;
        if (is_sprite) {
            // Read as a VkDrawIndirectCommand: so many corners, 1 instance, from corner 0, from this instance.
            m_commands.push_back({sorted.index_count, 1, 0, static_cast<std::int32_t>(place), 0});
            draws.triangles += sorted.index_count - 2;
        } else {
            m_commands.push_back({sorted.index_count, 1, sorted.level->first_index + sorted.first_index,
                                  static_cast<std::int32_t>(sorted.level->first_vertex), place});
            draws.triangles += sorted.index_count / 3;
        }
        last_corners = is_sprite ? sorted.index_count : 0;
    }
}

GpuView SceneDrawer::startView() {
    m_seen.clear();
    m_levels_in_view.clear();
    m_level_counts.assign(m_models.levels().size(), 0);
    m_sorted.clear();
    m_decal_keys.clear();
    m_see_through_keys.clear();
    m_commands.clear();
    m_drawn.clear();

    GpuView out = {};
    out.vertices = m_models.vertices().address;
    out.parts = m_models.parts().address;
    out.rest_bones = m_models.restBones().address;
    out.frame_bones = m_bones_address;
    out.instances = m_instances_address;
    out.sprites = m_sprites_address;
    out.textures = m_textures.list();
    out.texture_sets = m_textures.sets();
    return out;
}

void SceneDrawer::setLight(GpuView& out, const Scene& scene, const RenderSettings& settings) const {
    if (!settings.has_sunlight && !settings.has_shadows && !scene.weather.is_on) {
        return;
    }
    const Sunlight& light = scene.sunlight;
    out.light_use = LIGHT_SHADES;
    const Vec3f to_light = normalized(light.to_light, {0, 0, 1});
    out.to_light_x = to_light.x, out.to_light_y = to_light.y, out.to_light_z = to_light.z;
    out.sky_light = packColor(light.sky);
    out.fog_color = packColor(multiply(scene.fog.color, light.sky));
    out.horizon = packColor(multiply(scene.background.horizon, light.sky));
    out.above = packColor(multiply(scene.background.above, light.sky));
    float on_ground = 1;
    if (settings.has_sunlight) {
        out.light_use |= LIGHT_BY_NORMALS;
        out.disc_color = packColor(light.disc);
        out.stars = light.stars;
        on_ground = std::max(to_light.z, LOWEST_LIGHT);
    }
    out.around_red = light.around.red, out.around_green = light.around.green, out.around_blue = light.around.blue;
    out.direct_red = light.direct.red / on_ground, out.direct_green = light.direct.green / on_ground, out.direct_blue = light.direct.blue / on_ground;
}

void SceneDrawer::setSky(GpuView& out, const View& view, const PixelRect& rect) const {
    const Panorama& panorama = view.scene->background.panorama;
    const RenderTextureSet* const strips = m_textures.findSet(panorama.strips);
    if (strips == nullptr || strips->count == 0) {
        return;
    }
    const Vec3f ahead = axesOf(out).ahead;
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
    float left = (panorama.first_heading - sky.heading) / 360 * ring + columns * (sky.left - 0.5f);
    if (panorama.is_still) {
        // As often around the world as makes the clouds about as large as in the original.
        constexpr float COLUMNS_AROUND = 360 / Camera{}.view_angle * N64_ROWS;
        const float all = std::max(std::round(COLUMNS_AROUND / ring), 1.0f) * ring;
        left = panorama.first_heading / 360 * all;
        out.sky_columns = all / (360 * TO_RADIANS);
    }
    // Never below 0, as the shader counts the strips from there.
    out.sky_left = left - std::floor(left / ring) * ring;

    constexpr float DRIFT = 71;  // pixels, for as far as the wind moves the original's kind of clouds by 1
    const SceneWeather& weather = view.scene->weather;
    const float clouds = weather.is_on ? weather.clouds : 0;
    out.sky_is_still = panorama.is_still ? 1 : 0;
    const float way = panorama.is_still ? 0 : std::hypot(weather.clouds_moved.x, weather.clouds_moved.y) * DRIFT;
    for (const CloudLayer& layer : panorama.clouds) {
        const RenderTextureSet* const pictures = m_textures.findSet(layer.strips);
        const bool is_there = clouds > layer.from || layer.until <= layer.from;
        if (pictures == nullptr || pictures->count != strips->count || !is_there || out.cloud_layer_count == MOST_CLOUD_LAYERS) {
            continue;
        }
        const std::uint32_t number = out.cloud_layer_count++;
        out.cloud_sets[number] = pictures->first;
        out.cloud_amounts[number] = layer.until > layer.from ? std::min((clouds - layer.from) / (layer.until - layer.from), 1.0f) : 1;
        out.cloud_ways[number] = std::fmod(way * layer.drift, ring);
    }
}

void SceneDrawer::setWeather(GpuView& out, const View& view) const {
    const SceneWeather& weather = view.scene->weather;
    if (!weather.is_on) {
        return;
    }
    constexpr float MOST_DROPS = 7000, MOST_FLAKES = 9000;
    // One box further it looks the same again; large numbers would be less exact.
    const auto within = [](float metres) { return metres - std::floor(metres / FALLING_BOX) * FALLING_BOX; };
    const auto countOf = [&view](float part, float most) { return view.is_sheltered ? 0u : static_cast<std::uint32_t>(std::clamp(part, 0.0f, 1.0f) * most); };
    out.has_weather = 1;
    out.rain_count = countOf(weather.rain, MOST_DROPS);
    out.snow_count = countOf(weather.snow, MOST_FLAKES);
    const Sunlight& light = view.scene->sunlight;
    out.falling_color = packColor({light.around.red + light.direct.red, light.around.green + light.direct.green, light.around.blue + light.direct.blue, 1});
    out.rain_moved_x = within(weather.rain_moved.x), out.rain_moved_y = within(weather.rain_moved.y), out.rain_moved_z = within(weather.rain_moved.z);
    out.snow_moved_x = within(weather.snow_moved.x), out.snow_moved_y = within(weather.snow_moved.y), out.snow_moved_z = within(weather.snow_moved.z);
    out.rain_way_x = weather.rain_speed.x - view.speed.x, out.rain_way_y = weather.rain_speed.y - view.speed.y, out.rain_way_z = weather.rain_speed.z - view.speed.z;
    out.clouds = weather.clouds;
    out.clouds_moved_x = weather.clouds_moved.x, out.clouds_moved_y = weather.clouds_moved.y;
    out.cloud_color = packColor(multiply(weather.cloud_color, light.sky));
    out.haze = view.scene->fog.thickness;
    out.wet = weather.wet;
    out.heat = weather.heat;
    out.white = weather.white;
    out.bolt = weather.bolt;
    out.bolt_heading = weather.bolt_heading;
    out.bolt_shape = weather.bolt_shape;
}

void SceneDrawer::setLamps(GpuView& out, const View& view, const PixelRect& rect, FrameMemory& memory) {
    const auto [right, up, ahead] = axesOf(out);
    const float side_x = std::sqrt(1 + out.zoom_x * out.zoom_x), side_y = std::sqrt(1 + out.zoom_y * out.zoom_y);
    std::vector<std::pair<float, const Light*>> near;
    for (const Scene* const shown : {view.scene, view.only_here}) {
        if (shown == nullptr) {
            continue;
        }
        for (const Light& light : shown->lights) {
            const Vec3f from_eye = {static_cast<float>(light.position.x - view.camera.eye.x), static_cast<float>(light.position.y - view.camera.eye.y),
                                    static_cast<float>(light.position.z - view.camera.eye.z)};
            const float before = dot(from_eye, ahead);
            // A ball around all that it lights. Only lamps whose ball is in the picture take one of the places.
            const float pool = light.pool.strength > 0 ? std::hypot(light.pool.ahead + light.pool.half_length, light.pool.half_width, light.pool.height) * POOL_DEEPEST : 0;
            const float around = std::max(light.reach, pool);
            const bool is_seen = before > -around && before < out.far_limit + around && std::abs(dot(from_eye, right)) * out.zoom_x - before < around * side_x &&
                                 std::abs(dot(from_eye, up)) * out.zoom_y - before < around * side_y;
            if ((light.brightness > 0 || light.glow > 0) && is_seen) {
                near.emplace_back(dot(from_eye, from_eye), &light);
            }
        }
    }
    std::ranges::stable_sort(near, {}, &std::pair<float, const Light*>::first);
    near.resize(std::min(near.size(), MOST_LIGHTS));
    m_lamps.clear();
    for (std::size_t i = 0; i < near.size(); i++) {
        const Light& light = *near[i].second;
        const Vec3f to = normalized(light.direction, {1, 0, 0});
        GpuLight lamp = {};
        setPlace(lamp, light.position);
        lamp.color = packColor(light.color);
        lamp.reach = light.reach;
        lamp.to_x = to.x, lamp.to_y = to.y, lamp.to_z = to.z;
        lamp.edge = std::cos(light.angle * TO_RADIANS);
        lamp.brightness = light.brightness;
        lamp.beam_length = light.beam_length;
        lamp.beam = light.beam_length > 0 ? light.beam : 0;
        lamp.glow = light.glow;
        lamp.glow_around = light.glow_around;
        const Vec3f along = normalized(light.pool_along, {1, 0, 0});
        // The floor goes up and down with the lamp, but doesn't lean to a side as a bike does in a turn.
        const Vec3f up = normalized(cross(cross(along, {0, 0, 1}), along), {0, 0, 1});
        lamp.pool_ahead = light.pool.ahead;
        lamp.pool_along_x = along.x, lamp.pool_along_y = along.y, lamp.pool_along_z = along.z;
        lamp.pool_up_x = up.x, lamp.pool_up_y = up.y, lamp.pool_up_z = up.z;
        lamp.pool_half_width = std::max(light.pool.half_width, 0.01f), lamp.pool_half_length = std::max(light.pool.half_length, 0.01f);
        lamp.pool = light.pool.strength;
        lamp.pool_height = std::max(light.pool.height, 0.1f);
        if (const auto shadow = m_lamp_shadows.find(&light); shadow != m_lamp_shadows.end()) {
            lamp.shadow_view_low = static_cast<std::uint32_t>(shadow->second.view);
            lamp.shadow_view_high = static_cast<std::uint32_t>(shadow->second.view >> 32);
            lamp.shadow_tile = shadow->second.tile;
            lamp.shadow = shadow->second.strength;
        }
        m_lamps.push_back(lamp);
    }
    out.light_count = static_cast<std::uint32_t>(m_lamps.size());
    if (m_lamps.empty()) {
        return;
    }
    const auto lights = memory.allocate<GpuLight>(m_lamps.size());
    std::ranges::copy(m_lamps, lights.data);
    out.lights = lights.address;
    // Not worked out in the frame's memory itself: that is very slow to read.
    fillLampTiles(out, m_lamps, m_lamp_tiles);
    const auto tiles = memory.allocate<LampTile>(m_lamp_tiles.size());
    std::ranges::copy(m_lamp_tiles, tiles.data);
    out.lamp_tiles = tiles.address;
    out.tiles_left = static_cast<float>(rect.left), out.tiles_top = static_cast<float>(rect.top);
    out.tiles_x = static_cast<float>(LAMP_TILES_ACROSS) / static_cast<float>(rect.width());
    out.tiles_y = static_cast<float>(LAMP_TILES_DOWN) / static_cast<float>(rect.height());
}

std::uint32_t SceneDrawer::setHalos(GpuView& out, const View& view, FrameMemory& memory) {
    constexpr float BEGINS = 20, IS_FULL = 50;       // metres from the camera
    constexpr float GOES_FROM = 0.6f;                // the part of the farthest distance from which on it gets weaker
    constexpr float RADIUS = 7.5f, LEAST_RADIUS = 4;  // in the N64's pixels, where it is full and very far away
    constexpr float SHRINKS = 0.35f;                 // much less than the lamp does, which is 1
    constexpr float LEAST_NEARER = 0.4f, NEARER = 0.003f;  // metres, and of the distance: far away models are simpler
    const auto smooth = [](float from, float to, float at) {
        const float part = std::clamp((at - from) / (to - from), 0.0f, 1.0f);
        return part * part * (3 - 2 * part);
    };
    const auto [right, up, ahead] = axesOf(out);
    const float farthest = std::min(out.far_limit, HALOS_END);
    m_halos.clear();
    for (const Scene* const shown : {view.scene, view.only_here}) {
        if (shown == nullptr) {
            continue;
        }
        for (const Light& light : shown->lights) {
            if (light.halo <= 0 || light.halo_strength <= 0) {
                continue;
            }
            const Vec3f from_eye = {static_cast<float>(light.position.x - view.camera.eye.x), static_cast<float>(light.position.y - view.camera.eye.y),
                                    static_cast<float>(light.position.z - view.camera.eye.z)};
            const float distance = dot(from_eye, ahead);
            if (distance <= (light.halo_always ? out.near_limit : BEGINS) || distance >= farthest) {
                continue;
            }
            const float radius = light.halo * std::max(RADIUS * std::pow(std::max(distance / IS_FULL, 1.0f), -SHRINKS), LEAST_RADIUS);
            if (std::abs(dot(from_eye, right)) * out.zoom_x / distance > 1 + radius * out.row_x || std::abs(dot(from_eye, up)) * out.zoom_y / distance > 1 + radius * out.row_y) {
                continue;
            }
            const float fog = std::clamp(out.fog_full - out.fog_near / distance, 0.0f, 1.0f);
            float strength = light.halo_strength * (1 - fog * fog) * (1 - smooth(GOES_FROM, 1, distance / farthest));  // light comes through more fog than the things do
            if (!light.halo_always) {
                // Not before the lamp's own glow has become small.
                const float glow = light.glow * out.zoom_y / distance / (radius * out.row_y);
                strength *= smooth(BEGINS, IS_FULL, distance) * (1 - smooth(0.3f, 1, glow));
            }
            if (!light.halo_around) {
                const Vec3f to = normalized(light.direction, {1, 0, 0});
                strength *= smooth(-0.1f, 0.6f, -dot(to, from_eye) / std::sqrt(dot(from_eye, from_eye)));
            }
            if (strength < 1 / 255.0f) {
                continue;
            }
            GpuHalo halo = {};
            setPlace(halo, light.position);
            halo.color = packColor(light.color);
            halo.strength = strength;
            halo.radius = radius;
            halo.nearer = std::min(std::clamp(light.glow, LEAST_NEARER, 1.0f) + distance * NEARER, distance / 2);
            m_halos.emplace_back(distance, halo);
        }
    }
    if (m_halos.size() > MOST_HALOS) {
        std::ranges::nth_element(m_halos, m_halos.begin() + MOST_HALOS, {}, &std::pair<float, GpuHalo>::first);
        m_halos.resize(MOST_HALOS);
    }
    if (m_halos.empty()) {
        return 0;
    }
    const auto halos = memory.allocate<GpuHalo>(m_halos.size());
    std::ranges::transform(m_halos, halos.data, &std::pair<float, GpuHalo>::second);
    out.halos = halos.address;
    return static_cast<std::uint32_t>(m_halos.size());
}

SceneDrawer::ViewDraws SceneDrawer::prepareShadows(const View& view, const RenderSettings& settings, FrameMemory& memory) {
    GpuView out = startView();
    const Vec3f to_light = normalized(view.scene->sunlight.to_light, {0, 0, 1});
    const Vec3f ahead = {-to_light.x, -to_light.y, -to_light.z};
    const Vec3f right = normalized(cross(ahead, {0, 0, 1}), {1, 0, 0});
    const Vec3f up = cross(right, ahead);

    // The map moves along with the camera by whole blocks only, so the shadows stand still on the ground.
    const Vec3d& eye = view.camera.eye;
    const Vec3f looks = normalized({view.camera.forward.x, view.camera.forward.y, 0}, {0, 0, 0});
    const Vec3d wanted = {eye.x + static_cast<double>(looks.x * SHADOW_AHEAD), eye.y + static_cast<double>(looks.y * SHADOW_AHEAD), eye.z};
    const auto toBlock = [&wanted](const Vec3f& along) {
        const double at = wanted.x * static_cast<double>(along.x) + wanted.y * static_cast<double>(along.y) + wanted.z * static_cast<double>(along.z);
        return std::floor(at / static_cast<double>(SHADOW_BLOCK)) * static_cast<double>(SHADOW_BLOCK) - at;
    };
    const double move_right = toBlock(right);
    const double move_up = toBlock(up);
    const Vec3d middle = {wanted.x + static_cast<double>(right.x) * move_right + static_cast<double>(up.x) * move_up,
                          wanted.y + static_cast<double>(right.y) * move_right + static_cast<double>(up.y) * move_up,
                          wanted.z + static_cast<double>(right.z) * move_right + static_cast<double>(up.z) * move_up};
    setEye(out, middle);
    setAxes(out, {right, up, ahead});
    out.zoom_x = out.zoom_y = 1 / SHADOW_REACH;
    out.depth_near = 0.5f / SHADOW_DEPTH;

    for (const Scene* const shown : {view.scene, view.only_here}) {
        if (shown != nullptr) {
            collectCasters(m_scenes.at(shown), out, middle, eye, std::max(settings.detail_distance, 0.0f));
        }
    }
    return arrange(out, PipelineKind::SHADOW_SOLID, PipelineKind::SHADOW_CUT_OUT, memory);
}

std::vector<SceneDrawer::ViewDraws> SceneDrawer::prepareLampShadows(const View& view, const RenderSettings& settings, FrameMemory& memory) {
    constexpr float FADES = 70, ENDS = 100;              // metres from the camera
    constexpr float NEAR = 0.2f;                         // metres from the lamp
    constexpr float USUAL_ANGLE = 45, WIDEST_ANGLE = 75, MARGIN = 0.5f;  // degrees from the middle: a puddle may begin right below its lamp, far beside the cone
    m_lamp_shadows.clear();
    const Vec3d& eye = view.camera.eye;
    const Vec3f looks = normalized(view.camera.forward, {0, 1, 0});
    struct Wanted {
        float order;  // the lowest lights the most of what is seen
        float distance;
        const Light* light;
    };
    std::vector<Wanted> wanted;
    for (const Scene* const shown : {view.scene, view.only_here}) {
        if (shown == nullptr) {
            continue;
        }
        for (const Light& light : shown->lights) {
            const Vec3f from_eye = {static_cast<float>(light.position.x - eye.x), static_cast<float>(light.position.y - eye.y), static_cast<float>(light.position.z - eye.z)};
            const float distance = std::sqrt(dot(from_eye, from_eye));
            if ((light.brightness > 0 || light.pool.strength > 0) && light.reach > NEAR && distance < ENDS && dot(from_eye, looks) > -light.reach) {
                wanted.push_back({distance / light.reach, distance, &light});
            }
        }
    }
    std::ranges::stable_sort(wanted, {}, &Wanted::order);

    std::vector<ViewDraws> maps;
    struct Owner {
        const Light* light;
        float angle, far_limit;
    };
    std::vector<Owner> owners;
    for (const auto& [order, distance, light] : wanted) {
        const float strength = std::clamp((ENDS - distance) / (ENDS - FADES), 0.0f, 1.0f);
        const float angle = std::clamp(std::max(light->angle, std::min(poolAngle(*light), USUAL_ANGLE)), 1.0f, WIDEST_ANGLE) + MARGIN;
        const float far_limit = std::max(light->reach, POOL_DEEPEST * std::hypot(light->pool.height, light->pool.ahead));
        // Several lamps in one place, to shine brighter, see the same.
        const auto sees_enough = [&](const Owner& other) {
            const Vec3d &a = light->position, &b = other.light->position;
            const Vec3f &to = light->direction, &other_to = other.light->direction;
            return a.x == b.x && a.y == b.y && a.z == b.z && to.x == other_to.x && to.y == other_to.y && to.z == other_to.z && angle <= other.angle && far_limit <= other.far_limit * 1.01f;
        };
        if (const auto same = std::ranges::find_if(owners, sees_enough); same != owners.end()) {
            const auto tile = static_cast<std::uint32_t>(same - owners.begin());
            m_lamp_shadows[light] = {maps[tile].view, tile, strength};
            continue;
        }
        if (maps.size() == std::size_t{LAMP_MAPS_ACROSS} * LAMP_MAPS_ACROSS) {
            continue;
        }
        GpuView out = startView();
        const Vec3f ahead = normalized(light->direction, {1, 0, 0});
        const Vec3f right = normalized(cross(ahead, std::abs(ahead.z) < 0.99f ? Vec3f{0, 0, 1} : Vec3f{0, 1, 0}), {1, 0, 0});
        setEye(out, light->position);
        setAxes(out, {right, cross(right, ahead), ahead});
        out.zoom_x = out.zoom_y = 1 / std::tan(angle * TO_RADIANS);
        out.near_limit = NEAR;
        out.far_limit = far_limit;
        for (const Scene* const shown : {view.scene, view.only_here}) {
            if (shown != nullptr) {
                collectLampCasters(m_scenes.at(shown), out, light->position, eye, std::max(settings.detail_distance, 0.0f));
            }
        }
        if (m_seen.empty()) {
            continue;  // nothing stands in its light
        }
        maps.push_back(arrange(out, PipelineKind::SHADOW_SOLID, PipelineKind::SHADOW_CUT_OUT, memory));
        owners.push_back({light, angle, far_limit});
        m_lamp_shadows[light] = {maps.back().view, static_cast<std::uint32_t>(maps.size() - 1), strength};
    }
    return maps;
}

SceneDrawer::ViewDraws SceneDrawer::prepareView(const View& view, const PixelRect& rect, const PixelRect& picture,
                                                const RenderSettings& settings, FrameMemory& memory, std::uint32_t depth_picture, const ViewDraws* shadows,
                                                std::uint32_t shadow_map, std::uint32_t lamp_map) {
    const Camera& camera = view.camera;
    const Scene& scene = *view.scene;
    CHECK(camera.near_limit > 0 && camera.view_angle > 0 && camera.view_angle < 180, "a camera that can't see", camera.near_limit,
          camera.view_angle);

    GpuView out = startView();
    const Vec3d& eye = camera.eye;
    setEye(out, eye);
    const Vec3f ahead = normalized(camera.forward, {0, 1, 0});
    // Looking straight up or down, "up" doesn't say which way is right.
    const Vec3f right = normalized(cross(ahead, camera.up), std::abs(ahead.z) > 0.5f ? Vec3f{1, 0, 0} : normalized(cross(ahead, {0, 0, 1}), {1, 0, 0}));
    const Vec3f up = cross(right, ahead);
    setAxes(out, {right, up, ahead});

    out.zoom_y = 1 / std::tan(camera.view_angle * TO_RADIANS / 2);
    out.zoom_x = out.zoom_y * static_cast<float>(rect.height()) / (static_cast<float>(rect.width()) * camera.stretch);
    out.row_y = 2 * static_cast<float>(picture.height()) / (N64_ROWS * static_cast<float>(rect.height()));
    out.row_x = 2 * static_cast<float>(picture.height()) / (N64_ROWS * static_cast<float>(rect.width()));

    setDepthAndFog(out, camera, scene.fog, settings.draw_distance);
    out.fog_color = packColor(scene.fog.color);
    out.tint = packColor(scene.tint);
    out.horizon = packColor(scene.background.horizon);
    out.above = packColor(scene.background.above);
    setLight(out, scene, settings);
    setWeather(out, view);
    setLamps(out, view, rect, memory);
    out.lamp_map = lamp_map;
    out.picture_left = static_cast<float>(rect.left), out.picture_top = static_cast<float>(rect.top);
    out.picture_width = static_cast<float>(rect.width()), out.picture_height = static_cast<float>(rect.height());
    out.depth_picture = depth_picture;
    const std::uint32_t halos = settings.has_halos ? setHalos(out, view, memory) : 0;
    if (scene.windows != nullptr && !scene.windows->empty() && scene.window_light > 0) {
        const auto windows = memory.allocate<std::uint32_t>(scene.windows->size());
        std::ranges::copy(*scene.windows, windows.data);
        out.windows = windows.address;
        out.window_count = scene.windows->front();
        out.window_light = scene.window_light;
    }
    if (shadows != nullptr) {
        out.shadow_view = shadows->view;
        out.shadow_map = shadow_map;
    }
    setSky(out, view, rect);
    out.time_ms = static_cast<std::uint32_t>(static_cast<std::uint64_t>(std::max(scene.seconds, 0.0) * 1000)) & ~DARK_BLINKERS;
    out.texture_filter = static_cast<std::uint32_t>(settings.texture_filter);
    out.smooth_distance = settings.smooth_distance;

    for (const Scene* const shown : {view.scene, view.only_here}) {
        if (shown != nullptr) {
            const PlacedScene& placed = m_scenes.at(shown);
            collectInstances(placed, out, eye, std::max(settings.detail_distance, 0.0f));
            collectSprites(placed, *shown, out, eye);
            collectTriangles(placed, *shown, out, eye);
        }
    }
    ViewDraws draws = arrange(out, PipelineKind::SOLID, PipelineKind::CUT_OUT, memory);
    draws.falling = out.rain_count + out.snow_count;
    draws.lights = out.light_count;
    draws.halos = halos;
    draws.is_hot = out.heat > 0;
    draws.windows_glow = settings.has_halos && out.window_count > 0;
    return draws;
}

SceneDrawer::ViewDraws SceneDrawer::arrange(GpuView& out, PipelineKind solid, PipelineKind cut_out, FrameMemory& memory) {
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
            (is_solid ? draws.solid : draws.cut_out).push_back({is_solid ? solid : cut_out, first_command, count});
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
