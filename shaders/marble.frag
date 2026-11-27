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

bool ray_box(vec3 ro, vec3 rd, vec3 bmin, vec3 bmax, out float t0, out float t1) {
    vec3 inv = 1.0 / mix(rd, vec3(1e-6), lessThan(abs(rd), vec3(1e-6)));
    vec3 t_a = (bmin - ro) * inv;
    vec3 t_b = (bmax - ro) * inv;
    vec3 t_lo = min(t_a, t_b);
    vec3 t_hi = max(t_a, t_b);
    t0 = max(max(t_lo.x, t_lo.y), t_lo.z);
    t1 = min(min(t_hi.x, t_hi.y), t_hi.z);
    return t1 > max(t0, 0.0);
}

float sd_round_cone(vec3 p, float r1, float r2, float h) {
    vec2 q = vec2(length(p.xy), p.z);
    float b = (r1 - r2) / h;
    float a = sqrt(max(1.0 - b * b, 0.0001));
    float k = dot(q, vec2(-b, a));
    if (k < 0.0) return length(q) - r1;
    if (k > a * h) return length(q - vec2(0.0, h)) - r2;
    return dot(q, vec2(a, b)) - r1;
}

float sd_capsule(vec3 p, vec3 a, vec3 b, float r) {
    vec3 pa = p - a, ba = b - a;
    float h = clamp(dot(pa, ba) / max(dot(ba, ba), 1e-6), 0.0, 1.0);
    return length(pa - ba * h) - r;
}

float sd_box(vec3 p, vec3 b) {
    vec3 q = abs(p) - b;
    return length(max(q, 0.0)) + min(max(q.x, max(q.y, q.z)), 0.0);
}

vec2 sd_nes_muncher(vec3 q, float tallness, float width_s, float arch_y, float chomp) {
    /*
     * NES Marble Muncher: stacked emerald-green coiled spring worm with a chomping
     * front/underside jaw, crisp accordion folds, and fierce eyes on the upper ring.
     * Returns vec2(signed_distance, material_tag):
     *   0 = green coil, 1 = mouth cavity, 2 = teeth, 3 = eye sclera, 4 = pupil
     */
    float d_coils = 1e6;
    float d_groove = 1e6;
    for (int k = 0; k < 6; ++k) {
        float s = float(k) / 5.0;
        float zk = mix(0.16, tallness, s);
        float yk = arch_y * sin(s * PI * 0.85);
        if (k <= 1 && chomp > 0.01) {
            float jaw_w = (k == 0) ? 1.0 : 0.48;
            float lift = clamp(q.y - yk + 0.25, 0.0, 1.15);
            zk += chomp * jaw_w * 0.44 * lift;
        }
        float rk = width_s * mix(0.76, 0.54, s * s) * (1.0 + 0.08 * sin(s * PI));
        float tk = clamp(tallness * 0.095, 0.125, 0.195);
        vec2 dxy = q.xy - vec2(0.0, yk);
        float dr = length(vec2(length(dxy) - rk, q.z - zk)) - tk;
        d_groove = min(d_groove, abs(dr));
        d_coils = min(d_coils, dr);
    }

    float z_norm = clamp(q.z / max(tallness, 0.4), 0.0, 1.0);
    float r_core = width_s * mix(0.54, 0.36, z_norm);
    float core_y = arch_y * sin(z_norm * PI * 0.85);
    float d_core = length(q.xy - vec2(0.0, core_y)) - r_core;
    d_core = max(d_core, max(0.20 - q.z, q.z - tallness));

    float y_top = arch_y * sin(0.85 * PI);
    float d_crown = length((q - vec3(0.0, y_top, tallness + 0.04)) / vec3(width_s * 0.56, width_s * 0.56, 0.22)) - 1.0;
    d_crown *= 0.22;

    float d_body = min(d_coils, min(d_core, d_crown));

    /* Carve dark chomping underside/front mouth cavity */
    float maw_h = 0.34 + chomp * 0.54;
    vec3 mp = q - vec3(0.0, 0.52 + arch_y * 0.18, maw_h * 0.50);
    float d_maw = length(mp / vec3(width_s * 0.62, 0.58, max(maw_h * 0.66, 0.14))) - 1.0;
    d_maw *= 0.25;
    float d_sub = max(d_body, -d_maw);
    float mat = (d_sub > d_body + 0.001) ? 1.0 : 0.0;
    float d = d_sub;

    /* Jagged ivory chomper teeth along upper jaw lip */
    if (chomp > 0.12) {
        float y4_lip = arch_y * 0.28 + width_s * 0.66;
        for (int ti = -2; ti <= 2; ++ti) {
            float tx = float(ti) * width_s * 0.20;
            float tz = maw_h * 0.92 - abs(float(ti)) * 0.02;
            vec3 tp = q - vec3(tx, y4_lip - abs(float(ti)) * 0.05, tz);
            float dt = sd_round_cone(vec3(tp.xy, -tp.z), 0.060, 0.012, 0.15);
            if (dt < d) {
                d = dt;
                mat = 2.0;
            }
        }
    }

    /* Expressive NES eyes perched on coil 4 */
    float s_eye = 4.0 / 5.0;
    float z_eye = mix(0.16, tallness, s_eye) + 0.05;
    float y_eye = arch_y * sin(s_eye * PI * 0.85) + width_s * 0.66;
    for (int side = -1; side <= 1; side += 2) {
        vec3 ep = q - vec3(float(side) * 0.27 * width_s, y_eye, z_eye);
        float de = (length(ep / vec3(0.135, 0.125, 0.155)) - 1.0) * 0.125;
        if (de < d) {
            d = de;
            mat = 3.0;
        }
        vec3 pp = q - vec3(float(side) * 0.26 * width_s, y_eye + 0.085, z_eye - 0.01);
        float dp = length(pp) - 0.062;
        if (dp < d + 0.002) {
            d = min(d, dp);
            mat = 4.0;
        }
    }

    return vec2(d, mat);
}

