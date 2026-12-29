#include "game/things/object_shape.hpp"

#include <cmath>

#include "game/core/numbers.hpp"
#include "game/physics/static_things.hpp"

bool canBeHit(const MovingObject& object, const ObjectKind& kind) {
    return (object.is_solid || object.is_loose) && !kind.is_pickup && kind.width_cm > 0 && kind.height_cm > 0;
}

Wall boxOf(const ObjectKind& kind, const MovingObject& object, const Vec3f& pos) {
    const Vec3f ahead = RR_quatRotate(object.turn, {1, 0, 0});
    return boxOf(kind, pos, RR_quatFromDir2(ahead.x, ahead.y), {object.scale, object.scale, object.scale});
}

Post postOf(const ObjectKind& kind, const MovingObject& object, const Vec3f& pos) {
    Post post = postOf(kind, PlacedObject{object.kind, pos, {}});
    post.radius *= object.scale;
    post.height *= object.scale;
    return post;
}

float reachOf(const ObjectKind& kind, const MovingObject& object) {
    const float width = static_cast<float>(kind.width_cm) * 0.005f;
    const float depth = static_cast<float>(kind.depth_cm) * 0.005f;
    return std::sqrt(width * width + depth * depth) * object.scale;
}

float massOf(const ObjectKind& kind, const MovingObject& object) {
    constexpr float DENSITY = 100;  // kilograms in a cubic metre of its box, which is mostly air
    constexpr float LIGHTEST = 5, HEAVIEST = 20000;
    const float size = static_cast<float>(kind.width_cm) * 0.01f * static_cast<float>(kind.depth_cm) * 0.01f * static_cast<float>(kind.height_cm) * 0.01f;
    return RR_clampF(size * object.scale * object.scale * object.scale * DENSITY, LIGHTEST, HEAVIEST);
}
