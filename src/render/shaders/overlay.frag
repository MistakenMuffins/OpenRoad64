#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
#include "texture.glsl"

layout(location = 0) in vec2 in_uv;
layout(location = 1) in vec4 in_color;
layout(location = 2) in vec4 in_second_color;
layout(location = 3) flat in uint in_texture;
layout(location = 4) flat in uint in_colors;

layout(location = 0) out vec4 out_color;

void main() {
    const vec4 texel = readTexture(draw.textures, in_texture, in_uv, draw.time_ms, draw.texture_filter, true);
    out_color = colorPicture(texel, in_color, in_second_color, in_colors);
}
