#version 450

layout(location = 0) in vec3 v_world_pos;
layout(location = 1) in vec3 v_normal;
layout(location = 2) in vec2 v_uv;
layout(location = 3) in vec4 v_color_mat;
layout(location = 4) in vec4 v_light_clip;

layout(location = 0) out vec4 out_hdr;

layout(set = 2, binding = 0) uniform sampler2D u_shadow_tex;

layout(set = 3, binding = 0) uniform SceneFragUBO {
    vec4 u_camera_pos_time;
    vec4 u_marble_pos_radius;
    vec4 u_light_dir_speed;
    vec4 u_goal_pos_radius;     /* xyz: steelie_pos (or goal), w: steelie_radius */
    vec4 u_bumper_pos_rad[4];
    vec4 u_bumper_col_int[4];
    vec4 u_trail_pos_age[4];
    vec4 u_shockwave_pos_rad[4];
    vec4 u_finish_pos_rad;      /* xyz: finish goal deck pos, w: goal_radius */
    vec4 u_finish_state;        /* x: approach_glow (0..1), y: finish_burst_time, z: dir_x, w: dir_y */
    vec4 u_hazard_pos_rad[8];   /* xyz: interpolated actor position, w: effective radius */
    vec4 u_hazard_meta[8];      /* x: type, y: phase, z: normalized phase progress, w: phase-edge pulse */
    vec4 u_hazard_aux[8];       /* xy: facing/path direction, z: deck height, w: authored base radius */
    vec4 u_hazard_scene;        /* x: authoritative hazard table count */
};

const float PI = 3.14159265359;

float hash12(vec2 p) {
    vec3 p3 = fract(vec3(p.xyx) * 0.1031);
    p3 += dot(p3, p3.yzx + 33.33);
    return fract((p3.x + p3.y) * p3.z);
}

float hash13(vec3 p3) {
    p3 = fract(p3 * 0.1031);
    p3 += dot(p3, p3.zyx + 31.32);
    return fract((p3.x + p3.y) * p3.z);
}

float noise3d(vec3 p) {
    vec3 i = floor(p);
    vec3 f = fract(p);
    vec3 u = f * f * (3.0 - 2.0 * f);
    return mix(
        mix(mix(hash13(i + vec3(0,0,0)), hash13(i + vec3(1,0,0)), u.x),
            mix(hash13(i + vec3(0,1,0)), hash13(i + vec3(1,1,0)), u.x), u.y),
        mix(mix(hash13(i + vec3(0,0,1)), hash13(i + vec3(1,0,1)), u.x),
            mix(hash13(i + vec3(0,1,1)), hash13(i + vec3(1,1,1)), u.x), u.y),
        u.z
    );
}

float fbm3d(vec3 p) {
    float v = 0.0;
    float a = 0.52;
    for (int i = 0; i < 3; ++i) {
        v += a * noise3d(p);
        p = p * 2.05 + vec3(7.1, 13.7, 5.3);
        a *= 0.50;
    }
    return v;
}

/* Per-race deep-space backdrop and grid accent palettes (Practice preserves original reference palette). */
void race_palette(out vec3 neb_lo, out vec3 neb_mid, out vec3 neb_hi,
                  out vec3 planet_mid, out vec3 planet_hi, out vec3 planet_rim,
                  out vec3 grid_accent, out float grid_mix) {
    neb_lo      = vec3(0.010, 0.014, 0.085);
    neb_mid     = vec3(0.014, 0.105, 0.190);
    neb_hi      = vec3(0.240, 0.035, 0.200);
    planet_mid  = vec3(0.070, 0.030, 0.170);
    planet_hi   = vec3(0.380, 0.125, 0.210);
    planet_rim  = vec3(0.220, 0.450, 1.000);
    grid_accent = vec3(0.180, 0.720, 1.000);
    grid_mix    = 0.0;

    if (u_hazard_scene.z <= 0.5) return;
    int race_idx = int(floor(u_hazard_scene.y + 0.5));
    if (race_idx == 1) {
        /* Beginner: Emerald-Teal Nebula & Jade Giant */
        neb_lo      = vec3(0.006, 0.022, 0.075);
        neb_mid     = vec3(0.012, 0.145, 0.140);
        neb_hi      = vec3(0.045, 0.220, 0.160);
        planet_mid  = vec3(0.018, 0.075, 0.140);
        planet_hi   = vec3(0.085, 0.340, 0.280);
        planet_rim  = vec3(0.200, 0.920, 0.780);
        grid_accent = vec3(0.220, 0.960, 0.820);
        grid_mix    = 0.26;
    } else if (race_idx == 2) {
        /* Intermediate: Deep Violet Nebula & Amethyst Gas Giant */
        neb_lo      = vec3(0.020, 0.010, 0.095);
        neb_mid     = vec3(0.080, 0.035, 0.200);
        neb_hi      = vec3(0.280, 0.045, 0.240);
        planet_mid  = vec3(0.095, 0.028, 0.185);
        planet_hi   = vec3(0.360, 0.110, 0.340);
        planet_rim  = vec3(0.450, 0.520, 1.000);
        grid_accent = vec3(0.420, 0.740, 1.000);
        grid_mix    = 0.22;
    } else if (race_idx == 3) {
        /* Aerial: High-Altitude Sapphire-Gold Dusk */
        neb_lo      = vec3(0.008, 0.024, 0.095);
        neb_mid     = vec3(0.022, 0.135, 0.240);
        neb_hi      = vec3(0.240, 0.140, 0.045);
        planet_mid  = vec3(0.045, 0.085, 0.210);
        planet_hi   = vec3(0.390, 0.240, 0.115);
        planet_rim  = vec3(0.320, 0.800, 1.000);
        grid_accent = vec3(0.450, 0.880, 1.000);
        grid_mix    = 0.20;
    } else if (race_idx == 4) {
        /* Silly: Turquoise-Coral Nebula & Teal-Amber Giant */
        neb_lo      = vec3(0.008, 0.028, 0.080);
        neb_mid     = vec3(0.018, 0.165, 0.195);
        neb_hi      = vec3(0.275, 0.075, 0.155);
        planet_mid  = vec3(0.028, 0.110, 0.160);
        planet_hi   = vec3(0.370, 0.195, 0.150);
        planet_rim  = vec3(0.280, 0.950, 0.840);
        grid_accent = vec3(0.260, 0.960, 0.860);
        grid_mix    = 0.24;
    } else if (race_idx >= 5) {
        /* Ultimate: Obsidian-Crimson Nebula & Molten Amber Gas Giant */
        neb_lo      = vec3(0.026, 0.006, 0.048);
        neb_mid     = vec3(0.145, 0.020, 0.085);
        neb_hi      = vec3(0.340, 0.085, 0.032);
        planet_mid  = vec3(0.140, 0.025, 0.060);
        planet_hi   = vec3(0.460, 0.165, 0.065);
        planet_rim  = vec3(1.000, 0.560, 0.220);
        grid_accent = vec3(0.980, 0.720, 0.340);
        grid_mix    = 0.20;
    }
}