vec2 sd_whisk_broom(vec3 q, float tilt, float bristle_flex) {
    /* Pivot around collar binding at z = 0.42 */
    vec3 pv = q - vec3(0.0, 0.0, 0.42);
    float ct = cos(tilt), st = sin(tilt);
    vec3 r = vec3(pv.x * ct - pv.z * st, pv.y, pv.x * st + pv.z * ct) + vec3(0.0, 0.0, 0.42);

    /* 1. Wooden handle shaft (z in [0.44, 1.30]) */
    float d_handle = sd_capsule(r, vec3(0.0, 0.0, 0.44), vec3(0.0, 0.0, 1.28), 0.048);

    /* 2. Crimson-red stitched collar band (z in [0.35, 0.46]) */
    vec3 cp = r - vec3(0.0, 0.0, 0.405);
    float d_collar = sd_box(cp, vec3(0.145, 0.088, 0.055)) - 0.022;

    /* 3. Flared golden straw bristle head (z in [0.0, 0.40]) with sweep bend */
    float z_b = clamp(r.z, 0.0, 0.40);
    float u_b = 1.0 - z_b / 0.40;
    vec3 bp = r - vec3(-bristle_flex * 0.14 * u_b * u_b, 0.0, 0.0);
    float half_w = mix(0.15, 0.34, u_b);
    float half_t = mix(0.095, 0.048, u_b);
    vec3 bq = vec3(bp.x, bp.y, bp.z - 0.20);
    float d_bristle = sd_box(bq, vec3(half_w, half_t, 0.20)) - 0.018;
    float flute = sin(bp.x * 58.0) * 0.008 * u_b;
    d_bristle += flute;

    float d = d_handle;
    float mat = 0.0; /* wood handle */
    if (d_collar < d) { d = d_collar; mat = 1.0; } /* red binding */
    if (d_bristle < d) { d = d_bristle; mat = 2.0; } /* straw bristles */
    return vec2(d, mat);
}

vec2 sd_dustpan(vec3 q, float fill) {
    /* Open lip faces -X (toward the sweeping broom), handle extends +X */
    /* Bottom plate */
    float d_bot = sd_box(q - vec3(-0.04, 0.0, 0.014), vec3(0.32, 0.32, 0.014)) - 0.004;
    /* Left/right side rims + back wall */
    float side_h = mix(0.025, 0.18, clamp((q.x + 0.34) / 0.62, 0.0, 1.0));
    float d_lwall = sd_box(q - vec3(-0.03, -0.32, side_h * 0.5), vec3(0.30, 0.016, side_h * 0.5)) - 0.004;
    float d_rwall = sd_box(q - vec3(-0.03,  0.32, side_h * 0.5), vec3(0.30, 0.016, side_h * 0.5)) - 0.004;
    float d_back  = sd_box(q - vec3( 0.27,  0.00, 0.095), vec3(0.018, 0.32, 0.095)) - 0.005;
    float d_handle = sd_capsule(q, vec3(0.28, 0.0, 0.15), vec3(0.66, 0.0, 0.28), 0.036);
    float d_pan = min(min(d_bot, min(d_lwall, d_rwall)), min(d_back, d_handle));

    float d = d_pan;
    float mat = 0.0; /* steel/enamel pan */
    if (fill > 0.12) {
        float fh = 0.025 + 0.11 * smoothstep(0.12, 0.90, fill);
        vec3 mp = q - vec3(0.05, 0.0, 0.025);
        float d_pile = (length(mp / vec3(0.19, 0.21, fh)) - 1.0) * 0.12;
        d_pile = max(d_pile, -q.z + 0.015);
        if (d_pile < d) {
            d = d_pile;
            mat = 1.0; /* swept blue glass fragments */
        }
    }
    return vec2(d, mat);
}

