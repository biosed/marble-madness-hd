#version 450

layout(location = 0) in vec2 v_uv;

layout(location = 0) out vec4 out_color;

layout(set = 2, binding = 0) uniform sampler2D u_hdr_tex;

layout(set = 3, binding = 0) uniform PostFragUBO {
    vec4 u_resolution_exposure_bloom;
    vec4 u_hdr_params; /* x: hdr_mode (0=SDR, 1=HDR10_ST2084), y: paper_white_nits, z: peak_nits, w: time */
};

/* Saturation-preserving tonemap: prevents neon rails & Tron grid lines from blowing out to white */
vec3 saturation_preserving_tonemap(vec3 x) {
    x = max(x, vec3(0.0));
    float peak = max(x.r, max(x.g, x.b));
    if (peak < 0.0001) return vec3(0.0);

    vec3 chroma = x / peak;
    /* Filmic curve on peak intensity */
    const float a = 2.15;
    const float b = 0.03;
    const float c = 2.05;
    const float d = 0.59;
    const float e = 0.14;
    float mapped_peak = clamp((peak * (a * peak + b)) / (peak * (c * peak + d) + e), 0.0, 1.0);

    /* Keep color deeply saturated; only gently warm-brighten the very hottest core */
    float core_whiten = smoothstep(2.6, 6.5, peak) * 0.50;
    return mix(chroma * mapped_peak, vec3(mapped_peak), core_whiten);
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
    vec3 compressed = (excess * headroom) / (excess + headroom);
    return below + compressed;
}

float luma(vec3 c) {
    return dot(c, vec3(0.299, 0.587, 0.114));
}

vec3 bright_pass(vec3 c) {
    float peak = max(c.r, max(c.g, c.b));
    float knee = clamp((peak - 1.0) / 1.8, 0.0, 1.0);
    /* Clamping stops tiny bright stars from stamping the sampling pattern as dots. */
    return min(c, vec3(2.2)) * knee;
}

/* Directional Luma-Edge FXAA */
vec3 sample_fxaa_hdr(vec2 uv, vec2 texel) {
    vec3 rgbM  = texture(u_hdr_tex, uv).rgb;
    vec3 rgbNW = texture(u_hdr_tex, uv + vec2(-1.0, -1.0) * texel).rgb;
    vec3 rgbNE = texture(u_hdr_tex, uv + vec2( 1.0, -1.0) * texel).rgb;
    vec3 rgbSW = texture(u_hdr_tex, uv + vec2(-1.0,  1.0) * texel).rgb;
    vec3 rgbSE = texture(u_hdr_tex, uv + vec2( 1.0,  1.0) * texel).rgb;

    float lumaM  = luma(rgbM);
    float lumaNW = luma(rgbNW);
    float lumaNE = luma(rgbNE);
    float lumaSW = luma(rgbSW);
    float lumaSE = luma(rgbSE);

    float lumaMin = min(lumaM, min(min(lumaNW, lumaNE), min(lumaSW, lumaSE)));
    float lumaMax = max(lumaM, max(max(lumaNW, lumaNE), max(lumaSW, lumaSE)));
    float range = lumaMax - lumaMin;
    if (range < max(0.025, lumaMax * 0.075)) {
        return rgbM;
    }

    vec2 dir;
    dir.x = -((lumaNW + lumaNE) - (lumaSW + lumaSE));
    dir.y =  ((lumaNW + lumaSW) - (lumaNE + lumaSE));

    float dirReduce = max((lumaNW + lumaNE + lumaSW + lumaSE) * (0.25 * 0.125), 1.0 / 65536.0);
    float rcpDirMin = 1.0 / (min(abs(dir.x), abs(dir.y)) + dirReduce);
    dir = clamp(dir * rcpDirMin, vec2(-8.0), vec2(8.0)) * texel;

    vec3 rgbA = 0.5 * (
        texture(u_hdr_tex, uv + dir * (1.0 / 3.0 - 0.5)).rgb +
        texture(u_hdr_tex, uv + dir * (2.0 / 3.0 - 0.5)).rgb
    );
    vec3 rgbB = rgbA * 0.5 + 0.25 * (
        texture(u_hdr_tex, uv + dir * -0.5).rgb +
        texture(u_hdr_tex, uv + dir *  0.5).rgb
    );
    float lumaB = luma(rgbB);
    if (lumaB < lumaMin || lumaB > lumaMax) {
        return rgbA;
    }
    return rgbB;
}

void main() {
    vec2 uv = vec2(v_uv.x, 1.0 - v_uv.y);
    vec2 texel = 1.0 / max(u_resolution_exposure_bloom.xy, vec2(1.0));
    float exposure = u_resolution_exposure_bloom.z;
    float bloom_strength = u_resolution_exposure_bloom.w;

    vec3 hdr = sample_fxaa_hdr(uv, texel);

    /*
     * Colored neon bloom: an interleaved 12-tap golden-angle spiral (6 tight + 6 wide taps)
     * whose radius scales with resolution, cutting texture reads by 62% for 4K 120 Hz.
     */
    float bloom_scale = u_resolution_exposure_bloom.y / 1080.0;
    vec3 bloom_tight = bright_pass(hdr);
    vec3 bloom_wide = vec3(0.0);
    for (int i = 0; i < 6; ++i) {
        float fi_t = float(2 * i) + 0.5;
        float fi_w = float(2 * i + 1) + 0.5;
        float ang_t = fi_t * 2.3999632;
        float ang_w = fi_w * 2.3999632;
        vec2 dir_t = vec2(cos(ang_t), sin(ang_t));
        vec2 dir_w = vec2(cos(ang_w), sin(ang_w));
        float r_tight = sqrt(fi_t / 12.0) * 3.5 * bloom_scale;
        float r_wide  = sqrt(fi_w / 12.0) * 15.0 * bloom_scale;
        bloom_tight += bright_pass(texture(u_hdr_tex, uv + dir_t * r_tight * texel).rgb);
        bloom_wide  += bright_pass(texture(u_hdr_tex, uv + dir_w * r_wide  * texel).rgb);
    }
    vec3 bloom = (bloom_tight / 7.0) * 0.26 + (bloom_wide / 6.0) * 0.14;
    vec3 combined = (hdr + bloom * bloom_strength) * exposure;

    if (u_hdr_params.x > 0.5) {
        float paper_white = max(u_hdr_params.y, 80.0);
        float peak_nits = max(u_hdr_params.z, paper_white + 50.0);
        vec3 nits_709 = hdr10_tonemap_nits(combined, paper_white, peak_nits);
        vec3 nits_2020 = max(bt709_to_bt2020(nits_709), vec3(0.0));
        vec3 pq = linear_to_st2084_pq(nits_2020 / 10000.0);
        out_color = vec4(pq, 1.0);
    } else {
        vec3 ldr = saturation_preserving_tonemap(combined);
        vec3 srgb = pow(ldr, vec3(1.0 / 2.2));
        out_color = vec4(srgb, 1.0);
    }
}