/* Deep Space Nebula & Voronoi Starfield (matches tools/look_target/space.py lines 157-164) */
vec3 eval_space_nebula_and_stars(vec3 rd, bool include_stars) {
    vec3 neb_lo, neb_mid, neb_hi, planet_mid, planet_hi, planet_rim, grid_accent;
    float grid_mix;
    race_palette(neb_lo, neb_mid, neb_hi, planet_mid, planet_hi, planet_rim, grid_accent, grid_mix);

    /*
     * Mirror x/y so procedural space coordinates match the arcade-mirrored
     * screen orientation (where screen-right is (-1, +1, 0)).
     */
    vec3 rd_s = vec3(rd.y, rd.x, rd.z);
    vec3 p = rd_s * 2.3 + vec3(1.2, 0.7, 2.1);
    float d0 = (fbm3d(p * 1.35 + vec3(3.1, 1.7, 0.5)) - 0.45) * 0.75;
    float fac = fbm3d(p + vec3(d0, -d0 * 0.8, d0 * 0.6));

    vec3 neb = vec3(0.0008, 0.0010, 0.0035);
    if (fac > 0.44) {
        float t1 = clamp((fac - 0.44) / 0.14, 0.0, 1.0);
        neb = mix(vec3(0.0008, 0.0010, 0.0035), neb_lo, t1);
    }
    if (fac > 0.58) {
        float t2 = clamp((fac - 0.58) / 0.11, 0.0, 1.0);
        neb = mix(neb, neb_mid, t2);
    }
    if (fac > 0.69) {
        float t3 = clamp((fac - 0.69) / 0.12, 0.0, 1.0);
        neb = mix(neb, neb_hi, t3);
    }

    if (!include_stars) {
        return neb;
    }

    /* Fast 2x2x2 3D Voronoi cellular stars */
    vec3 sp = rd_s * 195.0;
    vec3 base_cell = floor(sp - 0.5);
    float min_d = 1.0;
    float star_rnd = 0.0;
    for (int z = 0; z <= 1; ++z) {
        for (int y = 0; y <= 1; ++y) {
            for (int x = 0; x <= 1; ++x) {
                vec3 cid = base_cell + vec3(float(x), float(y), float(z));
                vec3 pt = vec3(
                    hash13(cid),
                    hash13(cid + vec3(19.1, 7.3, 3.7)),
                    hash13(cid + vec3(5.3, 29.7, 11.9))
                );
                float d = length(cid + pt - sp);
                if (d < min_d) {
                    min_d = d;
                    star_rnd = pt.x;
                }
            }
        }
    }
    float st = clamp((0.058 - min_d) / 0.058, 0.0, 1.0);
    float star_val = pow(st, 3.0) * 7.0 * step(0.42, star_rnd);
    vec3 star_col = mix(vec3(0.75, 0.85, 1.0), vec3(1.0, 0.90, 0.78), fract(star_rnd * 13.7));
    return neb + star_col * star_val;
}

/* Ray-Traced Banded Gas Giant Planet (matches tools/look_target/space.py lines 168-175) */
vec3 eval_space_background(vec3 ro, vec3 rd, vec3 L, bool include_stars) {
    vec3 bg = eval_space_nebula_and_stars(rd, include_stars);

    /*
     * Derive camera view basis from the active camera eye-to-marble vector so
     * the banded gas giant remains anchored in the lower-right frame under
     * arcade (30-deg), wide, and legacy camera profiles alike.
     * Note: commit 5c37c3e mirrored mat4_look_at horizontally so screen-right
     * in world space is normalize(vec3(-1.0, 1.0, 0.0)).
     */
    vec3 cam_rel = ro - u_marble_pos_radius.xyz;
    float cam_xy = max(length(cam_rel.xy), 1.0);
    float cam_z_ratio = clamp(cam_rel.z / cam_xy, 0.50, 0.90);
    vec3 view_dir  = normalize(vec3(-0.70710678, -0.70710678, -cam_z_ratio));
    vec3 right_dir = normalize(vec3(-1.0, 1.0, 0.0));
    vec3 up_dir    = normalize(cross(right_dir, view_dir)); /* Screen UP (+Z) */

    /* Planet center at T + view*900 + right*175 + up*(-112), radius = 115 (space.py line 169) */
    vec3 target_origin = ro + view_dir * length(cam_rel);
    vec3 p_center = target_origin + view_dir * 900.0 + right_dir * 175.0 - up_dir * 112.0;
    float p_rad = 115.0;

    vec3 oc = ro - p_center;
    float b = dot(oc, rd);
    float c = dot(oc, oc) - p_rad * p_rad;
    float h = b * b - c;
    if (h > 0.0) {
        float t = -b - sqrt(h);
        if (t > 0.0) {
            vec3 hit = ro + rd * t;
            vec3 Np = normalize((hit - p_center) / p_rad);

            /*
             * Latitude bands around a tilted pole. The pole must stay well away from the
             * view axis, or the bands turn into a bullseye facing the camera.
             */
            vec3 pole = normalize(right_dir * -0.46 + up_dir * 0.78 - view_dir * 0.42);
            float lat = dot(Np, pole);
            vec3 band_p = (Np - pole * lat) * 1.3 + pole * lat * 15.0 + vec3(2.1, 0.9, 1.3);
            float d_turb = (fbm3d(band_p * 0.7) - 0.48) * 0.45;
            float n_fac = clamp(fbm3d(band_p + vec3(d_turb)) + 0.10 * sin(lat * 26.0 + d_turb * 4.0), 0.0, 1.0);

            vec3 neb_lo, neb_mid, neb_hi, planet_mid, planet_hi, planet_rim, grid_accent;
            float grid_mix;
            race_palette(neb_lo, neb_mid, neb_hi, planet_mid, planet_hi, planet_rim, grid_accent, grid_mix);

            vec3 p_col = vec3(0.012, 0.008, 0.050);
            if (n_fac > 0.30) {
                p_col = mix(vec3(0.012, 0.008, 0.050), planet_mid, clamp((n_fac - 0.30) / 0.18, 0.0, 1.0));
            }
            if (n_fac > 0.48) {
                p_col = mix(p_col, planet_hi, clamp((n_fac - 0.48) / 0.22, 0.0, 1.0));
            }

            vec3 L_planet = normalize(vec3(L.y, L.x, L.z));
            float ndotl = max(dot(Np, L_planet), 0.0);
            float ndotv = max(dot(Np, -rd), 0.0);
            float fresnel_rim = pow(clamp(1.0 - ndotv, 0.0, 1.0), 3.4) * 1.15;
            vec3 planet_lit = p_col * (0.04 + 0.72 * ndotl) + planet_rim * fresnel_rim * (0.20 + 0.80 * smoothstep(-0.25, 0.55, dot(Np, L_planet)));
            return planet_lit;
        }
    }
    return bg;
}

