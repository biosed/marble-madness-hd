#version 450

layout(location = 0) in vec3 v_world_pos;

layout(location = 0) out vec4 out_hdr;

layout(set = 3, binding = 0) uniform MarbleFragUBO {
    mat4 u_view_proj;
    vec4 u_camera_pos_time;
    vec4 u_marble_pos_radius; /* xyz: center, w: +radius for Hero Blue Glass Marble, -radius for Black Steelie */
    vec4 u_shape_scale;       /* xyz: transient non-uniform impact squash */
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

bool ray_ellipsoid(vec3 ro, vec3 rd, vec3 center, vec3 radii,
                   out float t_hit, out vec3 hit_pos, out vec3 hit_normal) {
    vec3 o = (ro - center) / radii;
    vec3 d = rd / radii;
    float a = dot(d, d);
    float b = dot(o, d);
    float c = dot(o, o) - 1.0;
    float h = b * b - a * c;
    if (h < 0.0 || a <= 0.000001) return false;
    float root = sqrt(h);
    float near_t = (-b - root) / a;
    float far_t = (-b + root) / a;
    t_hit = (near_t > 0.0) ? near_t : far_t;
    if (t_hit <= 0.0) return false;
    hit_pos = ro + rd * t_hit;
    vec3 local = (hit_pos - center) / radii;
    hit_normal = normalize(local / radii);
    return true;
}

void main() {
    vec3 ro = u_camera_pos_time.xyz;
    vec3 rd = normalize(v_world_pos - ro);
    vec3 center = u_marble_pos_radius.xyz;
    float raw_w = u_marble_pos_radius.w;
    bool is_dizzy_sprite = (raw_w < 0.0 && raw_w >= -0.45);
    bool is_steelie      = (raw_w < -0.45 && raw_w > -1.5) ||
                           (raw_w <= -10.0 && raw_w > -12.0);
    bool is_finish_star  = (raw_w <= -1.5 && raw_w > -2.0);
    bool is_shard      = (raw_w <= -2.0 && raw_w > -4.0);
    bool is_muncher    = (raw_w <= -4.0 && raw_w > -6.0);
    bool is_acid       = (raw_w <= -6.0 && raw_w > -8.0);
    bool is_popup      = (raw_w <= -8.0 && raw_w > -10.0);
    float radius = abs(raw_w);
    if (is_finish_star) radius -= 1.5;
    if (is_shard) radius -= 2.0;
    if (is_muncher) radius -= 4.0;
    if (is_acid) radius -= 6.0;
    if (is_popup) radius -= 8.0;
    if (raw_w <= -10.0 && raw_w > -12.0) radius -= 10.0;

    if (is_dizzy_sprite || is_finish_star) {
        /*
         * Camera-facing analytic sprites.  Finish stars keep the celebratory
         * five-point silhouette; the arcade stun uses only short streaks and
         * pin sparks packed close to the marble.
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
        float spin = abs(u_marble_quat.x);
        float cs = cos(spin), sn = sin(spin);
        uv = vec2(uv.x * cs - uv.y * sn, uv.x * sn + uv.y * cs);

        float shape_distance;
        if (is_finish_star) {
            shape_distance = sd_star5(uv, 0.78, 0.44);
        } else if (u_marble_quat.x < 0.0) {
            shape_distance = length(uv) - 0.20;
        } else {
            shape_distance = length(vec2(max(abs(uv.x) - 0.58, 0.0), uv.y)) - 0.085;
        }
        if (shape_distance > 0.14) discard;

        vec4 clip_s = u_view_proj * vec4(p_hit, 1.0);
        gl_FragDepth = clip_s.z / clip_s.w;

        vec3 star_tint = u_marble_quat.yzw;
        float core = 1.0 - smoothstep(-0.16, 0.025, shape_distance);
        float rim  = 1.0 - smoothstep(0.0, 0.14, abs(shape_distance));
        float intensity = is_finish_star ? 4.2 : 2.7;
        vec3 sprite_hdr = mix(star_tint * intensity,
                              vec3(1.0, 0.98, 0.90) * (intensity + 1.6),
                              core * 0.68) * max(core, rim * 0.72);
        out_hdr = vec4(sprite_hdr, 1.0);
        return;
    }

    if (is_muncher || is_acid || is_popup) {
        float phase_t = clamp(u_marble_quat.z, 0.0, 1.0);
        int phase = int(floor(u_marble_quat.w + 0.5));
        vec3 radii = vec3(radius);
        if (is_muncher) radii.z *= 0.90;
        if (is_acid) radii.z *= 0.32;
        if (is_popup) radii.z *= 0.86;

        float t_actor;
        vec3 hit_actor;
        vec3 N_actor;
        if (!ray_ellipsoid(ro, rd, center, radii,
                           t_actor, hit_actor, N_actor)) {
            discard;
        }
        vec4 clip_actor = u_view_proj * vec4(hit_actor, 1.0);
        gl_FragDepth = clip_actor.z / clip_actor.w;

        vec3 V_actor = -rd;
        vec3 L_actor = normalize(u_light_dir_speed.xyz);
        vec3 H_actor = normalize(V_actor + L_actor);
        float NdotL_actor = max(dot(N_actor, L_actor), 0.0);
        float NdotV_actor = max(dot(N_actor, V_actor), 0.0);
        float spec_actor = pow(max(dot(N_actor, H_actor), 0.0),
                               is_acid ? 72.0 : 150.0);
        float rim_actor = pow(1.0 - NdotV_actor, is_acid ? 2.2 : 4.2);
        vec3 actor_color = vec3(0.0);

        if (is_muncher) {
            /* Obsidian biomechanical tube-maw with a phase-driven iris and teeth. */
            vec2 facing_xy = u_marble_quat.xy;
            float facing_len = length(facing_xy);
            if (facing_len < 0.001) facing_xy = vec2(0.0, 1.0);
            else facing_xy /= facing_len;
            vec3 facing = normalize(vec3(facing_xy, 0.12));
            vec3 right_axis = normalize(vec3(-facing.y, facing.x, 0.0));
            vec3 up_axis = normalize(cross(right_axis, facing));
            float front = dot(N_actor, facing);
            vec2 mouth_uv = vec2(dot(N_actor, right_axis),
                                 dot(N_actor, up_axis));
            float mouth_r = length(mouth_uv);
            float mouth_angle = atan(mouth_uv.y, mouth_uv.x);
            float opening = 0.14;
            if (phase == 1) opening = mix(0.20, 1.0, phase_t);
            else if (phase == 2 || phase == 4) opening = 1.0;
            else if (phase == 3) opening = 1.0 - 0.72 * phase_t;
            float aperture = mix(0.25, 0.52, opening);
            float front_mask = smoothstep(0.18, 0.62, front);
            float mouth_mask = (1.0 - smoothstep(aperture - 0.055,
                                                  aperture + 0.035,
                                                  mouth_r)) * front_mask;
            float iris_ring = exp(-pow((mouth_r - aperture) / 0.055, 2.0)) *
                              front_mask;
            float tooth_ring = exp(-pow((mouth_r - aperture * 0.76) / 0.060, 2.0));
            float teeth = pow(max(cos(mouth_angle * 6.0), 0.0), 11.0) *
                          tooth_ring * front_mask;
            float rib = 0.5 + 0.5 * sin(mouth_angle * 8.0 +
                                        N_actor.z * 11.0 -
                                        u_camera_pos_time.w * 1.8);
            vec3 shell = mix(vec3(0.010, 0.014, 0.022),
                             vec3(0.045, 0.085, 0.095), rib * 0.46);
            vec3 throat = mix(vec3(0.02, 0.24, 0.19),
                              vec3(0.85, 0.02, 0.28), opening);
            actor_color = shell * (0.20 + 0.80 * NdotL_actor) +
                          vec3(0.75, 0.92, 1.0) * spec_actor * 2.4 +
                          mix(vec3(0.08, 1.00, 0.82),
                              vec3(1.00, 0.10, 0.48), opening) *
                              (iris_ring * 3.4 + rim_actor * 0.30) +
                          vec3(1.0, 0.82, 0.38) * teeth * 3.2;
            actor_color = mix(actor_color,
                              throat * (0.22 + 4.2 *
                              (1.0 - mouth_r / max(aperture, 0.001))),
                              mouth_mask * 0.92);
        } else if (is_acid) {
            /* Luminous living acid: low viscous ellipsoid, turbulent skin, hot rim. */
            vec3 local = (hit_actor - center) / radii;
            float wave = 0.5 + 0.5 * sin((local.x + local.y * 0.73) * 15.0 +
                                         u_camera_pos_time.w * 5.2 +
                                         phase_t * 9.0);
            float cells = 0.5 + 0.5 * sin(local.x * 19.0 - local.y * 17.0 +
                                          u_camera_pos_time.w * 2.6);
            float dissolve = (phase == 5) ? phase_t : 0.0;
            vec3 acid_base = mix(vec3(0.005, 0.13, 0.045),
                                 vec3(0.015, 0.30, 0.42),
                                 0.35 * phase_t + 0.25 * cells);
            vec3 acid_hot = mix(vec3(0.16, 1.00, 0.42),
                                vec3(0.12, 0.82, 1.00),
                                clamp(phase_t + dissolve * 0.35, 0.0, 1.0));
            actor_color = acid_base * (0.35 + 0.65 * NdotL_actor) +
                          acid_hot * (0.28 + 0.70 * wave +
                                      rim_actor * 2.2 + spec_actor * 1.8);
        } else {
            /* Mechanical piston creature: segmented gunmetal cap with armed seams. */
            vec3 local = (hit_actor - center) / radii;
            float angle = atan(local.y, local.x);
            float panels = pow(abs(cos(angle * 4.0)), 18.0);
            float equator = exp(-pow(local.z / 0.12, 2.0));
            float armed = (phase == 1) ? phase_t :
                          ((phase == 6) ? 1.0 :
                          ((phase == 3) ? (1.0 - phase_t) : 0.10));
            vec3 metal = mix(vec3(0.012, 0.016, 0.024),
                             vec3(0.08, 0.095, 0.12),
                             0.25 + panels * 0.35);
            vec3 warning = mix(vec3(1.00, 0.56, 0.05),
                               vec3(1.00, 0.08, 0.36), armed);
            actor_color = metal * (0.25 + 0.75 * NdotL_actor) +
                          vec3(0.90, 0.96, 1.00) * spec_actor * 2.6 +
                          warning * (equator * (0.55 + armed * 3.2) +
                                     panels * armed * 0.38 +
                                     rim_actor * (0.12 + armed * 0.42));
        }

        out_hdr = vec4(actor_color, 1.0);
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
        float t1 = 1000000.0;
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

    vec3 sphere_radii = vec3(radius) * u_shape_scale.xyz;
    vec3 oc = (ro - center) / sphere_radii;
    vec3 scaled_rd = rd / sphere_radii;
    float a = dot(scaled_rd, scaled_rd);
    float b = dot(oc, scaled_rd);
    float c = dot(oc, oc) - 1.0;
    float h = b * b - a * c;
    if (h < 0.0) discard;

    float sqrt_h = sqrt(h);
    float t_near = (-b - sqrt_h) / a;
    float t_far  = (-b + sqrt_h) / a;
    if (t_near < 0.0) discard;

    vec3 hit_pos = ro + rd * t_near;
    vec3 N = normalize((hit_pos - center) / (sphere_radii * sphere_radii));
    vec3 V = -rd;
    vec3 L = normalize(u_light_dir_speed.xyz);

    /*
     * Narrowly bounded arcade sprite-over-terrain depth presentation bias:
     * Shift depth testing of the hero marble / Steelie slightly toward the
     * camera along the view ray by min(0.40 * radius, 0.062m) (0.062m for
     * both R=0.155m and legacy/Steelie R=0.72m) so 0.00-0.15-cell step/rim
     * grazing contacts (cstep max 0.0554m, ccorn 0.0000m) clear cleanly while
     * far-side rails, low lips, pyramids, and bridges continue to occlude.
     */
    float depth_bias = (raw_w > 0.0 || is_steelie)
                           ? min(radius * 0.40, 0.062)
                           : 0.0;
    vec3 depth_pos = hit_pos - rd * min(depth_bias, t_near * 0.5);
    vec4 clip = u_view_proj * vec4(depth_pos, 1.0);
    gl_FragDepth = clip.z / clip.w;

    float floor_z = center.z - sphere_radii.z;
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
    vec3 N_back = normalize((exit_pos - center) / (sphere_radii * sphere_radii));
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
