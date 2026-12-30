#include "game/things/object_shape.hpp"

#include <cmath>

#include "game/core/numbers.hpp"
#include "game/physics/static_things.hpp"

namespace {

// It stays upright, whatever the thing does.
Quat headingOf(const MovingObject& object) {
    const Vec3f ahead = RR_quatRotate(object.turn, {1, 0, 0});
    return RR_quatFromDir2(ahead.x, ahead.y);
}
// From the thing's own place to the middle of the floor of what is hit. A loose one tumbles about its own place, so that is its middle, seen from above.
Vec3f asideOf(const ObjectKind& kind, const MovingObject& object) {
    return object.is_loose ? Vec3f{0, 0, kind.floor() * object.scale} : hitFootOf(kind, {}, headingOf(object), {object.scale, object.scale, object.scale});
}

}  // namespace

ObjectKind shapeOf(const std::vector<ObjectKind>& kinds, const MovingObject& object) {
    ObjectKind kind = kinds[static_cast<std::size_t>(object.kind)];
    if (object.isInPieces()) {
        const auto centimetres = [](float metres) { return RR_clampI(static_cast<int>(std::lround(metres * 100)), 1, 100000); };
        kind.is_box = kind.only_moves = true;
        kind.is_pickup = false;
        kind.width_cm = centimetres(object.pieces_size.x);
        kind.depth_cm = centimetres(object.pieces_size.y);
        kind.height_cm = centimetres(object.pieces_size.z);
        kind.box_foot = {0, 0, -object.pieces_size.z / 2};
    }
    return kind;
}

bool canBeHit(const MovingObject& object, const ObjectKind& kind) {
    return (object.is_solid || object.is_loose) && !kind.is_pickup && kind.width_cm > 0 && kind.height_cm > 0;
}

Wall boxOf(const ObjectKind& kind, const MovingObject& object, const Vec3f& pos) {
    ObjectKind around = kind;
    around.box_foot = {};
    return boxOf(around, RR_vec3Add(pos, asideOf(kind, object)), headingOf(object), {object.scale, object.scale, object.scale});
}

Post postOf(const ObjectKind& kind, const MovingObject& object, const Vec3f& pos) {
    Post post = postOf(kind, PlacedObject{object.kind, pos, {}});
    post.place = RR_vec3Add(pos, asideOf(kind, object));
    post.radius *= object.scale;
    post.height *= object.scale;
    return post;
}

float reachOf(const ObjectKind& kind, const MovingObject& object) {
    const float width = static_cast<float>(kind.width_cm) * 0.005f;
    const float depth = static_cast<float>(kind.depth_cm) * 0.005f;
    return std::sqrt(width * width + depth * depth) * object.scale + RR_vec3Length(asideOf(kind, object));
}

float massOf(const ObjectKind& kind, const MovingObject& object) {
    constexpr float DENSITY = 100;  // kilograms in a cubic metre of its box, which is mostly air
    constexpr float LIGHTEST = 5, HEAVIEST = 20000;
    const float size = static_cast<float>(kind.width_cm) * 0.01f * static_cast<float>(kind.depth_cm) * 0.01f * static_cast<float>(kind.height_cm) * 0.01f;
    return RR_clampF(size * object.scale * object.scale * object.scale * DENSITY, LIGHTEST, HEAVIEST);
}
