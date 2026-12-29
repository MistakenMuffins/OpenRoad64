// What the scripts draw into the world (mods/world_draw_list.hpp), in the scene of a view.
#include <algorithm>
#include <cmath>

#include "race_view.hpp"

namespace {

Rgba colorOf(const DrawColor& color, const Rgba& light) { return {color.red * light.red, color.green * light.green, color.blue * light.blue, color.alpha}; }
Vec3d preciseOf(const Vec3f& place) { return {place.x, place.y, place.z}; }

// A flat strip that turns its broad side to the camera.
void addLine(Scene& scene, const WorldLine& line, const Vec3f& eye, const Rgba& color) {
    const Vec3f along = RR_vec3Sub(line.to, line.from);
    Vec3f side = RR_vec3Cross(along, RR_vec3Sub(eye, line.from));
    if (RR_vec3Length(side) < 1e-6f) {
        return;  // it has no length, or one looks along it
    }
    RR_vec3Normalize(side);
    side = RR_vec3Scale(side, line.width / 2);
    const auto corner = [&](const Vec3f& place, float to_side) { return Triangle::Corner{preciseOf(RR_vec3Add(place, RR_vec3Scale(side, to_side))), 0, 0, color}; };
    const std::array<Triangle::Corner, 4> corners = {corner(line.from, -1), corner(line.from, 1), corner(line.to, -1), corner(line.to, 1)};
    scene.triangles.push_back({{}, {corners[0], corners[1], corners[2]}, line.look.in_fog});
    scene.triangles.push_back({{}, {corners[2], corners[1], corners[3]}, line.look.in_fog});
}

}  // namespace

void RaceShow::addDrawing(RaceView& view, const WorldDrawList& list, const RaceLook& look, const std::function<TextureId(const TextId&)>& texture) const {
    Scene& scene = view.m_scene;
    const auto light = [&look](bool ignores_light) { return ignores_light ? Rgba() : look.daylight; };
    for (const WorldSprite& drawn : list.sprites) {
        Sprite& sprite = scene.sprites.emplace_back();
        sprite.texture = texture(drawn.picture);
        sprite.position = preciseOf(drawn.place);
        sprite.width = drawn.width;
        sprite.height = drawn.height;
        sprite.turn = -drawn.turn;
        sprite.color = colorOf(drawn.look.color, light(drawn.look.ignores_light));
        sprite.in_fog = drawn.look.in_fog;
    }
    for (const WorldModel3d& drawn : list.models) {
        const Models models = find(drawn.model);
        if (models.model == nullptr) {
            continue;
        }
        Instance& instance = scene.instances.emplace_back();
        instance.model = models.uploaded;
        instance.first_pose = addMovingPoses(scene, *models.model, look.parts, 0);
        instance.position = preciseOf(drawn.place);
        instance.rotation = drawn.rotation;
        instance.scale = {drawn.scale, drawn.scale, drawn.scale};
        instance.light = colorOf(drawn.color, {});
        instance.has_one_shade = true;
        instance.ignores_light = drawn.ignores_light;
    }
    markIgnoring(scene.instances);
    for (const WorldTriangles& drawn : list.triangles) {
        const TextureId picture = drawn.picture ? texture(*drawn.picture) : TextureId();
        for (std::size_t i = 0; i + 2 < drawn.corners.size(); i += 3) {
            Triangle& triangle = scene.triangles.emplace_back();
            triangle.texture = picture;
            triangle.in_fog = drawn.in_fog;
            for (std::size_t c = 0; c < 3; c++) {
                const WorldCorner& corner = drawn.corners[i + c];
                triangle.corners[c] = {preciseOf(corner.place), corner.u, corner.v, colorOf(corner.color, light(drawn.ignores_light))};
            }
        }
    }
    for (const WorldLine& line : list.lines) {
        addLine(scene, line, view.m_shown.eye, colorOf(line.look.color, light(line.look.ignores_light)));
    }
}
