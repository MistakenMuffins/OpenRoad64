#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
#include "camera.glsl"

layout(location = 0) out vec3 out_direction;
layout(location = 1) out vec2 out_at;  // 0 to 1 across the view

// One triangle that covers the view, at an infinite distance.
void main() {
    GpuView view = draw.view.view;
    const vec2 at = vec2(gl_VertexIndex == 1 ? 3.0 : -1.0, gl_VertexIndex == 2 ? 3.0 : -1.0);
    out_direction = toAhead(view) + toRight(view) * at.x / view.zoom_x - toUp(view) * at.y / view.zoom_y;
    out_at = at * 0.5 + 0.5;
    gl_Position = vec4(at, 0.0, 1.0);
}