/* Returns the distance along a ray to a sphere, or a negative value on a miss. */
float ray_sphere(vec3 origin, vec3 dir, vec3 center, float radius) {
    vec3 oc = origin - center;
    float b = dot(oc, dir);
    float h = b * b - (dot(oc, oc) - radius * radius);
    if (h < 0.0) return -1.0;
    return -b - sqrt(h);
}

float sample_shadow_pcf(vec4 light_clip, vec3 N, vec3 L) {
    vec3 proj = light_clip.xyz / light_clip.w;
    vec2 uv = proj.xy * 0.5 + 0.5;
    uv.y = 1.0 - uv.y;
    if (uv.x <= 0.003 || uv.x >= 0.997 || uv.y <= 0.003 || uv.y >= 0.997 ||
        proj.z <= 0.0 || proj.z >= 1.0) {
        return 1.0;
    }

    float ndotl = max(dot(N, L), 0.0);
    float bias = max(0.0020 * (1.0 - ndotl), 0.0005);
    vec2 texel = 1.0 / vec2(textureSize(u_shadow_tex, 0));
    float ign = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
    float angle_off = ign * 6.2831853;

    float sum = 0.0;
    const int TAPS = 8;
    for (int i = 0; i < TAPS; ++i) {
        float r = sqrt((float(i) + 0.5) / float(TAPS)) * 1.7;
        float theta = float(i) * 2.3999632 + angle_off;
        vec2 offset = vec2(cos(theta), sin(theta)) * r * texel;
        float d = texture(u_shadow_tex, uv + offset).r;
        sum += (proj.z - bias <= d) ? 1.0 : 0.0;
    }
    return mix(0.15, 1.0, sum / float(TAPS));
}

float D_GGX(float NdotH, float roughness) {
    float a = roughness * roughness;
    float a2 = a * a;
    float d = (NdotH * NdotH) * (a2 - 1.0) + 1.0;
    return a2 / max(PI * d * d, 0.00001);
}

float G_Smith(float NdotV, float NdotL, float roughness) {
    float r = roughness + 1.0;
    float k = (r * r) / 8.0;
    float gv = NdotV / (NdotV * (1.0 - k) + k);
    float gl = NdotL / (NdotL * (1.0 - k) + k);
    return gv * gl;
}

vec3 F_Schlick(float cosTheta, vec3 F0) {
    return F0 + (1.0 - F0) * pow(clamp(1.0 - cosTheta, 0.0, 1.0), 5.0);
}

