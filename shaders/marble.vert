#version 450

layout(location = 0) in vec3 a_pos;

layout(location = 0) out vec3 v_world_pos;

layout(set = 1, binding = 0) uniform MarbleVertUBO {
    mat4 u_view_proj;
    vec4 u_marble_pos_radius;
    vec4 u_shape_scale;
};

void main() {
    vec3 world = u_marble_pos_radius.xyz +
                 a_pos * u_shape_scale.xyz * (u_marble_pos_radius.w * 1.12);
    v_world_pos = world;
    gl_Position = u_view_proj * vec4(world, 1.0);
}
