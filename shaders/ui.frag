#version 450

layout(location = 0) in vec2 v_uv;
layout(location = 1) in vec4 v_color;
layout(location = 2) in vec4 v_params;
layout(location = 3) in vec2 v_hdr_info;

layout(location = 0) out vec4 out_color;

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

float sd_rounded_box(vec2 p, vec2 b, float r) {
    vec2 q = abs(p) - b + r;
    return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - r;
}

void main() {
    int mode = int(floor(v_params.w + 0.5));
    vec3 rgb = v_color.rgb;
    float alpha = v_color.a;

    if (mode == 0) {
        /* SDF Glassmorphic Rounded Capsule Panel with Specular Rim */
        vec2 half_ext = v_params.xy;
        float r = v_params.z;
        float d = sd_rounded_box(v_uv, half_ext, r);
        float fill_mask = 1.0 - smoothstep(-0.75, 0.75, d);
        if (fill_mask <= 0.001) discard;

        /* Vertical glass gradient + top specular sheen */
        float gy = clamp(0.5 - v_uv.y / max(half_ext.y * 2.0, 1.0), 0.0, 1.0);
        vec3 glass_bg = mix(vec3(0.035, 0.045, 0.068), vec3(0.085, 0.105, 0.145), gy);
        /* Rim border highlight */
        float border = 1.0 - smoothstep(0.0, 1.8, abs(d + 1.4));
        float inner_glow = exp(-max(0.0, -d) * 0.12) * 0.28;
        rgb = mix(glass_bg, v_color.rgb, clamp(border * 0.92 + inner_glow, 0.0, 1.0));
        alpha = v_color.a * fill_mask * mix(0.84, 0.98, border);
    } else if (mode == 1) {
        /* Anti-aliased SDF Capsule Stroke (for smooth vector typography & icons) */
        float seg_len = v_params.x;
        float radius = v_params.y;
        vec2 p = vec2(v_uv.x - clamp(v_uv.x, 0.0, seg_len), v_uv.y);
        float d = length(p) - radius;
        float cov = 1.0 - smoothstep(-0.65, 0.65, d);
        if (cov <= 0.001) discard;
        /* Subtle 3D highlight on upper half of glyph stroke */
        float highlight = clamp(0.5 - v_uv.y / max(radius * 2.0, 1.0), 0.0, 1.0) * 0.15;
        rgb = clamp(v_color.rgb + highlight, 0.0, 1.0);
        alpha = v_color.a * cov;
    } else if (mode == 2) {
        /* Anti-aliased SDF Rounded Progress Bar / Pill Fill */
        vec2 half_ext = v_params.xy;
        float r = v_params.z;
        float d = sd_rounded_box(v_uv, half_ext, r);
        float cov = 1.0 - smoothstep(-0.7, 0.7, d);
        if (cov <= 0.001) discard;
        float core = exp(-max(0.0, d + r * 0.4) * 0.25) * 0.22;
        rgb = clamp(v_color.rgb + core, 0.0, 1.0);
        alpha = v_color.a * cov;
    } else if (mode == 3) {
        /* Anti-aliased SDF Circular Arc / Gauge */
        float rad = v_params.x;
        float thick = v_params.y;
        float prog = v_params.z;
        float r = length(v_uv);
        float d_ring = abs(r - rad) - thick;
        float cov = 1.0 - smoothstep(-0.75, 0.75, d_ring);
        if (cov <= 0.001) discard;
        /* Angle from top (-PI..PI mapped to 0..1 clockwise) */
        float ang = fract(atan(v_uv.x, -v_uv.y) / 6.2831853 + 1.0);
        float arc_mask = 1.0 - smoothstep(prog - 0.01, prog + 0.01, ang);
        rgb = mix(vec3(0.14, 0.17, 0.22), v_color.rgb, arc_mask);
        alpha = v_color.a * cov;
    }

    if (v_hdr_info.x > 0.5) {
        float paper_white = max(v_hdr_info.y, 80.0);
        vec3 lin_709 = pow(clamp(rgb, 0.0, 1.0), vec3(2.2));
        vec3 lin_2020 = max(bt709_to_bt2020(lin_709), vec3(0.0));
        vec3 pq = linear_to_st2084_pq(lin_2020 * (paper_white / 10000.0));
        out_color = vec4(pq, alpha);
    } else {
        out_color = vec4(rgb, alpha);
    }
}
