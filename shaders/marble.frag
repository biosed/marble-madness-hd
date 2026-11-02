#version 450

layout(location = 0) in vec3 v_world_pos;

layout(location = 0) out vec4 out_hdr;

layout(set = 3, binding = 0) uniform MarbleFragUBO {
    mat4 u_view_proj;
    vec4 u_camera_pos_time;
    vec4 u_marble_pos_radius;
    vec4 u_marble_quat;
    vec4 u_light_dir_speed;
};

vec3 quat_rotate_inv(vec4 q, vec3 v) {
    vec3 u = -q.xyz;
    float s = q.w;
    return 2.0 * dot(u, v) * u + (s * s - dot(u, u)) * v + 2.0 * s * cross(u, v);
}

float hash12(vec2 p) {
    vec3 p3 = fract(vec3(p.xyx) * 0.1031);
    p3 += dot(p3, p3.yzx + 33.33);
    return fract((p3.x + p3.y) * p3.z);
}

float noise2d(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    vec2 u = f * f * (3.0 - 2.0 * f);
    float a = hash12(i + vec2(0.0, 0.0));
    float b = hash12(i + vec2(1.0, 0.0));
    float c = hash12(i + vec2(0.0, 1.0));
    float d = hash12(i + vec2(1.0, 1.0));
    return mix(mix(a, b, u.x), mix(c, d, u.x), u.y);
}

/* Sunlit Courtyard & Sky Dome Reflection for Glass Exterior */
vec3 eval_courtyard_env(vec3 R, float roughness) {
    vec3 zenith  = vec3(0.18, 0.38, 0.76);
    vec3 horizon = vec3(0.76, 0.62, 0.48);
    vec3 ground  = vec3(0.24, 0.18, 0.12);

    /* Architectural colonnade silhouette along horizon */
    float arch_angle = atan(R.y, R.x);
    float colonnade = step(0.15, sin(arch_angle * 16.0)) * smoothstep(0.28, 0.02, abs(R.z));
    vec3 sky = (R.z >= 0.0)
        ? mix(horizon, zenith, pow(clamp(R.z, 0.0, 1.0), 0.55))
        : mix(horizon * 0.60, ground, pow(clamp(-R.z, 0.0, 1.0), 0.65));
    sky = mix(sky, vec3(0.32, 0.25, 0.18), colonnade * 0.55);

    vec3 sun_dir  = normalize(vec3(-0.38, 0.48, 0.790569));
    vec3 fill_dir = normalize(vec3(0.62, -0.42, 0.66));
    float exp_val = mix(180.0, 8.0, roughness);
    float sun_box  = pow(max(dot(R, sun_dir), 0.0), exp_val) * mix(6.5, 0.4, roughness);
    float fill_box = pow(max(dot(R, fill_dir), 0.0), exp_val * 0.45) * mix(1.8, 0.25, roughness);

    return sky + vec3(1.65, 1.35, 0.98) * sun_box + vec3(0.55, 0.78, 1.15) * fill_box;
}

/* Evaluates the refracted course floor & grout pattern seen THROUGH the glass sphere lens */
vec3 eval_refracted_course_floor(vec2 floor_xy, vec2 center_xy, float radius, vec3 L) {
    vec2 tuv = fract(floor_xy);
    vec2 c_dist = abs(tuv - 0.5);
    float min_edge = 0.5 - max(c_dist.x, c_dist.y);
    vec2 tile_id = floor(floor_xy);
    float checker = mod(tile_id.x + tile_id.y, 2.0);

    float q = noise2d(floor_xy * 2.4);
    float vein = exp(-abs(q - 0.50) * 18.0);

    /* Warm honed stone & slate checker magnified through the glass lens */
    vec3 tile_col = (checker > 0.5)
        ? mix(vec3(0.52, 0.46, 0.38), vec3(0.68, 0.60, 0.48), q)
        : mix(vec3(0.22, 0.28, 0.36), vec3(0.34, 0.42, 0.52), q);
    tile_col = mix(tile_col, vec3(0.86, 0.68, 0.32), vein * 0.45);

    /* Crisp dark grout seams & brass corner inlays magnified by the sphere */
    float corner_d = 1.0 - (c_dist.x + c_dist.y);
    if (corner_d < 0.06) {
        tile_col = vec3(0.88, 0.68, 0.30);
    } else if (min_edge < 0.032) {
        tile_col *= 0.14;
    } else if (min_edge < 0.085) {
        tile_col *= mix(0.55, 1.08, (min_edge - 0.032) / 0.053);
    }

    /* Sunlit refractive caustic hotspot on the floor directly under the glass lens */
    vec2 caustic_center = center_xy - L.xy * (radius * 0.45);
    float d_caustic = length(floor_xy - caustic_center) / (radius * 0.85);
    float caustic = exp(-d_caustic * d_caustic * 2.8) * 1.45;
    float shadow_ring = smoothstep(radius * 0.25, radius * 1.05, length(floor_xy - center_xy));

    return tile_col * (0.45 + 0.55 * shadow_ring + caustic * vec3(1.25, 1.05, 0.78));
}

