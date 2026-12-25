#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
#include "camera.glsl"

// How much nearer to the camera something on a surface counts, as a part of its distance.
layout(constant_id = 0) const float NEARER = 0.0;

layout(location = 0) out vec2 out_uv;
layout(location = 1) out vec4 out_light;
layout(location = 2) flat out vec4 out_glow;
layout(location = 3) flat out uint out_texture;
layout(location = 4) out vec3 out_normal;  // for lighting later; nothing uses it yet
layout(location = 5) flat out vec2 out_fog;
layout(location = 6) flat out uint out_time_ms;  // for animated textures
out float gl_ClipDistance[1];

vec3 turn(vec4 quat, vec3 v) { return v + 2.0 * cross(quat.xyz, cross(quat.xyz, v) + quat.w * v); }

// So that x points to `x_axis`.
vec3 turnAboutZ(vec2 x_axis, vec3 v) { return vec3(v.x * x_axis.x - v.y * x_axis.y, v.x * x_axis.y + v.y * x_axis.x, v.z); }

void main() {
    GpuView view = draw.view.view;
    const GpuVertex vertex = view.vertices.at[gl_VertexIndex];
    const GpuPart part = view.parts.at[vertex.part];
    const GpuInstance instance = view.instances.at[view.drawn.at[gl_InstanceIndex]];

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
    const vec3 from_camera = turnAboutZ(facing, turn(quat, in_model * scale)) + place;
    gl_Position = onScreen(view, from_camera);
    gl_ClipDistance[0] = view.far_limit - gl_Position.w;
    gl_Position.z *= 1.0 + NEARER;

    const vec3 normal = vec3(ivec3(vertex.normal << 22, vertex.normal << 12, vertex.normal << 2) >> 22) / 511.0;
    const vec3 normal_in_model = vec3(dot(row_x.xyz, normal), dot(row_y.xyz, normal), dot(row_z.xyz, normal));
    out_normal = turnAboutZ(facing, turn(quat, normal_in_model / scale));
    out_fog = (instance.flags & INSTANCE_NEAR_FOG) != 0u ? vec2(view.near_fog_full, view.near_fog_near) : vec2(view.fog_full, view.fog_near);

    out_time_ms = (instance.flags & INSTANCE_STILL_TEXTURES) != 0u ? 0u : view.time_ms;
    out_uv = vec2(vertex.u, vertex.v);
    out_light = unpackUnorm4x8(vertex.color) * unpackUnorm4x8(instance.light);
    out_glow = vec4(unpackUnorm4x8(instance.glow).rgb, 0.0);
    if ((part.texture & FROM_INSTANCE) == 0u) {
        out_texture = part.texture;
    } else if ((instance.textures & ONE_TEXTURE) != 0u) {
        out_texture = instance.textures & ~ONE_TEXTURE;
    } else {
        out_texture = view.texture_sets.at[instance.textures + (part.texture & ~FROM_INSTANCE)];
    }
}
