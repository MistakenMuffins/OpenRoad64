// From the world to the screen. Needs common.glsl; for vertex shaders.

vec3 toRight(GpuView view) { return vec3(view.right_x, view.right_y, view.right_z); }
vec3 toUp(GpuView view) { return vec3(view.up_x, view.up_y, view.up_z); }
vec3 toAhead(GpuView view) { return vec3(view.ahead_x, view.ahead_y, view.ahead_z); }

vec3 fromCamera(GpuView view, ivec3 cell, vec3 rest) {
    return vec3(cell - ivec3(view.eye_cell_x, view.eye_cell_y, view.eye_cell_z)) * CELL_SIZE +
           (rest - vec3(view.eye_x, view.eye_y, view.eye_z));
}

// Depth is near_limit / distance: 1 at the near limit, 0 at infinity. A float is finest near 0, which
// makes up for the division, so depth is about equally fine at any distance.
vec4 onScreen(GpuView view, vec3 from_camera) {
    return vec4(dot(from_camera, toRight(view)) * view.zoom_x, -dot(from_camera, toUp(view)) * view.zoom_y, view.near_limit,
                dot(from_camera, toAhead(view)));
}
