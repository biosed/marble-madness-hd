#version 450

layout(location = 0) in vec3 a_pos;
layout(location = 1) in vec3 a_normal;
layout(location = 2) in vec2 a_uv;
layout(location = 3) in vec4 a_color_mat;

layout(set = 1, binding = 0) uniform ShadowVertUBO {
    mat4 u_light_vp;
};

void main() {
    gl_Position = u_light_vp * vec4(a_pos, 1.0);
}
