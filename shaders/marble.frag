#version 450

layout(location = 0) in vec3 v_world_pos;

layout(location = 0) out vec4 out_hdr;

layout(set = 3, binding = 0) uniform MarbleFragUBO {
    mat4 u_view_proj;
    vec4 u_camera_pos_time;
    vec4 u_marble_pos_radius; /* xyz: center, w: +radius for Hero Blue Glass Marble, -radius for Black Steelie */
    vec4 u_marble_quat;       /* xyzw: quaternion for Hero Marble, rgb: floor_seg_color for Steelie */
    vec4 u_light_dir_speed;
};

const float PI = 3.14159265359;

vec3 quat_rotate_inv(vec4 q, vec3 v) {
    vec3 u = -q.xyz;
    float s = q.w;
    return 2.0 * dot(u, v) * u + (s * s - dot(u, u)) * v + 2.0 * s * cross(u, v);
}

vec3 quat_rotate(vec4 q, vec3 v) {
    vec3 u = q.xyz;
    float s = q.w;
    return 2.0 * dot(u, v) * u + (s * s - dot(u, u)) * v + 2.0 * s * cross(u, v);
}

/* Evaluates the Dark Gloss Checker & Glowing Tron Grid floor beneath the sphere (for refraction & reflection) */
vec3 eval_tron_floor(vec2 floor_xy, vec3 seg_col) {
    vec2 tuv = fract(floor_xy);
    vec2 c_dist = abs(tuv - 0.5);
    float min_edge = 0.5 - max(c_dist.x, c_dist.y);
    vec2 tile_id = floor(floor_xy);
    float checker = mod(tile_id.x + tile_id.y, 2.0);
    const float gap = 0.038;

    if (min_edge < gap) {
        return seg_col * 3.4;
    }
    vec3 panel = (checker < 0.5)
        ? (seg_col * 0.05 + vec3(0.003) + seg_col * 0.015)
        : (seg_col * 0.26 + vec3(0.006) + seg_col * 0.055);
    float spill = exp(-(min_edge - gap) * 10.0);
    return panel + seg_col * spill * 0.45;
}

vec3 eval_space_env(vec3 R, vec3 L) {
    vec3 sky = mix(vec3(0.008, 0.012, 0.045), vec3(0.04, 0.14, 0.28), clamp(R.z * 0.5 + 0.5, 0.0, 1.0));
    float sun_spec = pow(max(dot(R, L), 0.0), 180.0) * 6.5;
    return sky + vec3(0.92, 0.94, 1.0) * sun_spec;
}

/* Signed distance to a 2D 5-pointed star (for Dizzy orbiting Tron neon stars) */
float sd_star5(vec2 p, float r, float rf) {
    const vec2 k1 = vec2(0.809016994375, -0.587785252292);
    const vec2 k2 = vec2(-k1.x, k1.y);
    p.x = abs(p.x);
    p -= 2.0 * max(dot(k1, p), 0.0) * k1;
    p -= 2.0 * max(dot(k2, p), 0.0) * k2;
    p.x = abs(p.x);
    p.y -= r;
    vec2 ba = rf * vec2(-k1.y, k1.x) - vec2(0.0, 1.0);
    float h = clamp(dot(p, ba) / dot(ba, ba), 0.0, r);
    return length(p - ba * h) * sign(p.y * ba.x - p.x * ba.y);
}

