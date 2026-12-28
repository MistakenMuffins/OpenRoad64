// How clouds of fog catch the light of the lamps. Needs common.glsl, camera.glsl and one_lamp.glsl.
// A cloud is one flat picture, and many of them cover each other. So only the few lamps count that give it the most.

const uint NO_LAMP = 0xFFFFFFFFu;
const float HALO = 14.0;  // around a lamp, times its glow

vec3 fromLamp(GpuView view, GpuLight lamp, vec3 place) {
    return place - lampPlace(view, lamp);
}

float haloOf(GpuLight lamp) { return max(lamp.glow_around, min(lamp.brightness, 1.0)); }

// What a lamp gives at the most to a cloud that is `radius` large, in metres.
float mostInFog(GpuView view, GpuLight lamp, vec3 middle, float radius) {
    const float away = max(length(fromLamp(view, lamp, middle)) - radius, 0.0);
    return max(lamp.brightness * (1.0 - away / lamp.reach), haloOf(lamp) * (1.0 - away / max(lamp.glow * HALO, 0.01)));
}

// The four lamps that give a cloud the most, the strongest first; NO_LAMP where there are fewer.
uvec4 lampsInFog(GpuView view, vec3 middle, float radius) {
    uvec4 lamps = uvec4(NO_LAMP);
    vec4 most = vec4(0.0);
    for (uint i = 0u; i < view.light_count; i++) {
        uint number = i;
        float gives = mostInFog(view, view.lights.at[i], middle, radius);
        for (int place = 0; place < 4; place++) {
            if (gives > most[place]) {
                const float weaker = most[place];
                const uint its_number = lamps[place];
                most[place] = gives, lamps[place] = number;
                gives = weaker, number = its_number;
            }
        }
    }
    return lamps;
}

// Fog has no side that faces a lamp: what is in the cone shines, and what is right around the lamp.
vec3 lightInFog(GpuView view, uvec4 lamps, vec3 place) {
    const float CONE = 0.55, AROUND = 0.8;
    vec3 sum = vec3(0.0);
    for (int i = 0; i < 4 && lamps[i] != NO_LAMP; i++) {
        const GpuLight lamp = view.lights.at[lamps[i]];
        const vec3 from = fromLamp(view, lamp, place);
        const float away = max(length(from), 0.01);
        const float middle = dot(from, vec3(lamp.to_x, lamp.to_y, lamp.to_z)) / away;
        const float left = max(1.0 - away / lamp.reach, 0.0);
        const float near = max(1.0 - away / max(lamp.glow * HALO, 0.01), 0.0);
        const float light = CONE * lamp.brightness * partInCone(lamp, middle) * left * sqrt(left) + AROUND * haloOf(lamp) * near * near;
        sum += unpackUnorm4x8(lamp.color).rgb * light;
    }
    return sum;
}
