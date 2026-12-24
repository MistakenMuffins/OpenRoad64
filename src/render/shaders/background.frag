#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
#include "texture.glsl"

const float VIEW_ROWS = 240.0;

layout(location = 0) in vec3 in_direction;
layout(location = 1) in vec2 in_at;

layout(location = 0) out vec4 out_color;

void main() {
    GpuView view = draw.view.view;
    const float height = clamp(normalize(in_direction).z, 0.0, 1.0);
    vec3 color = mix(unpackUnorm4x8(view.horizon), unpackUnorm4x8(view.above), height).rgb;

    const vec2 ring = vec2(view.sky_left + in_at.x * view.sky_columns, in_at.y * VIEW_ROWS - view.sky_top) /
                      vec2(view.strip_width, view.strip_height);
    if (view.sky_count > 0u && ring.y >= 0.0 && ring.y < 1.0) {
        const uint strip = uint(int(floor(ring.x)) % int(view.sky_count));
        const uint id = view.texture_sets.at[view.sky_set + strip];
        // Each strip ends with its own pixels, so none may come from its other side.
        const vec2 edge = 0.5 / vec2(view.textures.at[id].width, view.textures.at[id].height);
        const vec2 uv = clamp(vec2(fract(ring.x), ring.y), edge, 1.0 - edge);
        const vec4 texel = readTextureStep(view.textures, id, uv, dFdx(ring), dFdy(ring), view.time_ms, view.texture_filter,
                                           view.smooth_distance != 0u);
        color = mix(color, texel.rgb, texel.a);
    }
    out_color = vec4(color, 1.0);
}