void main() {
    vec3 ro = u_camera_pos_time.xyz;
    vec3 rd = normalize(v_world_pos - ro);
    vec3 center = u_marble_pos_radius.xyz;
    float raw_w = u_marble_pos_radius.w;
    bool is_dizzy_star = (raw_w < 0.0 && raw_w >= -0.45);
    bool is_steelie    = (raw_w < -0.45 && raw_w > -1.5);
    bool is_shard      = (raw_w <= -1.5);
    float radius = is_shard ? (abs(raw_w) - 2.0) : abs(raw_w);

    if (is_dizzy_star) {
        /*
         * Dizzy Orbiting 5-Pointed Tron Neon Star (18:44 backlog item 3):
         * Billboard plane intersection + 2D 5-pointed star SDF with glowing neon core
         */
        vec3 cam_dir = normalize(ro - center);
        float denom = dot(rd, -cam_dir);
        if (abs(denom) < 0.001) discard;
        float t_plane = dot(center - ro, -cam_dir) / denom;
        if (t_plane <= 0.0) discard;
        vec3 p_hit = ro + rd * t_plane;
        vec3 rel = (p_hit - center) / radius;
        if (length(rel) > 1.05) discard;

        vec3 right_v = normalize(vec3(1.0, -1.0, 0.0));
        vec3 up_v    = normalize(cross(right_v, -cam_dir));
        vec2 uv = vec2(dot(rel, right_v), dot(rel, up_v));
        float spin = u_marble_quat.x;
        float cs = cos(spin), sn = sin(spin);
        uv = vec2(uv.x * cs - uv.y * sn, uv.x * sn + uv.y * cs);

        float d_star = sd_star5(uv, 0.78, 0.44);
        if (d_star > 0.14) discard;

        vec4 clip_s = u_view_proj * vec4(p_hit, 1.0);
        gl_FragDepth = clip_s.z / clip_s.w;

        vec3 star_tint = u_marble_quat.yzw;
        float core = 1.0 - smoothstep(-0.18, 0.04, d_star);
        float rim  = 1.0 - smoothstep(0.0, 0.14, abs(d_star));
        vec3 star_hdr = mix(star_tint * 4.2, vec3(1.0, 0.98, 0.92) * 6.5, core * 0.75) * max(core, rim * 0.85);
        out_hdr = vec4(star_hdr, 1.0);
        return;
    }

    if (is_shard) {
        /*
         * Shatter Faceted Blue Glass Crystal Shard (18:44 backlog item 4):
         * Ray-convex-polyhedron intersection in quaternion-rotated shard space
         */
        vec3 L = normalize(u_light_dir_speed.xyz);
        vec3 ro_l = quat_rotate_inv(u_marble_quat, (ro - center) / radius);
        vec3 rd_l = quat_rotate_inv(u_marble_quat, rd);

        const vec3 planes[6] = vec3[6](
            normalize(vec3( 0.85,  0.35,  0.40)),
            normalize(vec3(-0.85,  0.35,  0.40)),
            normalize(vec3( 0.00, -0.92,  0.38)),
            normalize(vec3( 0.45,  0.45, -0.77)),
            normalize(vec3(-0.45,  0.45, -0.77)),
            normalize(vec3( 0.00, -0.35, -0.93))
        );
        const float dists[6] = float[6](0.58, 0.58, 0.55, 0.62, 0.62, 0.54);

        float t0 = 0.0;
        float t1 = 100.0;
        vec3 n_enter = vec3(0.0, 0.0, 1.0);
        for (int i = 0; i < 6; ++i) {
            float numer = dists[i] - dot(planes[i], ro_l);
            float denom = dot(planes[i], rd_l);
            if (abs(denom) < 0.0001) {
                if (numer < 0.0) discard;
            } else {
                float t = numer / denom;
                if (denom < 0.0) {
                    if (t > t0) {
                        t0 = t;
                        n_enter = planes[i];
                    }
                } else {
                    if (t < t1) t1 = t;
                }
            }
        }
        if (t0 >= t1 || t1 <= 0.0) discard;

        vec3 hit_local = ro_l + rd_l * t0;
        vec3 hit_world = center + quat_rotate(u_marble_quat, hit_local) * radius;
        vec3 N_w = normalize(quat_rotate(u_marble_quat, n_enter));
        vec3 V = -rd;

        vec4 clip_sh = u_view_proj * vec4(hit_world, 1.0);
        gl_FragDepth = clip_sh.z / clip_sh.w;

        /* Edge proximity glow on crystal fracture seams */
        float min_edge_d = 1.0;
        for (int i = 0; i < 6; ++i) {
            float d_p = abs(dists[i] - dot(planes[i], hit_local));
            if (d_p > 0.002) min_edge_d = min(min_edge_d, d_p);
        }
        float edge_glow = 1.0 - smoothstep(0.02, 0.14, min_edge_d);

        float NdotV = clamp(dot(N_w, V), 0.0, 1.0);
        float F_sh = 0.08 + 0.92 * pow(1.0 - NdotV, 4.0);
        vec3 H = normalize(V + L);
        float spec = pow(max(dot(N_w, H), 0.0), 140.0) * 5.5;
        vec3 shard_col = vec3(0.04, 0.28, 1.0) * (0.65 + 0.85 * max(dot(N_w, L), 0.0)) +
                         vec3(0.20, 0.78, 1.0) * (edge_glow * 3.8 + F_sh * 1.4) +
                         vec3(0.95, 0.98, 1.0) * spec;
        out_hdr = vec4(shard_col, 1.0);
        return;
    }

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

    float floor_z = center.z - radius;
    /* Default floor color under sphere on the yellow/amber deck (16..25, 0..8) or active surface */
    vec3 floor_seg_col = vec3(0.84, 0.42, 0.06);

    if (is_steelie) {
        /*
         * Black Steelie (space.py lines 144-147):
         * base = (.03, .03, .035), roughness = .07, metallic = 1.0
         * Reflects the glowing yellow Tron grid lines on its bottom hemisphere
         */
        vec3 R_out = reflect(-V, N);
        float NdotV = clamp(dot(N, V), 0.0, 1.0);
        vec3 F0 = vec3(0.045, 0.045, 0.052);
        vec3 F = F0 + (vec3(0.38) - F0) * pow(1.0 - NdotV, 4.0);

        vec3 refl_col = eval_space_env(R_out, L);
        if (R_out.z < -0.05) {
            float t_fl = (floor_z - hit_pos.z) / R_out.z;
            if (t_fl > 0.0 && t_fl < radius * 6.0) {
                vec2 fp = hit_pos.xy + R_out.xy * t_fl;
                vec3 fl_c = eval_tron_floor(fp, floor_seg_col);
                float fade = exp(-t_fl * 0.45);
                refl_col = mix(refl_col, fl_c, fade);
            }
        }

        vec3 H = normalize(V + L);
        float NdotH = max(dot(N, H), 0.0);
        float NdotL = max(dot(N, L), 0.0);
        float spec = pow(NdotH, 96.0) * 1.85 * NdotL;
        vec3 base_diff = vec3(0.012, 0.014, 0.020) * (0.3 + 0.7 * NdotL);
        vec3 rim_light = mix(floor_seg_col, vec3(1.0, 0.25, 0.48), 0.35) * pow(1.0 - NdotV, 5.2) * 0.68;

        out_hdr = vec4(base_diff + refl_col * F + vec3(0.92, 0.94, 1.0) * spec + rim_light, 1.0);
        return;
    }

    /*
     * Hero Blue Glass Marble with Double-Helix Glowing Ribbon Core (space.py lines 131-143):
     * IOR = 1.50, Volume Absorption color = (.03, .25, .95), density = 2.4
     * Core ribbon: 2 strands, rr = 0.34 * R * sqrt(sin(t * pi)), q = base + t * 3.4, w = 0.07 * R
     */
    float NdotV = clamp(dot(N, V), 0.0, 1.0);
    vec3 F0 = vec3(0.04);
    vec3 F = F0 + (1.0 - F0) * pow(1.0 - NdotV, 5.0);

    vec3 R_in = refract(rd, N, 1.0 / 1.50);
    float chord = max(t_far - t_near, 0.01);
    vec3 exit_pos = hit_pos + R_in * chord;
    vec3 N_back = normalize((exit_pos - center) / radius);
    vec3 R_exit = refract(R_in, -N_back, 1.35);
    if (length(R_exit) < 0.01) R_exit = R_in;

    float t_floor = max(0.05, (floor_z - exit_pos.z) / min(R_exit.z, -0.22));
    vec2 fp = exit_pos.xy + R_exit.xy * min(t_floor, radius * 3.2);
    vec3 refracted_floor = eval_tron_floor(fp, floor_seg_col);

    /* Beer-Lambert Blue Glass Volume Absorption (color = (.03, .25, .95), density = 2.4)
     * Soften floor-grid refraction inside the sphere so the body reads as pure deep sapphire glass
     * without busy streaks competing with the internal double-helix core.
     */
    float floor_lum = dot(refracted_floor, vec3(0.28, 0.52, 0.20));
    float bottom_focus = pow(clamp(-R_in.z, 0.0, 1.0), 1.8);
    vec3 sapphire_refract = mix(vec3(0.02, 0.15, 0.85),
                                mix(refracted_floor * vec3(0.05, 0.24, 0.95),
                                    vec3(0.07, 0.36, 1.0) * floor_lum, 0.82),
                                0.34 * bottom_focus);
    vec3 glass_bg = sapphire_refract * exp(-0.62 * (chord / (2.0 * radius))) +
                    vec3(0.018, 0.19, 0.94) * (0.36 + 0.26 * pow(NdotV, 1.5));

    /* Ray-intersect the 2-strand Double-Helix Ribbon Core inside the sphere (space.py lines 135-143)
     * Exact zero-crossing interpolation across the ruled helicoid surface eliminates ray-march dots
     * and produces a smooth, continuous S-curved glowing cyan ribbon.
     */
    vec3 ribbon_accum = vec3(0.0);
    float ribbon_alpha = 0.0;
    const int STEPS = 16;
    vec3 prev_m = vec3(0.0);
    vec2 prev_f = vec2(0.0);
    bool prev_valid = false;

    for (int i = 0; i <= STEPS; ++i) {
        float frac_t = float(i) / float(STEPS);
        vec3 sample_world = hit_pos + R_in * (frac_t * chord);
        vec3 local_p = (sample_world - center) / radius;
        vec3 m = quat_rotate_inv(u_marble_quat, local_p);
        float t_rib = m.z / 1.3 + 0.5;
        bool curr_valid = (t_rib > 0.03 && t_rib < 0.97 && length(local_p) <= 0.72);

        vec2 curr_f = vec2(0.0);
        if (curr_valid) {
            float env_t = sin(t_rib * PI);
            float rr = 0.34 * sqrt(max(0.0, env_t));
            for (int j = 0; j < 2; ++j) {
                float q_ang = float(j) * PI + t_rib * 3.4;
                vec2 normal2d = vec2(cos(q_ang), sin(q_ang));
                vec2 h_center = normal2d * rr;
                curr_f[j] = dot(m.xy - h_center, normal2d);
            }
        }

        if (prev_valid && curr_valid) {
            for (int j = 0; j < 2; ++j) {
                float f0 = prev_f[j];
                float f1 = curr_f[j];
                /* Check for exact surface crossing or close grazing approach */
                if (f0 * f1 <= 0.0 || min(abs(f0), abs(f1)) < 0.032) {
                    float denom = f0 - f1;
                    float alpha = (abs(denom) > 1e-5) ? clamp(f0 / denom, 0.0, 1.0) : 0.5;
                    vec3 m_hit = mix(prev_m, m, alpha);
                    float t_h = m_hit.z / 1.3 + 0.5;
                    float env_h = sin(clamp(t_h, 0.0, 1.0) * PI);
                    float rr_h = 0.34 * sqrt(max(0.0, env_h));
                    float q_h = float(j) * PI + t_h * 3.4;
                    vec2 n2d = vec2(cos(q_h), sin(q_h));
                    vec2 t2d = vec2(-sin(q_h), cos(q_h));
                    vec2 delta = m_hit.xy - n2d * rr_h;
                    float along_w = abs(dot(delta, t2d));
                    float norm_d  = abs(dot(delta, n2d));

                    float w_mask = 1.0 - smoothstep(0.036, 0.068, along_w);
                    float n_mask = 1.0 - smoothstep(0.008, 0.032, norm_d);
                    float hit_rib = w_mask * n_mask * smoothstep(0.03, 0.14, env_h);
                    if (hit_rib > 0.01) {
                        float core_hot = (1.0 - smoothstep(0.0, 0.026, along_w)) *
                                         (1.0 - smoothstep(0.0, 0.014, norm_d));
                        vec3 rib_col = mix(vec3(0.18, 0.62, 1.0) * 3.0,
                                           vec3(0.75, 0.94, 1.0) * 4.2,
                                           core_hot);
                        float step_a = hit_rib * 0.72;
                        ribbon_accum += rib_col * step_a * (1.0 - ribbon_alpha);
                        ribbon_alpha += step_a * (1.0 - ribbon_alpha);
                    }
                }
            }
        }

        prev_m = m;
        prev_f = curr_f;
        prev_valid = curr_valid;
    }

    vec3 interior = mix(glass_bg, ribbon_accum / max(ribbon_alpha, 0.001), ribbon_alpha) +
                    ribbon_accum * 0.25;

    /* Exterior Glass Reflections & Crisp Sun Highlight */
    vec3 R_out = reflect(-V, N);
    vec3 env_refl = eval_space_env(R_out, L);
    if (R_out.z < -0.05) {
        float t_fl = (floor_z - hit_pos.z) / R_out.z;
        if (t_fl > 0.0 && t_fl < radius * 4.5) {
            vec2 fp_r = hit_pos.xy + R_out.xy * t_fl;
            env_refl = mix(env_refl, eval_tron_floor(fp_r, floor_seg_col), exp(-t_fl * 0.65) * 0.45);
        }
    }

    vec3 H = normalize(V + L);
    float NdotH = max(dot(N, H), 0.0);
    float spec_coat = pow(NdotH, 280.0) * 6.5 + pow(NdotH, 42.0) * 0.35;

    vec3 final_hdr = interior * (1.0 - F) + env_refl * F +
                     vec3(0.95, 0.98, 1.0) * spec_coat +
                     vec3(0.15, 0.55, 1.0) * pow(1.0 - NdotV, 3.8) * 0.75;

    out_hdr = vec4(final_hdr, 1.0);
}
