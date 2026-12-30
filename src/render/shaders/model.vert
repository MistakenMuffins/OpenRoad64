#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
#include "camera.glsl"
#include "shadow.glsl"

// How much nearer to the camera something on a surface counts, as a part of its distance.
layout(constant_id = 0) const float NEARER = 0.0;
// Draws a shadow map: the view is the sun's, or a lamp's, which has a near limit.
layout(constant_id = 2) const bool IS_SHADOW_MAP = false;

// Shadows start this far off a surface, or it would lie in its own.
const float OFF_SURFACE = 0.15;

layout(location = 0) out vec2 out_uv;
layout(location = 1) out vec4 out_light;
layout(location = 2) flat out vec4 out_glow;
layout(location = 3) flat out uint out_texture;
layout(location = 4) out vec4 out_sun;  // the place in the shadow map, and how much the surface faces the sun
layout(location = 5) flat out vec2 out_fog;
layout(location = 6) flat out uint out_time_ms;  // for animated textures
layout(location = 7) out vec4 out_ground;  // from the camera, and how far the surface faces up. Below 0: nothing lies on it
layout(location = 8) flat out uint out_is_road;
layout(location = 9) flat out uint out_seed;
layout(location = 10) flat out float out_apart;  // how far from its surface things must be to throw a lamp's shadow on it
out float gl_ClipDistance[1];

vec3 turn(vec4 quat, vec3 v) { return v + 2.0 * cross(quat.xyz, cross(quat.xyz, v) + quat.w * v); }

// One answer for all of a rider or a vehicle, from a few places on its way to the sun: blocks of shadow on its own small
// parts would only flicker, and the original also gives such things one colour.
float sunReachesWhole(GpuView view, GpuView sun, vec3 middle, float radius, vec3 to_sun) {
    const float size = min(radius, 3.0);  // metres: a truck asks no further away than that
    const vec3 start = middle + vec3(0.0, 0.0, size * 0.5) + to_sun * (size + 0.3);  // outside of its own shadow
    const float apart = size * 0.4;
    float sum = 0.0;
    for (int i = -1; i <= 1; i++) {
        for (int j = -1; j <= 1; j++) {
            sum += sunReaches(view.shadow_map, onShadowMap(sun, start + (toRight(sun) * float(i) + toUp(sun) * float(j)) * apart).xyz);
        }
    }
    return sum / 9.0;
}

// So that x points to `x_axis`.
vec3 turnAboutZ(vec2 x_axis, vec3 v) { return vec3(v.x * x_axis.x - v.y * x_axis.y, v.x * x_axis.y + v.y * x_axis.x, v.z); }

