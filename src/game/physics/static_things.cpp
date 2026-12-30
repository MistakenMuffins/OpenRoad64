#include "game/physics/static_things.hpp"

#include "game/core/numbers.hpp"

namespace {

// Sizes of objects are in centimetres.
constexpr float HALF_IN_METRES = 0.005f;
constexpr float IN_METRES = 0.01f;
constexpr float SQUARE_TO_CIRCLE = 1.41f;  // the radius around a square, from half its side
constexpr float YOUNG_TREE_HEIGHT = 2;
constexpr float YOUNG_TREE_HARDNESS = 0.33f;

}  // namespace

int staticSquareAt(const WorldMap& map, float place) {
    const int half = map.width * map.cell_size >> 1;
    const float from_corner = place * GROUND_UNITS_PER_METRE + static_cast<float>(half);
    if (!(from_corner >= 0 && from_corner < static_cast<float>(map.width * map.cell_size))) {
        return NO_STATIC_SQUARE;
    }
    const int cell = wholePart(from_corner / static_cast<float>(map.cell_size));
    const int square = wholePart(from_corner - static_cast<float>(cell * map.cell_size)) * WorldCell::SQUARES / map.cell_size;
    return cell * WorldCell::SQUARES + square;
}

int nearestStaticSquare(const WorldMap& map, float place) {
    constexpr float INSIDE = 0.1f;  // metres
    const float edge = static_cast<float>(map.width * map.cell_size) * 0.5f / GROUND_UNITS_PER_METRE - INSIDE;
    return staticSquareAt(map, RR_clampF(place, -edge, edge));
}

Vec3f hitFootOf(const ObjectKind& kind, const Vec3f& position, const Quat& rotation, const Vec3f& scale) {
    const Vec3f& foot = kind.box_foot;
    if (foot.x == 0 && foot.y == 0 && foot.z == 0) {  // all of the original's
        return position;
    }
    return RR_vec3Add(position, RR_quatRotate(rotation, {foot.x * scale.x, foot.y * scale.y, foot.z * scale.z}));
}

Wall boxOf(const ObjectKind& kind, const Vec3f& position, const Quat& rotation, const Vec3f& scale) {
    const Vec3f foot = hitFootOf(kind, position, rotation, scale);
    const float half_width = static_cast<float>(kind.width_cm) * HALF_IN_METRES * scale.x;
    const float half_depth = static_cast<float>(kind.depth_cm) * HALF_IN_METRES * scale.y;
    Wall box;
    box.kind = WallKind::BOX;
    box.a = RR_vec3Add(RR_quatRotate(rotation, {-half_width, -half_depth, 0}), foot);
    box.b = RR_vec3Add(RR_quatRotate(rotation, {half_width, -half_depth, 0}), foot);
    box.height = static_cast<float>(kind.height_cm) * IN_METRES * scale.z;
    box.thickness = static_cast<float>(kind.depth_cm) * IN_METRES * scale.y;
    return box;
}

Post postOf(const ObjectKind& kind, const SceneryItem& item) {
    const bool is_young_tree = kind.group == ObjectGroup::TREES && item.height < YOUNG_TREE_HEIGHT;
    return {.place = hitFootOf(kind, item.position, item.rotation, item.scale),
            .radius = static_cast<float>(kind.width_cm) * SQUARE_TO_CIRCLE * HALF_IN_METRES * item.scale.x,
            .height = item.height,
            .hardness = is_young_tree ? YOUNG_TREE_HARDNESS : 1.0f};
}

Post postOf(const ObjectKind& kind, const PlacedObject& object) {
    return {.place = hitFootOf(kind, object.position, object.rotation),
            .radius = static_cast<float>(kind.width_cm) * HALF_IN_METRES,
            .height = static_cast<float>(kind.height_cm) * IN_METRES,
            .hardness = 1};
}