void main() {
    vec3 ro = u_camera_pos_time.xyz;
    vec3 V_vec = ro - v_world_pos;
    vec3 V = normalize(V_vec);
    vec3 L = normalize(u_light_dir_speed.xyz);
    int mat_id = int(floor(v_color_mat.w + 0.5));

    /* --- Background Space Nebula, Stars & Banded Gas Giant Planet --- */
    if (mat_id == 7) {
        vec3 rd = normalize(v_world_pos - ro);
        out_hdr = vec4(eval_space_background(ro, rd, L, true), 1.0);
        return;
    }

    vec3 N = normalize(v_normal);
    vec3 T;
    vec3 B;
    if (N.z > 0.12) {
        /* Align tangent/bitangent with slope-projected +X/+Y so tile bevels follow banked slopes smoothly */
        T = normalize(vec3(1.0, 0.0, -N.x / N.z));
        B = normalize(vec3(0.0, 1.0, -N.y / N.z));
    } else {
        vec3 ref_axis = (abs(N.z) > 0.5) ? vec3(0.0, 1.0, 0.0) : vec3(0.0, 0.0, 1.0);
        T = normalize(cross(ref_axis, N));
        B = cross(N, T);
    }

    vec3 seg_col = v_color_mat.rgb;
    if (mat_id <= 2 && u_hazard_scene.z > 0.5) {
        vec3 neb_lo, neb_mid, neb_hi, planet_mid, planet_hi, planet_rim, grid_accent;
        float grid_mix;
        race_palette(neb_lo, neb_mid, neb_hi, planet_mid, planet_hi, planet_rim, grid_accent, grid_mix);
        seg_col = mix(seg_col, grid_accent, grid_mix);
    }
    vec3 base_color = seg_col;
    float roughness = 0.14;
    float metallic = 0.30;
    float clearcoat = 1.0;
    float clearcoat_roughness = 0.03;
    vec3 emissive = vec3(0.0);
    vec3 local_spill = vec3(0.0);
    vec3 L_eff = L;
    float slope_light_mod = 1.0;

    if (mat_id <= 3) {
        /*
         * Dark Gloss Checker Panels + Glowing Tron Grid Gaps (space.py lines 40-64):
         * gap = 0.035, ch = 0.030 chamfer bevel.
         * On banked corners and steep funnels, v_uv follows the 3D sloped vertices and
         * blends in a 0.5m sub-tile contour grid plus directional bank lighting.
         */
        vec2 tuv = fract(v_uv);
        vec2 c_dist = abs(tuv - 0.5);
        float min_edge = 0.5 - max(c_dist.x, c_dist.y);
        const float gap = 0.028;
        const float ch  = 0.022;

        float slope_mag = length(N.xy);
        float is_sloped = smoothstep(0.045, 0.160, slope_mag);
        float steep_facet = smoothstep(0.44, 0.68, slope_mag);
        float diag_bank = clamp(abs(N.x) * abs(N.y) * 5.5 + smoothstep(0.56, 0.78, slope_mag), 0.0, 1.0);
        vec2 sub_uv = fract(v_uv * 2.0);
        vec2 sub_dist = abs(sub_uv - 0.5);
        float sub_edge = 0.5 - max(sub_dist.x, sub_dist.y);
        /* 0.25m (1 arcade source-cell) facet grid for steep pyramids, cones & wave ramps */
        vec2 cell_uv = fract(v_uv * 4.0);
        vec2 cell_dist = abs(cell_uv - 0.5);
        float cell_edge = 0.5 - max(cell_dist.x, cell_dist.y);

        /*
         * Visual calibration / judgment for slope-directional facet contrast:
         * On flat and gentle decks, preserve the dark glossy Tron/WipEout
         * checker panels and hot neon grid lines matching practice_space_target_1080p.png.
         * On sloped facets (pyramids, cones, wave ramps, banked chute walls),
         * keep the dark glossy floor aesthetic while shading each facet by its
         * normalized slope azimuth:
         *   - lat_aspect: screen-left (+X - Y) vs screen-right (-X + Y) facet azimuth.
         *   - pitch_aspect: screen-down forward slope (+X + Y) vs uphill back-slope (-X - Y).
         */
        float inv_slope    = 1.0 / max(slope_mag, 0.08);
        float lat_aspect   = clamp((N.x - N.y) * 0.70710678 * inv_slope, -1.0, 1.0);
        float pitch_aspect = clamp((N.x + N.y) * 0.70710678 * inv_slope, -1.0, 1.0);
        float arcade_lit   = clamp(0.72 * lat_aspect + 0.42 * pitch_aspect, -1.0, 1.0);
        float sun_face     = clamp(arcade_lit, 0.0, 1.0);
        float shadow_face  = clamp(-arcade_lit, 0.0, 1.0);
        if (mat_id <= 2 && is_sloped > 0.001) {
            L_eff = normalize(mix(L, vec3(0.58, -0.34, 0.74), is_sloped));
            slope_light_mod = mix(1.0,
                                  mix(0.22, 1.25, sun_face) * (1.0 - 0.72 * shadow_face),
                                  is_sloped);
        }

        vec2 tile_id = floor(v_uv);
        float checker = mod(tile_id.x + tile_id.y, 2.0);
        bool is_flag_banner = (mat_id == 3) && (abs(N.z) < 0.5);

        if (min_edge < gap && !is_flag_banner) {
            /* Recessed glowing Tron Grid Line between tiles (hot neon line contrast) */
            base_color = vec3(0.0);
            roughness = 0.50;
            metallic = 0.0;
            clearcoat = 0.0;
            /* Soft distance falloff across the gap for anti-aliased glowing lines */
            float core = 1.0 - smoothstep(gap * 0.15, gap, min_edge);
            vec3 grid_tint = (mat_id == 3)
                                 ? mix(seg_col, vec3(1.00, 0.82, 0.24), 0.35 * u_finish_state.x)
                                 : seg_col;
            float goal_boost = (mat_id == 3) ? (0.85 + 0.55 * u_finish_state.x) : 1.0;
            float slope_gap_fade = (mat_id <= 2)
                                       ? mix(1.0, 0.78 + 0.32 * sun_face, is_sloped)
                                       : 1.0;
            emissive = (grid_tint * mix(2.50, 4.75, core) + vec3(1.25) * core * core * core) *
                       goal_boost * slope_gap_fade;
        } else {
            /* Dark Gloss Checker Panels: deep obsidian panelA vs dark tinted panelB */
            if (mat_id == 3) {
                /* High-Contrast Racing Checkered Finish Surface (keep white tiles below bloom threshold 1.0!) */
                float sub_chk;
                if (is_flag_banner) {
                    vec2 fuv = fract(v_uv * 2.0);
                    vec2 fw2 = clamp(fwidth(v_uv * 2.0), 0.001, 0.25);
                    float cx = smoothstep(0.5 - fw2.x, 0.5 + fw2.x, fuv.x);
                    float cy = smoothstep(0.5 - fw2.y, 0.5 + fw2.y, fuv.y);
                    sub_chk = cx + cy - 2.0 * cx * cy;
                } else {
                    vec2 chk_id = floor(v_uv * 2.0);
                    sub_chk = mod(chk_id.x + chk_id.y, 2.0);
                }
                base_color = mix(vec3(0.36, 0.38, 0.42), vec3(0.004, 0.005, 0.009), sub_chk);
                roughness = mix(0.14, 0.08, sub_chk);
                metallic = mix(0.05, 0.25, sub_chk);
                emissive = mix(vec3(0.025, 0.032, 0.042), vec3(0.0), sub_chk);
                clearcoat = 1.0;
            } else {
                vec3 panel_a = seg_col * 0.008 + vec3(0.0008, 0.0012, 0.0030);
                vec3 panel_b = seg_col * 0.028 + vec3(0.0015, 0.0028, 0.0065);
                vec3 emit_a  = seg_col * 0.002;
                vec3 emit_b  = seg_col * 0.007;
                float chk_sel = (checker < 0.5) ? 0.0 : 1.0;

                /* Preserve 1.0m checker on gentle slopes; suppress only on steep facets (pyramids/cones/chute) */
                float slope_chk = mix(chk_sel, 0.35 + 0.20 * (chk_sel - 0.5), steep_facet);
                base_color = mix(panel_a, panel_b, slope_chk);
                roughness  = mix(0.11, 0.15, slope_chk);
                metallic   = 0.35;
                emissive   = mix(emit_a, emit_b, slope_chk);

                if (is_sloped > 0.001) {
                    float chasm_dim = mix(1.0, 0.42, clamp((u_marble_pos_radius.z - v_world_pos.z - 2.2) / 3.8, 0.0, 1.0));
                    vec3 slope_mid_base = mix(seg_col * 0.009 + vec3(0.0008, 0.0016, 0.0045),
                                              seg_col * 0.018 + vec3(0.0015, 0.0032, 0.0080),
                                              clamp(pitch_aspect * 0.5 + 0.5, 0.0, 1.0));
                    vec3 slope_sun_base = mix(seg_col * 0.024 + vec3(0.0020, 0.0048, 0.0120),
                                              vec3(0.042, 0.118, 0.195),
                                              steep_facet);
                    vec3 slope_shd_base = vec3(0.0004, 0.0008, 0.0028);
                    vec3 facet_base = mix(slope_mid_base, slope_sun_base, pow(sun_face, 0.85));
                    facet_base      = mix(facet_base, slope_shd_base, pow(shadow_face, 0.75)) * chasm_dim;

                    vec3 slope_mid_emit = mix(seg_col * 0.002, seg_col * 0.005,
                                              clamp(pitch_aspect * 0.5 + 0.5, 0.0, 1.0));
                    vec3 slope_sun_emit = mix(seg_col * 0.006,
                                              vec3(0.014, 0.046, 0.078),
                                              steep_facet);
                    vec3 slope_shd_emit = vec3(0.0002, 0.0004, 0.0012);
                    vec3 facet_emit = mix(slope_mid_emit, slope_sun_emit, pow(sun_face, 0.90));
                    facet_emit      = mix(facet_emit, slope_shd_emit, pow(shadow_face, 0.80)) * chasm_dim;

                    float facet_blend = mix(is_sloped * 0.38, 1.0, steep_facet);
                    base_color = mix(base_color, facet_base * (0.76 + 0.48 * slope_chk), facet_blend);
                    emissive   = mix(emissive, facet_emit * (0.80 + 0.40 * slope_chk), facet_blend);
                    roughness  = mix(roughness, mix(0.22, 0.10, sun_face), steep_facet);
                    metallic   = mix(metallic, mix(0.25, 0.52, sun_face), steep_facet);

                    /* Crisp 0.25m (1 arcade source-cell) contour lines on steep facets (pyramids, cones, chute banks) */
                    float cell_fw = clamp(max(fwidth(v_uv.x), fwidth(v_uv.y)) * 0.35, 0.008, 0.045);
                    float cell_line = (1.0 - smoothstep(0.005, 0.018 + cell_fw, cell_edge)) * steep_facet;
                    vec3 cell_line_col = mix(seg_col * 0.38 + vec3(0.02, 0.06, 0.14),
                                             seg_col * 1.35 + vec3(0.28, 0.68, 0.86),
                                             sun_face) * chasm_dim;
                    emissive += cell_line_col * cell_line * (0.45 + 0.75 * sun_face);
                    local_spill += mix(vec3(0.0005, 0.0015, 0.005),
                                       vec3(0.008, 0.024, 0.042) * steep_facet,
                                       sun_face) * is_sloped * chasm_dim;
                }
                clearcoat = mix(0.85, 0.45 + 0.45 * sun_face, steep_facet);
            }

            if (!is_flag_banner) {
                /* 3D Chamfered Tile Edge Bevel (ch = 0.022) + Focused Light Spill from Tron Grid Gap */
                float spill_scale = (mat_id == 3) ? 0.22 : (1.0 - 0.35 * is_sloped);
                if (min_edge < gap + ch) {
                    float bt = clamp((min_edge - gap) / ch, 0.0, 1.0);
                    vec2 bgrad = sign(tuv - 0.5) * smoothstep(0.5 - (gap + ch), 0.5 - gap, c_dist);
                    N = normalize(N + (T * bgrad.x + B * bgrad.y) * (1.0 - bt) * 0.78 * (1.0 - 0.50 * is_sloped));
                    local_spill += seg_col * (1.0 - bt) * 0.42 * spill_scale;
                }
                /* Tightly focused neon radiosity spill right beside the glowing Tron grid gap */
                float grid_spill = exp(-(min_edge - gap) * 24.0);
                local_spill += seg_col * grid_spill * 0.08 * spill_scale;

                /* Banked-corner & funnel 0.5m slope-contour sub-grid + azimuthal bank lighting */
                if (diag_bank > 0.01) {
                    float sub_line = (1.0 - smoothstep(gap * 0.25, gap * 1.2, sub_edge)) * diag_bank;
                    emissive += (seg_col * 0.85 + vec3(0.20) * sub_line) * sub_line * (0.28 + 0.55 * sun_face);
                }
            }
        }
    } else if (mat_id == 4) {
        if (seg_col.r > seg_col.g * 2.5) {
            /*
             * Practice Red-Neon / Brushed-Chrome Tubular Obstacle Bar:
             * Deep crimson-red cylindrical tube with a crisp specular/neon top ridge
             * and periodic dark-chrome coupler bands along v_uv.x.
             */
            float top_mask = smoothstep(-0.15, 0.92, N.z);
            float ridge = pow(clamp(N.z, 0.0, 1.0), 3.2);
            float coupler = 1.0 - smoothstep(0.018, 0.055, abs(fract(v_uv.x * 2.0) - 0.5));
            base_color = mix(vec3(0.42, 0.018, 0.025), vec3(0.08, 0.09, 0.12), coupler);
            roughness  = mix(0.11, 0.18, coupler);
            metallic   = mix(0.35, 0.92, coupler);
            clearcoat  = 1.0;
            clearcoat_roughness = 0.025;
            emissive = mix(
                vec3(1.15, 0.05, 0.07) * (0.28 + 0.72 * top_mask) +
                vec3(0.62, 0.18, 0.14) * ridge,
                vec3(0.06, 0.02, 0.02),
                coupler
            );
            local_spill += vec3(0.24, 0.02, 0.03) * (0.35 + 0.65 * top_mask);
        } else {
            /*
             * Dark Obsidian Parapet / Perimeter Rail with Hot Neon Top Rim:
             * Keep the vertical skirt dark metallic gunmetal so step risers and
             * parapet side walls read as dark architectural steps with directional
             * contrast, while lighting the top lip at hot neon intensity.
             */
            float wall_az = clamp((N.x - N.y) * 0.70710678 * 0.5 + 0.5, 0.0, 1.0);
            base_color = mix(vec3(0.004, 0.006, 0.012), vec3(0.016, 0.028, 0.046), wall_az);
            roughness = 0.18;
            metallic = 0.88;
            clearcoat = 0.65;
            float uv_y = clamp(v_uv.y, 0.0, 1.0);
            float top_mask = smoothstep(0.45, 0.92, N.z);
            float fw_r = clamp(fwidth(v_uv.y) * 1.65, 0.0, 0.45);
            float top_core = smoothstep(0.94 + fw_r, 0.14, abs(uv_y - 0.5) * 2.0);
            float top_wire = top_core * top_mask;
            emissive = seg_col * (0.010 + 0.022 * wall_az + 3.85 * top_wire) +
                       vec3(1.15) * pow(top_wire, 2.2);
        }
    } else if (mat_id == 5) {
        /* Arcade Bumper Glossy Clearcoated Dome (space.py line 129) */
        base_color = seg_col * 0.55;
        roughness = 0.07;
        metallic = 0.0;
        clearcoat = 1.0;
        clearcoat_roughness = 0.02;
        emissive = seg_col * 0.35;
    } else if (mat_id == 6) {
        /* Sheer Dark Metallic Hull, Step Risers & Tapered Floating Underside */
        float wall_az = clamp((N.x - N.y) * 0.70710678 * 0.5 + 0.5, 0.0, 1.0);
        base_color = mix(vec3(0.005, 0.007, 0.014), vec3(0.016, 0.026, 0.042), wall_az);
        roughness = 0.22;
        metallic = 0.92;
        clearcoat = 0.45;
        /* Colored light spill on the dark metallic hull from the 5 horizontal neon bands */
        float dz = v_uv.y; /* vertical distance below deck lip (0..3), or 3..4 on tapered hull */
        if (dz > 0.0 && dz < 2.98) {
            float d_band = min(
                min(abs(dz - 0.55), abs(dz - 1.05)),
                min(min(abs(dz - 1.55), abs(dz - 2.05)), abs(dz - 2.50))
            );
            local_spill += seg_col * exp(-d_band * 14.0) * (0.08 + 0.14 * wall_az);
        } else if (dz >= 2.98) {
            /* Sleek Dark-Metallic Tapered WipEout Underside Hull (space.py line 48: base=(.006,.006,.009), rough=.35, metal=1.0) */
            float t_taper = clamp(dz - 3.0, 0.0, 1.0);
            base_color = vec3(0.006, 0.007, 0.011);
            roughness = 0.42;
            metallic = 0.25;
            clearcoat = 0.0;
            /* Two-tone dark metallic facet shading so the hull silhouette & central ridge read against space */
            float facet_tone = (N.x > 0.2) ? 1.0 : ((N.y < -0.2) ? 0.55 : 0.35);
            local_spill += (vec3(0.018, 0.028, 0.046) + seg_col * 0.038) * facet_tone;
            /* Subtle reflection of the lowest hull band near the top of the taper */
            local_spill += seg_col * exp(-t_taper * 4.5) * 0.08;
            /* Subtle metallic ridge highlight along the tapered facet seam */
            float edge_d = 0.5 - abs(fract(v_uv.x) - 0.5);
            float seam = 1.0 - smoothstep(0.0, 0.024, edge_d);
            local_spill += (seg_col * 0.16 + vec3(0.04, 0.06, 0.10)) * seam;
            /* Tightly focused thruster engine glow right at the bottom tip (t_taper -> 1.0) */
            float tip_prox = 1.0 - t_taper;
            local_spill += seg_col * exp(-tip_prox * 10.0) * 0.28;
            emissive += (seg_col * 1.4 + vec3(0.18, 0.26, 0.38)) * exp(-tip_prox * 18.0);
        }
    } else if (mat_id == 8) {
        /* WipEout Speed-Pad Chevron on Ramps (space.py line 106: (1.0, 0.42, 0.05) * 5.0) */
        base_color = vec3(0.05, 0.05, 0.05);
        roughness = 0.20;
        metallic = 0.0;
        clearcoat = 0.6;
        /* Light runs along the route, so the direction is unmistakable. */
        float chase = fract(u_camera_pos_time.w * 0.9 - v_uv.x);
        emissive = vec3(1.0, 0.42, 0.05) * (1.3 + 4.2 * exp(-chase * 5.0));
    } else if (mat_id == 9) {
        /* Glowing Hull Light Bands, Thruster Engine Tips, Bumper Rings & Light-Cycle Trail */
        base_color = vec3(0.01, 0.01, 0.015);
        roughness = 0.30;
        metallic = 0.0;
        clearcoat = 0.0;
        emissive = seg_col;
    }

    /* --- Hero Blue Glass Marble & Black Steelie Shadows, Reflections & Caustics --- */
    vec3 m_pos = u_marble_pos_radius.xyz;
    float mr = u_marble_pos_radius.w;
    vec3 s_pos = u_goal_pos_radius.xyz;
    float sr = u_goal_pos_radius.w;
    float contact_ao = 1.0;
    float sphere_shadow = 1.0;

    if (N.z > 0.25 && mat_id <= 3) {
        /* 1. Hero Marble Grounded Contact Shadow & Sun Cast Shadow */
        float vert_m = m_pos.z - v_world_pos.z;
        float horiz_m = length(v_world_pos.xy - m_pos.xy);
        if (vert_m > -0.15 && vert_m < mr * 3.5) {
            float h_f = clamp(1.0 - (vert_m - mr) / (mr * 2.2), 0.0, 1.0);
            float rn = horiz_m / (mr * 1.15);
            if (rn < 1.0) {
                contact_ao *= 1.0 - 0.72 * pow(1.0 - rn * rn, 1.5) * h_f;
            }
        }

        vec3 ray_m = m_pos - v_world_pos;
        float proj_m = dot(ray_m, L);
        if (proj_m > 0.0 && proj_m < mr * 4.5 && dot(N, L) > 0.0) {
            float d_ray = length(ray_m - L * proj_m);
            if (d_ray < mr * 1.05) {
                float att = exp(-max(0.0, proj_m - mr) * 0.45);
                float occ = (1.0 - smoothstep(mr * 0.30, mr * 1.05, d_ray)) * att;
                sphere_shadow *= mix(1.0, 0.25, occ);
            }
        }

        /* 2. Black Steelie Contact Shadow & Cast Shadow */
        if (sr > 0.01) {
            float vert_s = s_pos.z - v_world_pos.z;
            float horiz_s = length(v_world_pos.xy - s_pos.xy);
            if (vert_s > -0.15 && vert_s < sr * 2.5) {
                float rn_s = horiz_s / (sr * 1.18);
                if (rn_s < 1.0) {
                    contact_ao *= 1.0 - 0.88 * pow(1.0 - rn_s * rn_s, 1.5);
                }
            }
            vec3 ray_s = s_pos - v_world_pos;
            float proj_s = dot(ray_s, L);
            if (proj_s > 0.0 && proj_s < sr * 4.5 && dot(N, L) > 0.0) {
                float d_ray_s = length(ray_s - L * proj_s);
                if (d_ray_s < sr * 1.05) {
                    float occ_s = 1.0 - smoothstep(sr * 0.35, sr * 1.05, d_ray_s);
                    sphere_shadow *= mix(1.0, 0.08, occ_s);
                }
            }
        }

        /* 3. Tron Light-Cycle Trail Glossy Floor Reflection */
        for (int i = 0; i < 4; ++i) {
            vec4 tp = u_trail_pos_age[i];
            if (tp.w > 0.001) {
                float td = length(v_world_pos - tp.xyz);
                float wake = exp(-td * td / (mr * mr * 1.3)) * tp.w;
                local_spill += vec3(0.08, 0.50, 1.0) * wake * 0.75;
            }
        }
    }

    /* --- Arcade Bumper Neon Ring Spill on Surrounding Glossy Tiles --- */
    for (int i = 0; i < 4; ++i) {
        vec4 bp = u_bumper_pos_rad[i];
        vec4 bc = u_bumper_col_int[i];
        if (bc.w > 0.001) {
            float d_xy = length(v_world_pos.xy - bp.xy);
            float d_z  = abs(v_world_pos.z - bp.z);
            if (d_xy < bp.w * 4.2 && d_z < 0.8) {
                float spill = exp(-max(0.0, d_xy - bp.w) * 1.85);
                local_spill += bc.rgb * spill * 0.65;
            }
        }
    }

    /* --- AAA Hazard Contact Shadows, Telegraphs, Local Light & Living Floor Interaction --- */
    for (int i = 0; i < 8; ++i) {
        if (float(i) >= u_hazard_scene.x) break;
        vec4 hp = u_hazard_pos_rad[i];
        if (hp.w <= 0.01) continue;

        vec4 hm = u_hazard_meta[i];
        vec4 ha = u_hazard_aux[i];
        int hazard_type = int(floor(hm.x + 0.5));
        int hazard_phase = int(floor(hm.y + 0.5));
        float phase_t = clamp(hm.z, 0.0, 1.0);
        float phase_edge = clamp(hm.w, 0.0, 1.0);
        float base_r = max(ha.w, 0.05);
        vec2 rel = v_world_pos.xy - hp.xy;
        float d_xy_sq = dot(rel, rel);
        float influence_r = base_r * 6.5;
        float d_deck = abs(v_world_pos.z - ha.z);

        if (N.z <= 0.25 || mat_id > 3 || d_deck > 0.72 ||
            d_xy_sq > influence_r * influence_r) {
            continue;
        }
        float d_xy = sqrt(d_xy_sq);

        /* Analytic contact/cast footprint so every creature remains grounded in Pass 2A. */
        if (hazard_type != 1) {
            float actor_height = max(0.0, hp.z - ha.z - hp.w);
            float shadow_radius = base_r * (1.05 + 0.22 * clamp(actor_height / base_r, 0.0, 2.0));
            float shadow_core = exp(-d_xy * d_xy /
                                    max(0.02, shadow_radius * shadow_radius * 0.58));
            float height_fade = exp(-actor_height * 0.48);
            contact_ao *= 1.0 - shadow_core * height_fade *
                                  ((hazard_type == 0) ? 0.72 : 0.60);
        }

        if (hazard_type == 0) {
            /* NES Emerald Marble Muncher: grounded emerald floor bounce and hop ripple. */
            float attack = (hazard_phase == 1) ? phase_t :
                           ((hazard_phase == 2 || hazard_phase == 4) ? 1.0 :
                           ((hazard_phase == 3) ? (1.0 - phase_t) : 0.15));
            float edge_flash = phase_edge * exp(-pow((d_xy - base_r * 1.45) /
                                                     max(0.05, base_r * 0.14), 2.0));
            vec3 emerald_spill = vec3(0.05, 0.84, 0.20);
            emissive += emerald_spill * edge_flash * 1.4;
            local_spill += emerald_spill * exp(-d_xy * d_xy /
                                               (base_r * base_r * 4.2)) *
                           (0.14 + 0.36 * attack);
        } else if (hazard_type == 1) {
            /* Living acid: the floor itself becomes the glossy, luminous moving pool. */
            float pool = 1.0 - smoothstep(hp.w * 0.82, hp.w * 1.12, d_xy);
            float rim = exp(-pow((d_xy - hp.w * 0.92) /
                                 max(0.035, hp.w * 0.08), 2.0));
            float ripple = 0.5 + 0.5 * sin(d_xy * 15.0 -
                                           u_camera_pos_time.w * 5.5 + phase_t * 8.0);
            float lethal = (hazard_phase == 0 || hazard_phase == 1 ||
                            hazard_phase == 3 || hazard_phase == 4) ? 1.0 : 0.72;
            vec3 acid_dark = vec3(0.002, 0.030, 0.016);
            vec3 acid_light = mix(vec3(0.08, 1.00, 0.48),
                                  vec3(0.15, 0.78, 1.00), phase_t);
            base_color = mix(base_color, acid_dark, pool * 0.88);
            roughness = mix(roughness, 0.035, pool);
            metallic = mix(metallic, 0.05, pool);
            emissive += acid_light * (pool * (0.28 + ripple * 0.32) * lethal +
                                      rim * (1.45 + phase_edge * 2.0));
            local_spill += acid_light * exp(-d_xy * d_xy /
                                            (base_r * base_r * 3.8)) * 0.48;
        } else if (hazard_type == 2) {
            /* Mechanical pop-up: readable danger target before the piston clears the deck. */
            float armed = (hazard_phase == 1) ? phase_t :
                          ((hazard_phase == 6) ? 1.0 :
                          ((hazard_phase == 3) ? (1.0 - phase_t) : 0.14));
            float ring_r = base_r * (1.10 + 0.42 *
                           sin(u_camera_pos_time.w * (2.0 + armed * 5.0)));
            float warning_ring = exp(-pow((d_xy - ring_r) /
                                          max(0.035, base_r * 0.075), 2.0));
            float crosshair = (exp(-abs(rel.x) * 15.0) +
                               exp(-abs(rel.y) * 15.0)) *
                              (1.0 - smoothstep(base_r * 0.55, base_r * 2.1, d_xy));
            vec3 warning_col = mix(vec3(1.00, 0.56, 0.06),
                                   vec3(1.00, 0.12, 0.44), armed);
            emissive += warning_col * (warning_ring * (0.32 + armed * 1.75) +
                                       crosshair * 0.16 * armed +
                                       phase_edge * warning_ring * 2.0);
            local_spill += warning_col * exp(-d_xy * d_xy /
                                             (base_r * base_r * 3.2)) *
                           (0.08 + armed * 0.42);
        }
    }

    /* --- Finish Zone Dynamic Approach Light Build-Up, Target Bullseye & Crossing Burst --- */
    if (u_finish_pos_rad.w > 0.05) {
        float g_rad = u_finish_pos_rad.w;
        float approach_glow = u_finish_state.x;
        float finish_burst  = u_finish_state.y;
        vec2  f_dir = u_finish_state.zw;
        vec2  r_dir = vec2(-f_dir.y, f_dir.x);
        vec2  rel_xy = v_world_pos.xy - u_finish_pos_rad.xy;
        float along_f  = dot(rel_xy, f_dir);
        float across_r = dot(rel_xy, r_dir);
        float d_goal   = length(rel_xy);
        float dz_goal  = v_world_pos.z - u_finish_pos_rad.z;

        if (d_goal < g_rad * 4.5 && abs(dz_goal) < 3.5) {
            /* 1. Floor Target Bullseye Rings, Threshold Line & Focused Proximity Glow */
            if (N.z > 0.25 && mat_id == 3 && abs(dz_goal) < 0.015) {
                float ring_outer = exp(-pow((d_goal - g_rad) / 0.065, 2.0));
                float ring_inner = exp(-pow((d_goal - g_rad * 0.48) / 0.055, 2.0));
                float sonar_p = fract(d_goal / (g_rad * 1.15) + u_camera_pos_time.w * (0.85 + 1.85 * approach_glow));
                float sonar_r = exp(-pow((sonar_p - 0.5) * 5.5, 2.0)) * (1.0 - smoothstep(g_rad * 0.15, g_rad * 1.8, d_goal));
                vec3 ring_col = mix(vec3(0.10, 0.95, 0.82), vec3(1.00, 0.78, 0.16), max(ring_inner, 0.50 * approach_glow));
                emissive += ring_col * (ring_outer * 0.55 + ring_inner * 0.65 + sonar_r * (0.15 + 0.35 * approach_glow)) *
                            (0.45 + 0.55 * approach_glow);

                /* Focused Finish Line Threshold Glow directly beneath the 3D Gate Arch */
                float d_thresh = abs(along_f + g_rad * 0.72);
                if (d_thresh < 0.42 && abs(across_r) < g_rad * 2.2) {
                    float th_glow = exp(-d_thresh * 8.0);
                    emissive += mix(vec3(0.12, 0.96, 0.84), vec3(1.00, 0.80, 0.18), 0.55 * approach_glow) *
                                th_glow * (0.15 + 0.35 * approach_glow);
                }
            }

            /* 2. 3D Finish Gate Arch Neon Energy Build-Up (keep dark metal mat_id==6 dark & solid!) */
            if (dz_goal > 0.05 && d_goal < g_rad * 3.2) {
                float arch_wave = 0.5 + 0.5 * sin(dz_goal * 5.2 - abs(across_r) * 2.0 -
                                                  u_camera_pos_time.w * (3.2 + 7.5 * approach_glow));
                if (mat_id == 4 || mat_id == 9) {
                    emissive *= (1.0 + (0.45 + 0.75 * arch_wave) * approach_glow);
                } else if (mat_id == 6) {
                    /* Keep gate pylons & gantry dark obsidian gunmetal so the arch silhouette pops */
                    base_color = vec3(0.008, 0.010, 0.016);
                    roughness = 0.20;
                    metallic = 0.90;
                    local_spill = vec3(0.015, 0.028, 0.042) +
                                  mix(vec3(0.04, 0.28, 0.26), vec3(0.32, 0.24, 0.06), arch_wave) *
                                  (0.18 + 0.35 * approach_glow);
                }
            }

            /* 3. Crisp Payoff Light Burst & Expanding Celebration Shockwave Rings When Crossing */
            if (finish_burst > 0.001 && (mat_id == 3 || mat_id == 4 || mat_id == 9)) {
                float flash = exp(-finish_burst * 3.5) * exp(-d_goal * 0.55);
                float w_rad1 = mod(finish_burst * 4.8, g_rad * 3.6);
                float w_rad2 = mod(finish_burst * 4.8 + g_rad * 1.8, g_rad * 3.6);
                float w_ring1 = exp(-pow((d_goal - w_rad1) / 0.14, 2.0)) * (1.0 - w_rad1 / (g_rad * 3.6));
                float w_ring2 = exp(-pow((d_goal - w_rad2) / 0.14, 2.0)) * (1.0 - w_rad2 / (g_rad * 3.6));
                vec3 burst_col = vec3(1.00, 0.82, 0.18) * (flash * 1.6 + w_ring1 * 2.6) +
                                 vec3(0.12, 0.94, 1.00) * (flash * 1.1 + w_ring2 * 2.4) +
                                 vec3(1.00, 0.24, 0.68) * (w_ring1 * w_ring2 * 3.0);
                emissive += burst_col;
            }
        }
    }

    /* --- Cook-Torrance Dual-Lobe (Base + Clearcoat) GGX Direct White Sun Key Light --- */
    vec3 H = normalize(V + L);
    float NdotL = max(dot(N, L), 0.0);
    float NdotL_diff = max(dot(N, L_eff), 0.0);
    float NdotV = max(dot(N, V), 0.001);
    float NdotH = max(dot(N, H), 0.0);
    float VdotH = max(dot(V, H), 0.0);

    vec3 F0 = mix(vec3(0.04), base_color, metallic);
    vec3 F = F_Schlick(VdotH, F0);
    float D = D_GGX(NdotH, roughness);
    float G = G_Smith(NdotV, NdotL, roughness);
    vec3 specular = (D * G * F) / max(4.0 * NdotV * NdotL, 0.001);

    float Fc = (0.04 + 0.96 * pow(clamp(1.0 - VdotH, 0.0, 1.0), 5.0)) * clearcoat;
    float Dc = D_GGX(NdotH, clearcoat_roughness);
    float Gc = G_Smith(NdotV, NdotL, clearcoat_roughness);
    float spec_coat = (Dc * Gc * Fc) / max(4.0 * NdotV * NdotL, 0.001);

    vec3 kD = (vec3(1.0) - F) * (1.0 - metallic) * (1.0 - Fc);
    vec3 diffuse = kD * base_color / PI;

    float shadow = sample_shadow_pcf(v_light_clip, N, L) * sphere_shadow;
    /* Crisp white-blue key light (space.py line 177: energy = 2.2, color = (.92, .94, 1.0)) */
    vec3 sun_radiance = vec3(2.15, 2.20, 2.35);
    vec3 direct = (diffuse * NdotL_diff * slope_light_mod +
                   (specular * (1.0 - Fc) + vec3(spec_coat)) * NdotL * 0.45) *
                  sun_radiance * shadow;

    /* --- Deep Space Nebula & Planet Gloss Reflections (IBL) --- */
    vec3 R = reflect(-V, N);
    vec3 F_ibl = F0 + (max(vec3(1.0 - roughness), F0) - F0) * pow(clamp(1.0 - NdotV, 0.0, 1.0), 5.0);
    float Fc_ibl = (0.04 + 0.96 * pow(clamp(1.0 - NdotV, 0.0, 1.0), 5.0)) * clearcoat;
    vec3 kD_ibl = (vec3(1.0) - F_ibl) * (1.0 - metallic) * (1.0 - Fc_ibl);

    vec3 env_refl = eval_space_nebula_and_stars(R, false) * ((N.z < -0.1) ? 0.12 : 0.42);
    float glass_sheen = 0.0;
    if (mat_id <= 3 && N.z > 0.25) {
        if (sr > 0.01) {
            float hit_s = ray_sphere(v_world_pos + N * 0.002, R, s_pos, sr);
            if (hit_s > 0.0) {
                env_refl = vec3(0.012, 0.012, 0.016);
            }
        }
        glass_sheen = 0.035;
    }
    vec3 ibl_diff = kD_ibl * base_color * vec3(0.18, 0.20, 0.28);
    vec3 ibl_spec = (env_refl * mix(F_ibl, F0, roughness * 0.4) * (1.0 - Fc_ibl) +
                     env_refl * max(Fc_ibl, glass_sheen)) * slope_light_mod;

    vec3 color = (ibl_diff + ibl_spec + local_spill * (base_color * 1.4 + vec3(0.18))) * contact_ao +
                 direct + emissive;

    out_hdr = vec4(color, 1.0);
}