void main() {
    GpuView view = draw.view.view;
    const GpuVertex vertex = view.vertices.at[gl_VertexIndex];
    const GpuPart part = view.parts.at[vertex.part & ((1u << PIECE_SHIFT) - 1u)];
    const GpuInstance instance = view.instances.at[view.drawn.at[gl_InstanceIndex]];
    if ((instance.hidden_pieces >> (vertex.part >> PIECE_SHIFT) & 1u) != 0u) {
        gl_Position = vec4(0.0, 0.0, 0.0, 1.0);  // all corners of a piece: nothing is left of its triangles
        gl_ClipDistance[0] = -1.0;
        return;
    }

    const uint first_bone = instance.bones & ~OWN_BONES;
    const GpuBone bone = (instance.bones & OWN_BONES) != 0u ? view.frame_bones.at[first_bone + part.bone]
                                                            : view.rest_bones.at[first_bone + part.bone];
    const vec4 point = vec4(vertex.x, vertex.y, vertex.z, 1.0);
    const vec4 row_x = vec4(bone.xx, bone.xy, bone.xz, bone.x);
    const vec4 row_y = vec4(bone.yx, bone.yy, bone.yz, bone.y);
    const vec4 row_z = vec4(bone.zx, bone.zy, bone.zz, bone.z);
    const vec3 scale = vec3(instance.scale_x, instance.scale_y, instance.scale_z);
    const vec4 quat = vec4(instance.turn_x, instance.turn_y, instance.turn_z, instance.turn_w);
    const vec3 in_model = vec3(dot(row_x, point), dot(row_y, point), dot(row_z, point));
    const vec3 place = fromCamera(view, ivec3(instance.cell_x, instance.cell_y, instance.cell_z), vec3(instance.x, instance.y, instance.z));
    vec2 facing = vec2(1.0, 0.0);
    if ((instance.flags & INSTANCE_FACES_EYE) != 0u && dot(place.xy, place.xy) > 0.0) {
        facing = normalize(-place.xy);
    }
    const bool is_for_sun = IS_SHADOW_MAP && view.near_limit <= 0.0;
    if (is_for_sun && (instance.flags & INSTANCE_FACES_EYE) != 0u) {
        facing = normalize(-vec2(view.ahead_x, view.ahead_y) - vec2(1e-6, 0.0));
    }
    const vec3 from_camera = turnAboutZ(facing, turn(quat, in_model * scale)) + place;
    if (is_for_sun) {
        gl_Position = onShadowMap(view, from_camera);
        gl_ClipDistance[0] = 1.0;
    } else {
        gl_Position = onScreen(view, from_camera);
        gl_ClipDistance[0] = view.far_limit - gl_Position.w;
        gl_Position.z *= 1.0 + NEARER;
    }

    const vec3 normal = vec3(ivec3(vertex.normal << 22, vertex.normal << 12, vertex.normal << 2) >> 22) / 511.0;
    const vec3 normal_in_model = vec3(dot(row_x.xyz, normal), dot(row_y.xyz, normal), dot(row_z.xyz, normal));
    // Pictures that turn to the camera are lit like the flat ground.
    const vec3 turned = (instance.flags & INSTANCE_FACES_EYE) != 0u ? vec3(0.0, 0.0, 1.0) : turn(quat, normal_in_model / scale);
    const vec3 upright = dot(turned, turned) > 0.0 ? normalize(turned) : vec3(0.0, 0.0, 1.0);

    out_sun = vec4(2.0, 2.0, 2.0, 1.0);  // outside the map: nothing hides the sun
    if (!IS_SHADOW_MAP && view.light_use != 0u) {
        const vec3 to_light = vec3(view.to_light_x, view.to_light_y, view.to_light_z);
        if ((view.light_use & LIGHT_BY_NORMALS) != 0u) {
            out_sun.w = max(dot(upright, to_light), 0.0);
        }
        if (view.shadow_map != NO_TEXTURE) {
            GpuView sun = view.shadow_view.view;
            const vec3 to_eye = fromCamera(sun, ivec3(view.eye_cell_x, view.eye_cell_y, view.eye_cell_z), vec3(view.eye_x, view.eye_y, view.eye_z));
            if ((instance.flags & (INSTANCE_ONE_SHADE | INSTANCE_FACES_EYE)) != 0u) {
                out_sun.w *= sunReachesWhole(view, sun, to_eye + place, instance.radius, to_light);
            } else {
                out_sun.xyz = onShadowMap(sun, to_eye + from_camera + upright * OFF_SURFACE).xyz;
            }
        }
    }
    out_ground = vec4(from_camera, upright.z);
    if ((instance.flags & INSTANCE_IGNORES_LIGHT) != 0u) {
        out_ground.w = IGNORES_LIGHT;
    } else if ((instance.flags & INSTANCE_ONE_SHADE) != 0u || NEARER > 0.0) {
        out_ground.w = -1.0;
    } else if ((instance.flags & INSTANCE_FACES_EYE) != 0u) {
        out_ground.w = 0.7;  // trees get some of the snow
    }
    // What moves about gets no shadows of its own parts, nor do flat trees, which look another way when a lamp sees them.
    out_apart = (instance.flags & (INSTANCE_ONE_SHADE | INSTANCE_FACES_EYE)) != 0u ? min(instance.radius, 3.0) : 0.15;
    out_is_road = part.texture & PART_IS_ROAD;
    out_fog = (instance.flags & INSTANCE_NEAR_FOG) != 0u ? vec2(view.near_fog_full, view.near_fog_near) : vec2(view.fog_full, view.fog_near);

    out_time_ms = (instance.flags & INSTANCE_STILL_TEXTURES) != 0u ? 0u : view.time_ms;
    if ((instance.flags & INSTANCE_DARK_BLINKERS) != 0u) {
        out_time_ms |= DARK_BLINKERS;
    }
    out_uv = vec2(vertex.u, vertex.v);
    const bool has_seed = (part.texture & (FROM_INSTANCE | PART_HAS_SEED)) == PART_HAS_SEED;
    out_seed = has_seed ? vertex.color >> 24 : 0u;
    out_light = unpackUnorm4x8(has_seed ? vertex.color | 0xFF000000u : vertex.color) * unpackUnorm4x8(instance.light);
    out_glow = vec4(unpackUnorm4x8(instance.glow).rgb, 0.0);
    if ((part.texture & FROM_INSTANCE) == 0u) {
        out_texture = part.texture & ~(PART_IS_ROAD | PART_HAS_SEED);
    } else if ((instance.textures & ONE_TEXTURE) != 0u) {
        out_texture = instance.textures & ~ONE_TEXTURE;
    } else {
        out_texture = view.texture_sets.at[instance.textures + (part.texture & ~FROM_INSTANCE)];
    }
}
