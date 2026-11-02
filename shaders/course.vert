#version 450

layout(location = 0) in vec3 a_pos;
layout(location = 1) in vec3 a_normal;
layout(location = 2) in vec2 a_uv;
layout(location = 3) in vec4 a_color_mat;

layout(location = 0) out vec3 v_world_pos;
layout(location = 1) out vec3 v_normal;
layout(location = 2) out vec2 v_uv;
layout(location = 3) out vec4 v_color_mat;
layout(location = 4) out vec4 v_light_clip;

layout(set = 1, binding = 0) uniform CourseVertUBO {
    mat4 u_view_proj;
    mat4 u_light_vp;
};

void main() {
    v_world_pos = a_pos;
    v_normal = normalize(a_normal);
    v_uv = a_uv;
    v_color_mat = a_color_mat;
    v_light_clip = u_light_vp * vec4(a_pos + v_normal * 0.035, 1.0);
    gl_Position = u_view_proj * vec4(a_pos, 1.0);
}
