// Where a lamp is and where it shines. Needs common.glsl and camera.glsl.

// From the camera.
vec3 lampPlace(GpuView view, GpuLight lamp) {
    return fromCamera(view, ivec3(lamp.cell_x, lamp.cell_y, lamp.cell_z), vec3(lamp.x, lamp.y, lamp.z));
}

// How much of its light goes that way: all in the middle of its cone, none at the edge. `middle`: the cosine of the angle
// between the way and the middle.
float partInCone(GpuLight lamp, float middle) { return smoothstep(lamp.edge, mix(lamp.edge, 1.0, 0.7), middle); }
