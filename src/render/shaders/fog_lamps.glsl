// How clouds of fog catch the light of the lamps. Needs common.glsl, camera.glsl and one_lamp.glsl.
// It is worked out at the corners of a grid over the cloud, as the N64 would do it, and mixed between them.

const float HALO = 14.0;  // around a lamp, times its glow

// Corner number `index` of the grid, from 0 to 1 across and down. Each row of squares is a strip of triangles; its first and
// last corner come twice, so that all rows are one strip.
vec2 fogGridCorner(int index) {
    const int in_row = int(FOG_ROW_CORNERS);
    const int step = clamp(index % in_row - 1, 0, in_row - 3);
    const ivec2 corner = ivec2(step >> 1, index / in_row + 1 - (step & 1));
    return vec2(corner) / vec2(FOG_SQUARES_ACROSS, FOG_SQUARES_DOWN);
}

// Fog has no side that faces a lamp: what is in the cone shines, and what is right around the lamp.
vec3 lightInFog(GpuView view, vec3 place) {
    const float CONE = 0.55, AROUND = 0.8;
    vec3 sum = vec3(0.0);
    for (uint i = 0u; i < view.light_count; i++) {
        const GpuLight lamp = view.lights.at[i];
        const vec3 from = place - lampPlace(view, lamp);
        const float away = max(length(from), 0.01);
        const float halo = lamp.glow * HALO;
        if (away >= max(lamp.reach, halo)) {
            continue;
        }
        const float middle = dot(from, vec3(lamp.to_x, lamp.to_y, lamp.to_z)) / away;
        const float left = max(1.0 - away / lamp.reach, 0.0);
        const float near = max(1.0 - away / max(halo, 0.01), 0.0);
        const float in_cone = CONE * lamp.brightness * partInCone(lamp, middle) * left * sqrt(left);
        const float around = AROUND * max(lamp.glow_around, min(lamp.brightness, 1.0)) * near * near;
        sum += unpackUnorm4x8(lamp.color).rgb * (in_cone + around);
    }
    return sum;
}
