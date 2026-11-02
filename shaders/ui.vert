#version 450

layout(location = 0) in vec2 a_pos;
layout(location = 1) in vec4 a_color;

layout(location = 0) out vec4 v_color;

layout(set = 1, binding = 0) uniform UiVertUBO {
    vec4 u_screen_size; /* xy: output_res, z: hdr_mode (0=SDR, 1=HDR10_ST2084), w: paper_white_nits */
};

vec3 bt709_to_bt2020(vec3 c) {
    return vec3(
        0.6274040 * c.r + 0.3292820 * c.g + 0.0433136 * c.b,
        0.0690970 * c.r + 0.9195400 * c.g + 0.0113612 * c.b,
        0.0163916 * c.r + 0.0880132 * c.g + 0.8955950 * c.b
    );
}

vec3 linear_to_st2084_pq(vec3 L) {
    const float m1 = 0.1593017578125;
    const float m2 = 78.84375;
    const float c1 = 0.8359375;
    const float c2 = 18.8515625;
    const float c3 = 18.6875;
    vec3 Lm1 = pow(clamp(L, 0.0, 1.0), vec3(m1));
    return pow((c1 + c2 * Lm1) / (1.0 + c3 * Lm1), vec3(m2));
}

void main() {
    vec2 ndc = (a_pos / u_screen_size.xy) * 2.0 - 1.0;
    ndc.y = -ndc.y;
    if (u_screen_size.z > 0.5) {
        float paper_white = max(u_screen_size.w, 80.0);
        vec3 lin_709 = pow(clamp(a_color.rgb, 0.0, 1.0), vec3(2.2));
        vec3 lin_2020 = max(bt709_to_bt2020(lin_709), vec3(0.0));
        vec3 pq = linear_to_st2084_pq(lin_2020 * (paper_white / 10000.0));
        v_color = vec4(pq, a_color.a);
    } else {
        v_color = a_color;
    }
    gl_Position = vec4(ndc, 0.0, 1.0);
}
