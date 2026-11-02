#version 450

layout(location = 0) in vec2 a_pos;
layout(location = 1) in vec2 a_uv;
layout(location = 2) in vec4 a_color;
layout(location = 3) in vec4 a_params;

layout(location = 0) out vec2 v_uv;
layout(location = 1) out vec4 v_color;
layout(location = 2) out vec4 v_params;
layout(location = 3) out vec2 v_hdr_info;

layout(set = 1, binding = 0) uniform UiVertUBO {
    vec4 u_screen_size; /* xy: output_res, z: hdr_mode (0=SDR, 1=HDR10_ST2084), w: paper_white_nits */
};

void main() {
    vec2 ndc = (a_pos / u_screen_size.xy) * 2.0 - 1.0;
    ndc.y = -ndc.y;
    v_uv = a_uv;
    v_color = a_color;
    v_params = a_params;
    v_hdr_info = u_screen_size.zw;
    gl_Position = vec4(ndc, 0.0, 1.0);
}
