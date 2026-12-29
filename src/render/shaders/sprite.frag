#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
#include "texture.glsl"

layout(location = 0) in vec2 in_uv;
layout(location = 1) flat in uint in_sprite;
layout(location = 2) in vec3 in_fog_light;
layout(location = 3) in float in_above;
layout(location = 4) in vec4 in_color;

layout(location = 0) out vec4 out_color;

const float ABOVE_GROUND = 1.5;  // metres, over which the light begins, or one would see the line where the cloud goes into the ground

void main() {
    GpuView view = draw.view.view;
    const GpuSprite sprite = view.sprites.at[in_sprite];
    vec4 texel = readTexture(view.textures, sprite.texture, in_uv, view.time_ms, view.texture_filter, view.smooth_distance != 0u);
    if ((sprite.flags & SPRITE_CUT_OUT) != 0u) {
        const float sharp = clamp((texel.a - 0.5) / max(fwidth(texel.a), 1e-4) + 0.5, 0.0, 1.0);
        texel.a = view.texture_filter == FILTER_N64 ? texel.a : sharp;
    }
    const vec4 own_color = (sprite.flags & SPRITE_TRIANGLE) != 0u ? in_color : unpackUnorm4x8(sprite.color);
    vec4 color = colorPicture(texel, own_color, unpackUnorm4x8(sprite.second_color), sprite.flags & 3u);
    if ((sprite.flags & SPRITE_IGNORES_LIGHT) == 0u) {
        color.rgb *= unpackUnorm4x8(view.tint).rgb;
    }
    if ((sprite.flags & SPRITE_CATCHES_LIGHT) != 0u) {
        color.rgb = min(color.rgb + in_fog_light * clamp(in_above / ABOVE_GROUND, 0.0, 1.0) * smoothstep(0.0, 0.5, texel.a), vec3(1.0));
    }
    if ((sprite.flags & SPRITE_IN_FOG) != 0u) {
        const float fog = clamp(view.fog_full - view.fog_near * gl_FragCoord.w, 0.0, 1.0);
        color.rgb = mix(color.rgb, unpackUnorm4x8(view.fog_color).rgb, fog);
    }
    out_color = color;
}
