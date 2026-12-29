// What a script draws into the world, see world.addDrawing in docs/modding.md: plain data as in draw_list.hpp, but at places in metres.
// The race's picture sorts it by the distance, so the order doesn't matter.
#pragma once

#include <functional>
#include <optional>
#include <vector>

#include "core/text_id.hpp"
#include "game/core/quat.hpp"
#include "game/core/vec.hpp"
#include "game/object_id.hpp"
#include "game/person_id.hpp"
#include "game/rider_id.hpp"
#include "game/vehicle_id.hpp"
#include "mods/draw_list.hpp"

// How something is seen that has no light and fog of its own.
struct WorldLook {
    DrawColor color;
    bool ignores_light = false;
    bool in_fog = true;
};

struct WorldSprite {  // faces the camera
    TextId picture;
    Vec3f place;  // of its middle
    float width = 1, height = 1;
    float turn = 0;  // radians, clockwise
    WorldLook look;
};
struct WorldModel3d {
    TextId model;
    Vec3f place;
    Quat rotation;
    float scale = 1;
    DrawColor color;
    bool ignores_light = false;
};
struct WorldLine {
    Vec3f from, to;
    float width = 0;
    WorldLook look;
};
struct WorldCorner {
    Vec3f place;
    float u = 0, v = 0;
    DrawColor color;
};
struct WorldTriangles {
    std::optional<TextId> picture;
    std::vector<WorldCorner> corners;  // three for each
    bool ignores_light = false, in_fog = true;
};

struct WorldDrawList {
    std::vector<WorldSprite> sprites;
    std::vector<WorldModel3d> models;
    std::vector<WorldLine> lines;
    std::vector<WorldTriangles> triangles;
};

// Where a camera is, and a point that it looks at.
struct WorldEye {
    Vec3f eye, target;
};

// Where somebody is in the picture, which lies between two steps of the race. Nothing: they aren't in it.
struct PicturePlaces {
    std::function<std::optional<Vec3f>(RiderId)> rider;
    std::function<std::optional<Vec3f>(PersonId)> person;
    std::function<std::optional<Vec3f>(VehicleId)> vehicle;
    std::function<std::optional<Vec3f>(ObjectId)> object;
};

// One picture that flies on by itself, from particles.add. See EffectKind in race_view/effects.hpp.
struct NewParticle {
    TextId picture;  // empty: the game's puff of smoke
    Vec3f place, velocity;
    float life = 1;
    float size = 0.5f, end_size = 0.5f;
    DrawColor color, end_color;
    float gravity = 0, drag = 0;
    float turn = 0, spin = 0;  // radians, clockwise, and that each second
    std::optional<float> bounce;
    bool ignores_light = false;
};
