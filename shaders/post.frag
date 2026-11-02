#version 450

layout(location = 0) in vec2 v_uv;

layout(location = 0) out vec4 out_color;

layout(set = 2, binding = 0) uniform sampler2D u_hdr_tex;

layout(set = 3, binding = 0) uniform PostFragUBO {
    vec4 u_resolution_exposure_bloom;
    vec4 u_hdr_params; /* x: hdr_mode (0=SDR, 1=HDR10_ST2084), y: paper_white_nits, z: peak_nits */
};

vec3 aces_tonemap(vec3 x) {
    const float a = 2.51;
    const float b = 0.03;
    const float c = 2.43;
    const float d = 0.59;
    const float e = 0.14;
    return clamp((x * (a * x + b)) / (x * (c * x + d) + e), 0.0, 1.0);
}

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

vec3 hdr10_tonemap_nits(vec3 scene_linear, float paper_white_nits, float peak_nits) {
    vec3 nits = max(scene_linear, vec3(0.0)) * paper_white_nits;
    float knee = paper_white_nits * 0.85;
    float headroom = max(peak_nits - knee, 10.0);
    vec3 below = min(nits, vec3(knee));
    vec3 excess = max(nits - vec3(knee), vec3(0.0));
    /* Hyperbolic shoulder roll-off into [knee, peak_nits] for specular & marble headroom */
    vec3 compressed = (excess * headroom) / (excess + headroom);
    return below + compressed;
}

vec3 bright_pass(vec3 c) {
    float lum = dot(c, vec3(0.2126, 0.7152, 0.0722));
    float knee = smoothstep(0.95, 2.2, lum);
    return c * knee;
}

void main() {
    vec2 uv = vec2(v_uv.x, 1.0 - v_uv.y);
    vec2 texel = 1.0 / max(u_resolution_exposure_bloom.xy, vec2(1.0));
    float exposure = u_resolution_exposure_bloom.z;
    float bloom_strength = u_resolution_exposure_bloom.w;

    vec3 hdr = texture(u_hdr_tex, uv).rgb;

    /* 9-tap wide tent highlight bloom */
    vec3 bloom = vec3(0.0);
    const vec2 offsets[9] = vec2[9](
        vec2(0.0, 0.0),
        vec2(-2.5, -2.5),
        vec2(2.5, -2.5),
        vec2(-2.5, 2.5),
        vec2(2.5, 2.5),
        vec2(-4.5, 0.0),
        vec2(4.5, 0.0),
        vec2(0.0, -4.5),
        vec2(0.0, 4.5)
    );
    for (int i = 0; i < 9; ++i) {
        bloom += bright_pass(texture(u_hdr_tex, uv + offsets[i] * texel).rgb);
    }
    bloom /= 9.0;

    vec3 combined = (hdr + bloom * bloom_strength) * exposure;

    /* Subtle optical vignette */
    vec2 centered = uv - 0.5;
    float vig = clamp(1.0 - dot(centered, centered) * 0.42, 0.65, 1.0);
    combined *= vig;

    if (u_hdr_params.x > 0.5) {
        float paper_white = max(u_hdr_params.y, 80.0);
        float peak_nits = max(u_hdr_params.z, paper_white + 50.0);
        vec3 nits_709 = hdr10_tonemap_nits(combined, paper_white, peak_nits);
        vec3 nits_2020 = max(bt709_to_bt2020(nits_709), vec3(0.0));
        vec3 pq = linear_to_st2084_pq(nits_2020 / 10000.0);
        out_color = vec4(pq, 1.0);
    } else {
        vec3 ldr = aces_tonemap(combined);
        vec3 srgb = pow(ldr, vec3(1.0 / 2.2));
        out_color = vec4(srgb, 1.0);
    }
}
