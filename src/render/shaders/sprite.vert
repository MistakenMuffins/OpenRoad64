#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
#include "camera.glsl"
#include "one_lamp.glsl"
#include "fog_lamps.glsl"

layout(location = 0) out vec2 out_uv;
layout(location = 1) flat out uint out_sprite;
layout(location = 2) flat out uvec4 out_lamps;  // that light a cloud of fog
layout(location = 3) out vec2 out_corner;

void main() {
    GpuView view = draw.view.view;
    out_sprite = view.drawn.at[gl_InstanceIndex];
    const GpuSprite sprite = view.sprites.at[out_sprite];
    const vec2 corner = vec2(gl_VertexIndex & 1, gl_VertexIndex >> 1);  // 0 to 1, down and to the right
    out_uv = vec2(sprite.width < 0.0 ? 1.0 - corner.x : corner.x, sprite.height < 0.0 ? 1.0 - corner.y : corner.y);

    out_corner = corner;
    out_lamps = uvec4(NO_LAMP);

    vec2 offset = (corner - 0.5) * abs(vec2(sprite.width, sprite.height));
    offset = vec2(offset.x * cos(sprite.turn) + offset.y * sin(sprite.turn), offset.y * cos(sprite.turn) - offset.x * sin(sprite.turn));

    const vec3 middle = fromCamera(view, ivec3(sprite.cell_x, sprite.cell_y, sprite.cell_z), vec3(sprite.x, sprite.y, sprite.z));
    if ((sprite.flags & SPRITE_CATCHES_LIGHT) != 0u) {
        out_lamps = lampsInFog(view, middle, length(vec2(sprite.width, sprite.height)) / 2.0);
    }
    if ((sprite.flags & SPRITE_STANDS) != 0u) {
        gl_Position = onScreen(view, middle + vec3(sprite.along_x, sprite.along_y, 0.0) * offset.x - vec3(0.0, 0.0, offset.y));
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