void main() {
    vec3 ro = u_camera_pos_time.xyz;
    vec3 rd = normalize(v_world_pos - ro);
    vec3 center = u_marble_pos_radius.xyz;
    float radius = u_marble_pos_radius.w;

    vec3 oc = ro - center;
    float b = dot(oc, rd);
    float c = dot(oc, oc) - radius * radius;
    float h = b * b - c;
    if (h < 0.0) discard;

    float sqrt_h = sqrt(h);
    float t_near = -b - sqrt_h;
    float t_far  = -b + sqrt_h;
    if (t_near < 0.0) discard;

    vec3 hit_pos = ro + rd * t_near;
    vec3 N = normalize((hit_pos - center) / radius);
    vec3 V = -rd;
    vec3 L = normalize(u_light_dir_speed.xyz);

    vec4 clip = u_view_proj * vec4(hit_pos, 1.0);
    gl_FragDepth = clip.z / clip.w;

    /* 1. Crown-Glass Fresnel & Chromatic Dispersion */
    float NdotV = clamp(dot(N, V), 0.0, 1.0);
    vec3 F0 = vec3(0.043);
    vec3 F = F0 + (1.0 - F0) * pow(1.0 - NdotV, 5.0);

    /* 2. True Two-Surface Optical Refraction of the Course Beneath the Marble */
    vec3 R_in_r = refract(rd, N, 1.0 / 1.505);
    vec3 R_in_g = refract(rd, N, 1.0 / 1.520);
    vec3 R_in_b = refract(rd, N, 1.0 / 1.535);

    float chord = max(t_far - t_near, 0.01);
    vec3 exit_pos = hit_pos + R_in_g * chord;
    vec3 N_back = normalize((exit_pos - center) / radius);

    vec3 R_out_r = refract(R_in_r, -N_back, 1.35);
    vec3 R_out_g = refract(R_in_g, -N_back, 1.37);
    vec3 R_out_b = refract(R_in_b, -N_back, 1.39);
    if (length(R_out_g) < 0.01) R_out_g = R_in_g;
    if (length(R_out_r) < 0.01) R_out_r = R_in_r;
    if (length(R_out_b) < 0.01) R_out_b = R_in_b;

    float floor_z = center.z - radius;
    float t_floor_r = max(0.05, (floor_z - exit_pos.z) / min(R_out_r.z, -0.22));
    float t_floor_g = max(0.05, (floor_z - exit_pos.z) / min(R_out_g.z, -0.22));
    float t_floor_b = max(0.05, (floor_z - exit_pos.z) / min(R_out_b.z, -0.22));

    vec2 fp_r = exit_pos.xy + R_out_r.xy * min(t_floor_r, radius * 4.0);
    vec2 fp_g = exit_pos.xy + R_out_g.xy * min(t_floor_g, radius * 4.0);
    vec2 fp_b = exit_pos.xy + R_out_b.xy * min(t_floor_b, radius * 4.0);

    vec3 refracted_bg;
    refracted_bg.r = eval_refracted_course_floor(fp_r, center.xy, radius, L).r;
    refracted_bg.g = eval_refracted_course_floor(fp_g, center.xy, radius, L).g;
    refracted_bg.b = eval_refracted_course_floor(fp_b, center.xy, radius, L).b;

    /* Optical Beer-Lambert clear crystal glass tint (slight aquamarine-emerald edge absorption) */
    float path_len = chord / (2.0 * radius);
    vec3 glass_transmittance = exp(-vec3(0.42, 0.14, 0.08) * path_len * 1.35);
    refracted_bg *= glass_transmittance;

    /* 3. High-Contrast 3D Rolling Cat's-Eye Venetian Ribbon Core (Quaternion-Driven) */
    vec3 ribbon_color = vec3(0.0);
    float ribbon_opacity = 0.0;
    const int STEPS = 10;
    for (int i = 0; i < STEPS; ++i) {
        float frac_t = (float(i) + 0.5) / float(STEPS);
        vec3 sample_world = hit_pos + R_in_g * (frac_t * chord);
        vec3 local_p = (sample_world - center) / radius;
        float r_local = length(local_p);

        /* Keep outer 32% of sphere 100% crystal-clear glass so refraction & rotation read unmistakably */
        if (r_local > 0.70) continue;

        vec3 m = quat_rotate_inv(u_marble_quat, local_p);

        /* Twisted 3-blade Venetian Cat's-Eye core */
        float twist = m.z * 4.6;
        float cs = cos(twist);
        float sn = sin(twist);
        vec2 rxy = vec2(m.x * cs - m.y * sn, m.x * sn + m.y * cs);

        /* Blade 1: Cobalt-Sapphire & Gold-Leaf Ribbon */
        float blade1_d = abs(rxy.y - 0.10 * sin(m.z * 5.0));
        float blade1_w = smoothstep(0.68, 0.10, r_local) * 0.13;
        float blade1 = 1.0 - smoothstep(blade1_w * 0.35, blade1_w, blade1_d);

        /* Blade 2: Orthogonal Crimson-Gold & Ivory Ribbon (makes 3D rolling unmistakable!) */
        float blade2_d = abs(rxy.x + 0.10 * cos(m.z * 5.0));
        float blade2_w = smoothstep(0.64, 0.08, r_local) * 0.11;
        float blade2 = (1.0 - smoothstep(blade2_w * 0.35, blade2_w, blade2_d)) * step(abs(rxy.y), 0.38);

        if (blade1 > 0.01 || blade2 > 0.01) {
            vec3 b_norm = normalize(vec3(
                blade2 * sign(rxy.x) * cs - blade1 * sign(rxy.y) * sn,
                blade2 * sign(rxy.x) * sn + blade1 * sign(rxy.y) * cs,
                0.35
            ));
            float b_lit = 0.35 + 0.65 * abs(dot(b_norm, L));
            float b_spec = pow(max(dot(reflect(-L, b_norm), V), 0.0), 24.0);

            /* Gold-leaf edge trim along the ribbon blades */
            float gold_edge1 = smoothstep(0.45, 0.72, abs(rxy.x) / max(0.01, sqrt(max(0.0, 0.48 - m.z * m.z))));
            vec3 c1 = mix(vec3(0.04, 0.32, 0.88), vec3(0.96, 0.76, 0.28), gold_edge1);
            vec3 c2 = mix(vec3(0.86, 0.18, 0.14), vec3(0.98, 0.88, 0.62), smoothstep(0.25, 0.50, abs(m.z)));

            vec3 step_col = (c1 * blade1 + c2 * blade2) * b_lit + vec3(1.25, 0.98, 0.55) * b_spec * 0.85;
            float step_alpha = clamp((blade1 + blade2) * 0.38, 0.0, 0.85);

            ribbon_color += step_col * step_alpha * (1.0 - ribbon_opacity);
            ribbon_opacity += step_alpha * (1.0 - ribbon_opacity);
        }
    }

    /* Internal back-wall focal caustic reflection inside bottom hemisphere of the glass */
    float internal_caustic = pow(max(dot(-N_back, L), 0.0), 7.0) * (1.0 - NdotV * 0.5) * 0.75;
    vec3 interior = mix(refracted_bg, ribbon_color / max(ribbon_opacity, 0.001), ribbon_opacity) +
                    vec3(0.95, 0.84, 0.58) * internal_caustic;

    /* 4. Exterior Polished Glass Reflections & Dual-Lobe Sun Specular */
    vec3 R_out = reflect(-V, N);
    vec3 env_refl = eval_courtyard_env(R_out, 0.015);
    vec3 H = normalize(V + L);
    float NdotH = max(dot(N, H), 0.0);
    float sun_spec = pow(NdotH, 320.0) * 8.5 + pow(NdotH, 48.0) * 0.45;

    /* Secondary internal back-surface reflection highlight */
    vec3 R_back = reflect(R_in_g, -N_back);
    float back_spec = pow(max(dot(R_back, L), 0.0), 64.0) * 1.15 * (1.0 - ribbon_opacity);

    vec3 final_hdr = interior * (1.0 - F) + env_refl * F +
                     vec3(1.0, 0.97, 0.90) * sun_spec +
                     vec3(0.85, 0.92, 1.00) * back_spec;

    out_hdr = vec4(final_hdr, 1.0);
}
