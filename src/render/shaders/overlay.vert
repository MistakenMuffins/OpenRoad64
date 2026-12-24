#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"

layout(location = 0) out vec2 out_uv;
layout(location = 1) out vec4 out_color;
layout(location = 2) out vec4 out_second_color;
layout(location = 3) flat out uint out_texture;
layout(location = 4) flat out uint out_colors;

void main() {
    const GpuCorner corner = draw.corners.at[gl_VertexIndex];
    gl_Position = vec4(corner.x, corner.y, 0.0, 1.0);
    out_uv = vec2(corner.u, corner.v);
    out_color = unpackUnorm4x8(corner.color);
    out_second_color = unpackUnorm4x8(corner.second_color);
    out_texture = corner.texture;
    out_colors = corner.colors;
}