vec2 sd_warp_portal(vec3 q, float is_exit) {
    float r_xy = length(q.xy);
    float d_shell = 1e6;
    if (is_exit < 0.5) {
        /* Tilted low-entry pneumatic intake funnel flush on deck */
        float rim_h = 0.42 - 0.13 * clamp(-q.x, -1.0, 1.0);
        float cyl = max(r_xy - 0.88, max(-q.z, q.z - rim_h));
        float lip = length(vec2(r_xy - 0.90, q.z - rim_h + 0.02)) - 0.095;
        d_shell = min(cyl, lip);
        for (int k = 0; k < 3; ++k) {
            float zk = 0.08 + float(k) * 0.11;
            float rk = 0.90 + float(k) * 0.025;
            float d_rib = length(vec2(r_xy - rk, q.z - zk)) - 0.055;
            d_shell = min(d_shell, max(d_rib, q.z - rim_h));
        }
        float d_bore = max(r_xy - 0.70, 0.03 - q.z);
        float d_funnel = max(d_shell, -d_bore);
        float mat = (d_funnel > d_shell + 0.001) ? 1.0 : 0.0;
        float d = d_funnel;

        /* Recessed swirling inward-pulling energy vortex floor disc */
        float d_disc = max(r_xy - 0.71, max(q.z - 0.085, 0.015 - q.z));
        if (d_disc < d) {
            d = d_disc;
            mat = 2.0;
        }
        return vec2(d, mat);
    }

    if (is_exit < 1.5) {
        /* Open-arch pneumatic exit tunnel with top visor slot */
        float cyl = max(r_xy - 0.88, max(-q.z, q.z - 0.64));
        vec3 dome_p = q - vec3(0.0, 0.0, 0.62);
        float dome = (length(dome_p / vec3(0.88, 0.88, 0.40)) - 1.0) * 0.40;
        dome = max(dome, -dome_p.z);
        d_shell = min(cyl, dome);
        for (int k = 0; k < 2; ++k) {
            float zk = 0.14 + float(k) * 0.22;
            float d_rib = length(vec2(r_xy - 0.90, q.z - zk)) - 0.058;
            d_shell = min(d_shell, d_rib);
        }
        /* Full pass-through tunnel bore + open overhead slot */
        float mouth_r = length(vec2(q.y, (q.z - 0.34) * 1.12)) - 0.58;
        float d_slot = max(abs(q.y) - 0.22, 0.46 - q.z);
        float d_void = min(mouth_r, d_slot);
        float d_spout = max(d_shell, -d_void);
        float mat = (d_spout > d_shell + 0.001) ? 1.0 : 0.0;
        float d = d_spout;

        float pad_xy = max(max(q.x - 0.92, -0.45 - q.x), abs(q.y) - 0.56);
        float d_pad = max(pad_xy, max(q.z - 0.065, 0.005 - q.z));
        if (d_pad < d) {
            d = d_pad;
            mat = 2.0;
        }
        return vec2(d, mat);
    }

    /* Silly Race 3D spring catapult launch pad */
    float frame = sd_box(q - vec3(0.0, 0.0, 0.065), vec3(0.86, 0.86, 0.065)) - 0.035;
    float cavity = sd_box(q - vec3(0.0, 0.0, 0.100), vec3(0.68, 0.68, 0.080));
    float d_frame = max(frame, -cavity);
    float d_plate = sd_box(q - vec3(0.0, 0.0, 0.055), vec3(0.64, 0.64, 0.045)) - 0.012;
    if (d_plate < d_frame) {
        return vec2(d_plate, 2.0);
    }
    return vec2(d_frame, 0.0);
}

