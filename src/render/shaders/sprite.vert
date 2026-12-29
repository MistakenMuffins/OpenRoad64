#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
#include "camera.glsl"
#include "one_lamp.glsl"
#include "fog_lamps.glsl"

layout(location = 0) out vec2 out_uv;
layout(location = 1) flat out uint out_sprite;
layout(location = 2) out vec3 out_fog_light;  // of the lamps, in a cloud of fog
layout(location = 3) out float out_above;     // metres: how far a cloud is above the ground there
layout(location = 4) out vec4 out_color;      // only of a triangle

const float GROUND_BELOW = 0.425;  // of a cloud's height, from its middle: (1 - SUNK) / 2 of fog_clouds.cpp

void main() {
    GpuView view = draw.view.view;
    out_sprite = view.drawn.at[gl_InstanceIndex];
    const GpuSprite sprite = view.sprites.at[out_sprite];
    out_color = vec4(1.0);
    if ((sprite.flags & SPRITE_TRIANGLE) != 0u) {
        const GpuSprite corner = view.sprites.at[out_sprite + gl_VertexIndex];
        out_uv = vec2(corner.width, corner.height);
        out_color = unpackUnorm4x8(corner.color);
        out_fog_light = vec3(0.0);
        out_above = 0.0;
        gl_Position = onScreen(view, fromCamera(view, ivec3(corner.cell_x, corner.cell_y, corner.cell_z), vec3(corner.x, corner.y, corner.z)));
        return;
    }
    const bool is_grid = (sprite.flags & SPRITE_CATCHES_LIGHT) != 0u && view.light_count > 0u;
    // From 0 to 1, down and to the right.
    const vec2 corner = is_grid ? fogGridCorner(gl_VertexIndex) : vec2(gl_VertexIndex & 1, gl_VertexIndex >> 1);
    out_uv = vec2(sprite.width < 0.0 ? 1.0 - corner.x : corner.x, sprite.height < 0.0 ? 1.0 - corner.y : corner.y);

    vec2 offset = (corner - 0.5) * abs(vec2(sprite.width, sprite.height));
    offset = vec2(offset.x * cos(sprite.turn) + offset.y * sin(sprite.turn), offset.y * cos(sprite.turn) - offset.x * sin(sprite.turn));

    const vec3 middle = fromCamera(view, ivec3(sprite.cell_x, sprite.cell_y, sprite.cell_z), vec3(sprite.x, sprite.y, sprite.z));
    out_fog_light = vec3(0.0);
    out_above = 0.0;
    if ((sprite.flags & SPRITE_STANDS) != 0u) {
        const vec3 place = middle + vec3(sprite.along_x, sprite.along_y, 0.0) * offset.x - vec3(0.0, 0.0, offset.y);
        gl_Position = onScreen(view, place);
        if (is_grid) {
            out_fog_light = lightInFog(view, place);
            out_above = abs(sprite.height) * GROUND_BELOW - offset.y;
        }
    } else if ((sprite.flags & SPRITE_IN_METRES) != 0u) {
        gl_Position = onScreen(view, middle + toRight(view) * offset.x - toUp(view) * offset.y);
    } else {
        gl_Position = onScreen(view, middle);
        offset *= max(1.0 - ((view.depth_full - view.depth_near / gl_Position.w) * 2.0 - 1.0) * sprite.shrink, 0.0);
        gl_Position.xy += offset * vec2(view.row_x, view.row_y) * gl_Position.w;
    }
    if ((sprite.flags & SPRITE_ON_TOP) != 0u) {
        gl_Position.z = gl_Position.w;
    }
}