void main() {
    vec3 ro = u_camera_pos_time.xyz;
    vec3 rd = normalize(v_world_pos - ro);
    vec3 center = u_marble_pos_radius.xyz;
    float raw_w = u_marble_pos_radius.w;
    bool retro = (u_shape_scale.w > 0.5);
    bool is_dizzy_sprite = (raw_w < 0.0 && raw_w >= -0.45);
    bool is_steelie      = (raw_w < -0.45 && raw_w > -1.5) ||
                           (raw_w <= -10.0 && raw_w > -12.0);
    bool is_finish_star  = (raw_w <= -1.5 && raw_w > -2.0);
    bool is_shard      = (raw_w <= -2.0 && raw_w > -4.0);
    bool is_muncher    = (raw_w <= -4.0 && raw_w > -6.0);
    bool is_acid       = (raw_w <= -6.0 && raw_w > -8.0);
    bool is_popup      = (raw_w <= -8.0 && raw_w > -10.0);
    bool is_broom      = (raw_w <= -12.0 && raw_w > -14.0);
    bool is_dustpan    = (raw_w <= -14.0 && raw_w > -16.0);
    bool is_warp_portal = (raw_w <= -16.0 && raw_w > -18.0);
    float radius = abs(raw_w);
    if (is_finish_star) radius -= 1.5;
    if (is_shard) radius -= 2.0;
    if (is_muncher) radius -= 4.0;
    if (is_acid) radius -= 6.0;
    if (is_popup) radius -= 8.0;
    if (raw_w <= -10.0 && raw_w > -12.0) radius -= 10.0;
    if (is_broom) radius -= 12.0;
    if (is_dustpan) radius -= 14.0;
    if (is_warp_portal) radius -= 16.0;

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

    if (is_muncher) {
        /*
         * NES Marble Muncher: vibrant emerald-green coiled accordion worm with
         * phase-driven squash/stretch, gaping front maw, and eyes.
         */
        float phase_t = clamp(u_marble_quat.z, 0.0, 1.0);
        int phase = int(floor(u_marble_quat.w + 0.5));
        float t_anim = u_camera_pos_time.w;
        vec2 fwd = (length(u_marble_quat.xy) > 0.001)
                       ? normalize(u_marble_quat.xy)
                       : vec2(0.0, 1.0);
        vec2 right2 = vec2(-fwd.y, fwd.x);

        float tallness = 1.62;
        float width_s  = 1.02;
        float arch_y   = 0.08;
        float chomp    = 0.20;
        if (phase == 0) {
            float wave = sin(t_anim * 6.8);
            tallness = 1.62 + 0.16 * wave;
            width_s  = 1.02 - 0.05 * wave;
            arch_y   = 0.10 * cos(t_anim * 6.8);
            chomp    = 0.18 + 0.10 * max(wave, 0.0);
        } else if (phase == 1) {
            tallness = mix(1.62, 0.90, phase_t);
            width_s  = mix(1.02, 1.24, phase_t);
            arch_y   = -0.08 * phase_t;
            chomp    = mix(0.18, 0.42, phase_t);
        } else if (phase == 2) {
            float hop_arc = (phase_t > 0.001)
                                ? sin(phase_t * PI)
                                : (0.72 + 0.28 * sin(t_anim * 12.0));
            tallness = 1.45 + 0.65 * hop_arc;
            width_s  = 0.96;
            arch_y   = 0.40 * hop_arc;
            chomp    = 0.85;
        } else if (phase == 4) {
            float chomp_osc = 0.5 + 0.5 * sin(t_anim * 22.0 + phase_t * PI * 6.0);
            tallness = 1.32 + 0.26 * chomp_osc;
            width_s  = 1.20 + 0.12 * (1.0 - chomp_osc);
            arch_y   = 0.08;
            chomp    = 0.22 + 0.48 * chomp_osc;
        } else {
            tallness = mix(1.02, 1.60, phase_t);
            width_s  = mix(1.18, 1.02, phase_t);
            arch_y   = 0.0;
            chomp    = 0.16;
        }

        float r_safe = max(radius, 0.01);
        vec3 base_pos = center - vec3(0.0, 0.0, radius);
        vec3 d_o = ro - base_pos;
        vec3 ro_q = vec3(dot(d_o.xy, right2), dot(d_o.xy, fwd), d_o.z) / r_safe;
        vec3 rd_q = vec3(dot(rd.xy, right2), dot(rd.xy, fwd), rd.z);

        float t0, t1;
        if (!ray_box(ro_q, rd_q, vec3(-1.55, -1.55, -0.12), vec3(1.55, 1.85, 2.35), t0, t1)) {
            discard;
        }
        float t = max(t0, 0.0);
        bool hit = false;
        vec2 dm = vec2(0.0);
        for (int s = 0; s < 36; ++s) {
            vec3 q = ro_q + rd_q * t;
            dm = sd_nes_muncher(q, tallness, width_s, arch_y, chomp);
            if (dm.x < 0.0035) {
                hit = true;
                break;
            }
            t += dm.x * 0.85;
            if (t > t1) break;
        }
        if (!hit) discard;

        vec3 q_hit = ro_q + rd_q * t;
        const float eps = 0.003;
        float d_x = sd_nes_muncher(q_hit + vec3(eps, 0.0, 0.0), tallness, width_s, arch_y, chomp).x -
                    sd_nes_muncher(q_hit - vec3(eps, 0.0, 0.0), tallness, width_s, arch_y, chomp).x;
        float d_y = sd_nes_muncher(q_hit + vec3(0.0, eps, 0.0), tallness, width_s, arch_y, chomp).x -
                    sd_nes_muncher(q_hit - vec3(0.0, eps, 0.0), tallness, width_s, arch_y, chomp).x;
        float d_z = sd_nes_muncher(q_hit + vec3(0.0, 0.0, eps), tallness, width_s, arch_y, chomp).x -
                    sd_nes_muncher(q_hit - vec3(0.0, 0.0, eps), tallness, width_s, arch_y, chomp).x;
        vec3 n_q = normalize(vec3(d_x, d_y, d_z));
        vec3 N_w = normalize(vec3(right2 * n_q.x + fwd * n_q.y, n_q.z));
        vec3 hit_w = base_pos + vec3(right2 * q_hit.x + fwd * q_hit.y, q_hit.z) * r_safe;

        vec4 clip_m = u_view_proj * vec4(hit_w, 1.0);
        gl_FragDepth = clip_m.z / clip_m.w;

        vec3 V_m = -rd;
        vec3 L_m = normalize(u_light_dir_speed.xyz);
        vec3 H_m = normalize(V_m + L_m);
        float NdotL = max(dot(N_w, L_m), 0.0);
        float NdotV = max(dot(N_w, V_m), 0.0);
        float spec = pow(max(dot(N_w, H_m), 0.0), 85.0);
        float rim = pow(1.0 - NdotV, 3.2);

        float mat = dm.y;
        vec3 col = vec3(0.0);
        if (mat < 0.5) {
            /* Rich NES emerald-green rings with deep accordion fold AO & bright lime rim */
            float groove_wave = 0.5 + 0.5 * cos((clamp((q_hit.z - 0.16) / max(tallness - 0.16, 0.2), 0.0, 1.0)) * 5.0 * 2.0 * PI);
            vec3 emerald_base = mix(vec3(0.003, 0.04, 0.008), vec3(0.020, 0.52, 0.10), 0.35 + 0.65 * groove_wave);
            vec3 lime_ridge = vec3(0.18, 0.98, 0.30);
            col = emerald_base * (0.28 + 0.85 * NdotL) +
                  lime_ridge * (spec * 1.45 + rim * 0.42 + max(groove_wave - 0.65, 0.0) * 0.45 * NdotL);
        } else if (mat < 1.5) {
            /* Dark crimson chomping throat */
            col = vec3(0.22, 0.012, 0.028) * (0.35 + 0.65 * NdotL);
        } else if (mat < 2.5) {
            /* Ivory fangs */
            col = vec3(0.95, 0.94, 0.86) * (0.45 + 0.65 * NdotL) + vec3(1.0) * spec * 0.6;
        } else if (mat < 3.5) {
            /* Menacing bright eye sclera */
            col = vec3(0.96, 0.95, 0.78) * (0.55 + 0.55 * NdotL) + vec3(1.0) * spec * 0.8;
        } else {
            /* Dark sharp pupil */
            col = vec3(0.02, 0.03, 0.03) + vec3(0.75) * spec * 0.9;
        }
        out_hdr = vec4(col, 1.0);
        return;
    }

    if (is_broom) {
        float r_safe = max(radius, 0.01);
        vec2 fwd = (length(u_marble_quat.xy) > 0.001)
                       ? normalize(u_marble_quat.xy)
                       : normalize(vec2(-1.0, 1.0));
        vec2 right2 = vec2(-fwd.y, fwd.x);
        float tilt = u_marble_quat.z;
        float bristle_flex = u_marble_quat.w;
        vec3 tip_origin = center - vec3(0.0, 0.0, r_safe * 0.58);
        vec3 d_o = ro - tip_origin;
        vec3 ro_q = vec3(dot(d_o.xy, fwd), dot(d_o.xy, right2), d_o.z) / r_safe;
        vec3 rd_q = vec3(dot(rd.xy, fwd), dot(rd.xy, right2), rd.z);

        float t0, t1;
        if (!ray_box(ro_q, rd_q, vec3(-0.85, -0.45, -0.08), vec3(0.85, 0.45, 1.42), t0, t1)) {
            discard;
        }
        float t = max(t0, 0.0);
        bool hit = false;
        vec2 dm = vec2(0.0);
        for (int s = 0; s < 32; ++s) {
            vec3 q = ro_q + rd_q * t;
            dm = sd_whisk_broom(q, tilt, bristle_flex);
            if (dm.x < 0.003) {
                hit = true;
                break;
            }
            t += dm.x * 0.85;
            if (t > t1) break;
        }
        if (!hit) discard;

        vec3 q_hit = ro_q + rd_q * t;
        const float eps = 0.003;
        float d_x = sd_whisk_broom(q_hit + vec3(eps, 0.0, 0.0), tilt, bristle_flex).x -
                    sd_whisk_broom(q_hit - vec3(eps, 0.0, 0.0), tilt, bristle_flex).x;
        float d_y = sd_whisk_broom(q_hit + vec3(0.0, eps, 0.0), tilt, bristle_flex).x -
                    sd_whisk_broom(q_hit - vec3(0.0, eps, 0.0), tilt, bristle_flex).x;
        float d_z = sd_whisk_broom(q_hit + vec3(0.0, 0.0, eps), tilt, bristle_flex).x -
                    sd_whisk_broom(q_hit - vec3(0.0, 0.0, eps), tilt, bristle_flex).x;
        vec3 n_q = normalize(vec3(d_x, d_y, d_z));
        vec3 N_w = normalize(vec3(fwd * n_q.x + right2 * n_q.y, n_q.z));
        vec3 hit_w = tip_origin + vec3(fwd * q_hit.x + right2 * q_hit.y, q_hit.z) * r_safe;

        vec4 clip_b = u_view_proj * vec4(hit_w, 1.0);
        gl_FragDepth = clip_b.z / clip_b.w;

        vec3 V_b = -rd;
        vec3 L_b = normalize(u_light_dir_speed.xyz);
        vec3 H_b = normalize(V_b + L_b);
        float NdotL = max(dot(N_w, L_b), 0.0);
        float spec = pow(max(dot(N_w, H_b), 0.0), 64.0);
        float mat = dm.y;
        vec3 col;
        if (mat < 0.5) {
            /* Lacquered wooden broom handle */
            float grain = 0.5 + 0.5 * sin(q_hit.z * 14.0 + q_hit.x * 8.0);
            vec3 wood = mix(vec3(0.54, 0.28, 0.08), vec3(0.76, 0.44, 0.14), grain * 0.22);
            col = wood * (0.38 + 0.82 * NdotL) + vec3(1.0, 0.92, 0.78) * spec * 1.1;
        } else if (mat < 1.5) {
            /* Classic crimson binding ferrule with gold stitch band */
            float stitch = exp(-pow((q_hit.z - 0.40) / 0.014, 2.0));
            vec3 crimson = vec3(0.86, 0.08, 0.10);
            col = crimson * (0.35 + 0.85 * NdotL) + vec3(1.0, 0.85, 0.25) * stitch * 1.4;
        } else {
            /* Golden-straw bristles */
            float fiber = 0.5 + 0.5 * sin(q_hit.x * 58.0);
            vec3 straw = mix(vec3(0.72, 0.50, 0.10), vec3(1.00, 0.84, 0.30), fiber);
            col = straw * (0.40 + 0.85 * NdotL) + vec3(1.0, 0.96, 0.78) * spec * 0.35;
        }
        out_hdr = vec4(col, 1.0);
        return;
    }

    if (is_dustpan) {
        float r_safe = max(radius, 0.01);
        vec2 fwd = (length(u_marble_quat.xy) > 0.001)
                       ? normalize(u_marble_quat.xy)
                       : normalize(vec2(-1.0, 1.0));
        vec2 right2 = vec2(-fwd.y, fwd.x);
        float tilt_exit = u_marble_quat.z;
        float fill = clamp(u_marble_quat.w, 0.0, 1.0);
        vec3 pan_origin = center - vec3(0.0, 0.0, r_safe * 0.25);
        vec3 d_o = ro - pan_origin;
        vec3 ro_q = vec3(dot(d_o.xy, fwd), dot(d_o.xy, right2), d_o.z) / r_safe;
        vec3 rd_q = vec3(dot(rd.xy, fwd), dot(rd.xy, right2), rd.z);
        if (tilt_exit > 0.001) {
            float ang = tilt_exit * 0.28;
            float ca = cos(ang), sa = sin(ang);
            ro_q = vec3(ro_q.x * ca + ro_q.z * sa, ro_q.y, -ro_q.x * sa + ro_q.z * ca);
            rd_q = vec3(rd_q.x * ca + rd_q.z * sa, rd_q.y, -rd_q.x * sa + rd_q.z * ca);
        }

        float t0, t1;
        if (!ray_box(ro_q, rd_q, vec3(-0.55, -0.55, -0.06), vec3(0.85, 0.55, 0.55), t0, t1)) {
            discard;
        }
        float t = max(t0, 0.0);
        bool hit = false;
        vec2 dm = vec2(0.0);
        for (int s = 0; s < 28; ++s) {
            vec3 q = ro_q + rd_q * t;
            dm = sd_dustpan(q, fill);
            if (dm.x < 0.003) {
                hit = true;
                break;
            }
            t += dm.x * 0.85;
            if (t > t1) break;
        }
        if (!hit) discard;

        vec3 q_hit = ro_q + rd_q * t;
        const float eps = 0.003;
        float d_x = sd_dustpan(q_hit + vec3(eps, 0.0, 0.0), fill).x -
                    sd_dustpan(q_hit - vec3(eps, 0.0, 0.0), fill).x;
        float d_y = sd_dustpan(q_hit + vec3(0.0, eps, 0.0), fill).x -
                    sd_dustpan(q_hit - vec3(0.0, eps, 0.0), fill).x;
        float d_z = sd_dustpan(q_hit + vec3(0.0, 0.0, eps), fill).x -
                    sd_dustpan(q_hit - vec3(0.0, 0.0, eps), fill).x;
        vec3 n_q = normalize(vec3(d_x, d_y, d_z));
        if (tilt_exit > 0.001) {
            float ang = tilt_exit * 0.28;
            float ca = cos(ang), sa = sin(ang);
            n_q = vec3(n_q.x * ca - n_q.z * sa, n_q.y, n_q.x * sa + n_q.z * ca);
            q_hit = vec3(q_hit.x * ca - q_hit.z * sa, q_hit.y, q_hit.x * sa + q_hit.z * ca);
        }
        vec3 N_w = normalize(vec3(fwd * n_q.x + right2 * n_q.y, n_q.z));
        vec3 hit_w = pan_origin + vec3(fwd * q_hit.x + right2 * q_hit.y, q_hit.z) * r_safe;

        vec4 clip_d = u_view_proj * vec4(hit_w, 1.0);
        gl_FragDepth = clip_d.z / clip_d.w;

        vec3 V_d = -rd;
        vec3 L_d = normalize(u_light_dir_speed.xyz);
        vec3 H_d = normalize(V_d + L_d);
        float NdotL = max(dot(N_w, L_d), 0.0);
        float spec = pow(max(dot(N_w, H_d), 0.0), 96.0);
        vec3 col;
        if (dm.y < 0.5) {
            /* Bright enamel slate-silver dustpan */
            col = vec3(0.38, 0.44, 0.52) * (0.35 + 0.85 * NdotL) + vec3(0.95, 0.98, 1.0) * spec * 1.4;
        } else {
            /* Swept blue glass shard heap inside dustpan */
            float facet = 0.5 + 0.5 * sin(q_hit.x * 46.0 + q_hit.y * 52.0);
            col = vec3(0.06, 0.34, 1.0) * (0.55 + 0.85 * NdotL) +
                  vec3(0.28, 0.82, 1.0) * facet * 1.8 +
                  vec3(1.0) * spec * 2.5;
        }
        out_hdr = vec4(col, 1.0);
        return;
    }

    if (is_warp_portal) {
        float r_safe = max(radius, 0.01);
        vec2 fwd = (length(u_marble_quat.xy) > 0.001)
                       ? normalize(u_marble_quat.xy)
                       : vec2(1.0, 0.0);
        vec2 right2 = vec2(-fwd.y, fwd.x);
        float is_exit = u_marble_quat.z;
        float anim_t = u_camera_pos_time.w;
        vec3 d_o = ro - center;
        vec3 ro_q = vec3(dot(d_o.xy, fwd), dot(d_o.xy, right2), d_o.z) / r_safe;
        vec3 rd_q = vec3(dot(rd.xy, fwd), dot(rd.xy, right2), rd.z);

        float t0, t1;
        if (!ray_box(ro_q, rd_q, vec3(-1.15, -1.15, -0.05), vec3(1.15, 1.15, 1.12), t0, t1)) {
            discard;
        }
        float t = max(t0, 0.0);
        bool hit = false;
        vec2 dm = vec2(0.0);
        for (int s = 0; s < 32; ++s) {
            vec3 q = ro_q + rd_q * t;
            dm = sd_warp_portal(q, is_exit);
            if (dm.x < 0.003) {
                hit = true;
                break;
            }
            t += dm.x * 0.85;
            if (t > t1) break;
        }
        if (!hit) discard;

        vec3 q_hit = ro_q + rd_q * t;
        const float eps = 0.003;
        float d_x = sd_warp_portal(q_hit + vec3(eps, 0.0, 0.0), is_exit).x -
                    sd_warp_portal(q_hit - vec3(eps, 0.0, 0.0), is_exit).x;
        float d_y = sd_warp_portal(q_hit + vec3(0.0, eps, 0.0), is_exit).x -
                    sd_warp_portal(q_hit - vec3(0.0, eps, 0.0), is_exit).x;
        float d_z = sd_warp_portal(q_hit + vec3(0.0, 0.0, eps), is_exit).x -
                    sd_warp_portal(q_hit - vec3(0.0, 0.0, eps), is_exit).x;
        vec3 n_q = normalize(vec3(d_x, d_y, d_z));
        vec3 N_w = normalize(vec3(fwd * n_q.x + right2 * n_q.y, n_q.z));
        vec3 hit_w = center + vec3(fwd * q_hit.x + right2 * q_hit.y, q_hit.z) * r_safe;

        vec4 clip_w = u_view_proj * vec4(hit_w, 1.0);
        gl_FragDepth = clip_w.z / clip_w.w;

        vec3 V_w = -rd;
        vec3 L_w = normalize(u_light_dir_speed.xyz);
        vec3 H_w = normalize(V_w + L_w);
        float NdotL = max(dot(N_w, L_w), 0.0);
        float NdotV = max(dot(N_w, V_w), 0.0);
        float spec = pow(max(dot(N_w, H_w), 0.0), 96.0);
        float rim = pow(1.0 - NdotV, 3.0);

        vec3 col;
        if (dm.y < 0.5) {
            /* Dark brushed titanium-gunmetal collar with neon rim accent */
            vec3 metal_base = (is_exit < 0.5)
                                  ? vec3(0.042, 0.050, 0.082)
                                  : ((is_exit < 1.5) ? vec3(0.036, 0.085, 0.115)
                                                     : vec3(0.045, 0.048, 0.065));
            vec3 accent = (is_exit < 0.5)
                              ? vec3(0.88, 0.22, 1.00)
                              : ((is_exit < 1.5) ? vec3(0.14, 0.95, 0.80)
                                                 : vec3(1.00, 0.68, 0.14));
            col = metal_base * (0.42 + 0.85 * NdotL) +
                  vec3(0.95, 0.96, 1.00) * spec * 1.65 +
                  accent * rim * 0.72;
        } else if (dm.y < 1.5) {
            /* Dark recessed inner pipe throat */
            vec3 glow_rim = (is_exit < 0.5)
                                ? vec3(0.65, 0.12, 0.95)
                                : vec3(0.10, 0.82, 0.78);
            col = vec3(0.006, 0.006, 0.018) + glow_rim * rim * 0.55;
        } else if (is_exit < 0.5) {
            /* Animated spiraling inward warp vortex rings */
            float pr = length(q_hit.xy);
            float theta = atan(q_hit.y, q_hit.x);
            float phase_dir = pr * 18.0 + theta * 3.0 + anim_t * 9.0;
            float pulse = 0.5 + 0.5 * sin(phase_dir);
            vec3 ring_a = vec3(0.82, 0.16, 1.00);
            vec3 ring_b = vec3(0.18, 0.90, 1.00);
            col = mix(ring_a, ring_b, pulse) * (1.45 + 2.25 * pow(pulse, 2.0));
        } else if (is_exit < 1.5) {
            /* Open-arch exit launch tongue with directional >>> chevrons */
            float chev = fract(q_hit.x * 3.2 - abs(q_hit.y) * 2.0 - anim_t * 3.0);
            float band = smoothstep(0.25, 0.55, chev) * (1.0 - smoothstep(0.75, 0.98, chev));
            col = mix(vec3(0.08, 0.88, 0.62), vec3(0.24, 0.96, 1.00), band) *
                  (1.30 + 2.10 * band);
        } else {
            /* Silly Race spring catapult pad with pulsing gold/amber launch chevrons */
            float chev = fract(q_hit.x * 3.0 - abs(q_hit.y) * 2.0 - anim_t * 3.2);
            float band = smoothstep(0.22, 0.52, chev) * (1.0 - smoothstep(0.76, 0.98, chev));
            col = mix(vec3(1.00, 0.36, 0.06), vec3(1.00, 0.78, 0.14), band) *
                  (1.35 + 2.40 * band);
        }
        out_hdr = vec4(col, 1.0);
        return;
    }

    if (is_acid || is_popup) {
        float phase_t = clamp(u_marble_quat.z, 0.0, 1.0);
        int phase = int(floor(u_marble_quat.w + 0.5));
        vec3 radii = vec3(radius);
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

        if (is_acid) {
            /* Luminous living acid: deep toxic pool with rising chartreuse-lime bubbles and specular domes. */
            vec3 local = (hit_actor - center) / radii;
            float t_a = u_camera_pos_time.w;
            vec2 b0_c = vec2(-0.34,  0.22 + 0.08 * sin(t_a * 2.1));
            vec2 b1_c = vec2( 0.30, -0.26 + 0.08 * cos(t_a * 2.7));
            vec2 b2_c = vec2( 0.06,  0.34 - 0.08 * sin(t_a * 3.3));
            float r0 = 0.24 + 0.14 * fract(t_a * 0.45);
            float r1 = 0.22 + 0.15 * fract(t_a * 0.45 + 0.33);
            float r2 = 0.20 + 0.16 * fract(t_a * 0.45 + 0.67);
            vec2 d0 = (local.xy - b0_c) / r0;
            vec2 d1 = (local.xy - b1_c) / r1;
            vec2 d2 = (local.xy - b2_c) / r2;
            float m0 = clamp(1.0 - dot(d0, d0), 0.0, 1.0);
            float m1 = clamp(1.0 - dot(d1, d1), 0.0, 1.0);
            float m2 = clamp(1.0 - dot(d2, d2), 0.0, 1.0);
            float bubbles = max(m0, max(m1, m2));
            vec2 b_grad = d0 * m0 + d1 * m1 + d2 * m2;
            vec3 N_bub = normalize(N_actor + vec3(b_grad.x, b_grad.y, 0.0) * 0.38);
            vec3 H_bub = normalize(V_actor + L_actor);
            float NdotL_bub = max(dot(N_bub, L_actor), 0.0);
            float spec_bub = pow(max(dot(N_bub, H_bub), 0.0), 84.0);
            float wave = 0.5 + 0.5 * sin((local.x + local.y * 0.73) * 15.0 +
                                         t_a * 5.2 + phase_t * 9.0);
            float dissolve = (phase == 5) ? phase_t : 0.0;
            vec3 acid_base = mix(vec3(0.004, 0.075, 0.022),
                                 vec3(0.015, 0.24, 0.30),
                                 0.35 * phase_t + 0.30 * wave);
            vec3 acid_hot = mix(vec3(0.18, 0.96, 0.34),
                                vec3(0.32, 1.00, 0.30),
                                clamp(bubbles + dissolve * 0.35, 0.0, 1.0));
            actor_color = acid_base * (0.32 + 0.68 * NdotL_bub) +
                          acid_hot * (0.20 + 0.55 * wave +
                                      bubbles * 1.45 +
                                      rim_actor * 2.1 + spec_bub * 2.1);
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
        if (retro) {
            /* Classic 1984 Atari Player-2/Steelie opaque glossy black marble */
            vec3 H = normalize(V + L);
            float NdotL = max(dot(N, L), 0.0);
            float NdotV = clamp(dot(N, V), 0.0, 1.0);
            float NdotH = max(dot(N, H), 0.0);
            float spec = pow(NdotH, 48.0) * 1.35 * NdotL;
            vec3 r_col = vec3(0.055, 0.055, 0.072) * (0.35 + 0.65 * NdotL) +
                         vec3(0.88, 0.90, 0.96) * spec +
                         vec3(0.16, 0.18, 0.22) * pow(1.0 - NdotV, 3.0) * NdotL;
            out_hdr = vec4(r_col, 1.0);
            return;
        }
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

    if (retro) {
        /* Classic 1984 Atari Player-1 opaque glossy blue marble with rotating spin stripe */
        float NdotV = clamp(dot(N, V), 0.0, 1.0);
        float NdotL = max(dot(N, L), 0.0);
        vec3 H = normalize(V + L);
        float NdotH = max(dot(N, H), 0.0);
        vec3 local_n = quat_rotate_inv(u_marble_quat, N);
        float meridian = smoothstep(0.16, 0.04, abs(local_n.y));
        float equator = smoothstep(0.16, 0.04, abs(local_n.z));
        float spin_mark = clamp(max(meridian * 0.65, equator * 0.45), 0.0, 1.0);
        vec3 marble_albedo = mix(vec3(0.06, 0.24, 0.86), vec3(0.28, 0.64, 1.00), spin_mark);
        float spec = pow(NdotH, 64.0) * 1.15 * NdotL;
        vec3 rim_edge = marble_albedo * 0.25;
        vec3 r_col = marble_albedo * (0.28 + 0.72 * NdotL) + vec3(0.96, 0.98, 1.00) * spec;
        r_col = mix(r_col, rim_edge, pow(1.0 - NdotV, 3.2) * 0.75);
        out_hdr = vec4(r_col, 1.0);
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
