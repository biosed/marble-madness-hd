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
    vec4 u_goal_pos_radius;
    vec4 u_bumper_pos_rad[4];
    vec4 u_bumper_col_int[4];
    vec4 u_trail_pos_age[4];
    vec4 u_shockwave_pos_rad[4];
    vec4 u_finish_pos_rad;
    vec4 u_finish_state;
    vec4 u_hazard_pos_rad[8];
    vec4 u_hazard_meta[8];
    vec4 u_hazard_aux[8];
    vec4 u_hazard_scene;
};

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

void retro_race_palette(int race_idx,
                        out vec3 tile_a,
                        out vec3 tile_b,
                        out vec3 wall_col,
                        out vec3 trim_col) {
    /* Authentic 1984 Atari System 1 Escher pastel palettes per race */
    if (race_idx <= 0) {
        /* Practice: Rose-Pink & Periwinkle-Lavender */
        tile_a   = vec3(0.66, 0.50, 0.62);
        tile_b   = vec3(0.48, 0.48, 0.72);
        wall_col = vec3(0.24, 0.25, 0.42);
        trim_col = vec3(0.84, 0.76, 0.88);
    } else if (race_idx == 1) {
        /* Beginner: Seafoam-Mint & Sage-Cream */
        tile_a   = vec3(0.44, 0.70, 0.58);
        tile_b   = vec3(0.64, 0.76, 0.60);
        wall_col = vec3(0.18, 0.36, 0.32);
        trim_col = vec3(0.76, 0.88, 0.78);
    } else if (race_idx == 2) {
        /* Intermediate: Dusty Mauve & Slate-Periwinkle */
        tile_a   = vec3(0.66, 0.46, 0.56);
        tile_b   = vec3(0.44, 0.54, 0.70);
        wall_col = vec3(0.26, 0.20, 0.36);
        trim_col = vec3(0.82, 0.68, 0.78);
    } else if (race_idx == 3) {
        /* Aerial: Pastel Sky-Blue & Warm Sand-Cream */
        tile_a   = vec3(0.46, 0.64, 0.82);
        tile_b   = vec3(0.74, 0.70, 0.56);
        wall_col = vec3(0.22, 0.32, 0.46);
        trim_col = vec3(0.86, 0.84, 0.74);
    } else if (race_idx == 4) {
        /* Silly: Surreal Lilac-Peach & Pastel Aqua */
        tile_a   = vec3(0.74, 0.54, 0.64);
        tile_b   = vec3(0.48, 0.72, 0.68);
        wall_col = vec3(0.32, 0.24, 0.42);
        trim_col = vec3(0.88, 0.78, 0.84);
    } else {
        /* Ultimate: Ice-Silver Steel & Ochre-Sand */
        tile_a   = vec3(0.50, 0.62, 0.70);
        tile_b   = vec3(0.70, 0.66, 0.48);
        wall_col = vec3(0.18, 0.26, 0.34);
        trim_col = vec3(0.82, 0.84, 0.86);
    }
}

void main() {
    int mat_id = int(floor(v_color_mat.w + 0.5));
    if (mat_id == 7) {
        out_hdr = vec4(vec3(0.005, 0.006, 0.010), 1.0);
        return;
    }

    vec3 ro = u_camera_pos_time.xyz;
    vec3 V = normalize(ro - v_world_pos);
    vec3 L = normalize(u_light_dir_speed.xyz);
    vec3 N = normalize(v_normal);
    vec3 T;
    vec3 B;
    if (N.z > 0.12) {
        T = normalize(vec3(1.0, 0.0, -N.x / N.z));
        B = normalize(vec3(0.0, 1.0, -N.y / N.z));
    } else {
        vec3 ref_axis = (abs(N.z) > 0.5) ? vec3(0.0, 1.0, 0.0) : vec3(0.0, 0.0, 1.0);
        T = normalize(cross(ref_axis, N));
        B = cross(N, T);
    }

    int race_idx = (u_hazard_scene.z > 0.5) ? int(floor(u_hazard_scene.y + 0.5)) : 0;
    vec3 r_tile_a, r_tile_b, r_wall, r_trim;
    retro_race_palette(race_idx, r_tile_a, r_tile_b, r_wall, r_trim);

    vec3 base_color = r_wall;
    vec3 L_eff = L;
    float slope_light_mod = 1.0;
    float spec_strength = 0.06;

    if (mat_id <= 3) {
        vec2 tuv = fract(v_uv);
        vec2 c_dist = abs(tuv - 0.5);
        float min_edge = 0.5 - max(c_dist.x, c_dist.y);
        const float gap = 0.028;
        const float ch = 0.022;
        float slope_mag = length(N.xy);
        float is_sloped = smoothstep(0.045, 0.160, slope_mag);
        float steep_facet = smoothstep(0.44, 0.68, slope_mag);
        vec2 cell_uv = fract(v_uv * 4.0);
        vec2 cell_dist = abs(cell_uv - 0.5);
        float cell_edge = 0.5 - max(cell_dist.x, cell_dist.y);
        float inv_slope = 1.0 / max(slope_mag, 0.08);
        float lat_aspect = clamp((N.x - N.y) * 0.70710678 * inv_slope, -1.0, 1.0);
        float pitch_aspect = clamp((N.x + N.y) * 0.70710678 * inv_slope, -1.0, 1.0);
        float arcade_lit = clamp(0.72 * lat_aspect + 0.42 * pitch_aspect, -1.0, 1.0);
        float sun_face = clamp(arcade_lit, 0.0, 1.0);
        float shadow_face = clamp(-arcade_lit, 0.0, 1.0);
        vec2 tile_id = floor(v_uv);
        float checker = mod(tile_id.x + tile_id.y, 2.0);
        bool is_flag_banner = (mat_id == 3) && (abs(N.z) < 0.5);

        if (min_edge < gap && !is_flag_banner) {
            base_color = vec3(0.045, 0.052, 0.078);
            spec_strength = 0.0;
        } else if (mat_id == 3) {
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
            base_color = mix(vec3(0.76, 0.76, 0.74), vec3(0.04, 0.045, 0.065), sub_chk);
        } else {
            float chk_sel = (checker < 0.5) ? 0.0 : 1.0;
            float slope_chk = mix(chk_sel, 0.45 + 0.18 * (chk_sel - 0.5), steep_facet);
            vec3 flat_tile = mix(r_tile_a, r_tile_b, slope_chk);
            float cell_fw = clamp(max(fwidth(v_uv.x), fwidth(v_uv.y)) * 0.35, 0.008, 0.045);
            float cell_line = (1.0 - smoothstep(0.005, 0.018 + cell_fw, cell_edge)) *
                              max(is_sloped * 0.45, steep_facet);
            base_color = mix(flat_tile, r_wall * 0.45, cell_line * 0.65);
            if (!is_flag_banner && min_edge < gap + ch) {
                float bt = clamp((min_edge - gap) / ch, 0.0, 1.0);
                vec2 bgrad = sign(tuv - 0.5) * smoothstep(0.5 - (gap + ch), 0.5 - gap, c_dist);
                N = normalize(N + (T * bgrad.x + B * bgrad.y) * (1.0 - bt) * 0.45 * (1.0 - 0.50 * is_sloped));
                float bevel_hi = clamp((-bgrad.x + bgrad.y) * 0.5 + 0.5, 0.0, 1.0);
                base_color = mix(mix(r_wall, r_trim, bevel_hi), base_color, bt * 0.65 + 0.35);
            }
            if (is_sloped > 0.001) {
                slope_light_mod = mix(0.92, mix(0.42, 1.24, sun_face) * (1.0 - 0.52 * shadow_face), is_sloped);
                L_eff = normalize(mix(L, vec3(0.58, -0.34, 0.74), is_sloped));
            }
        }
    } else if (mat_id == 4) {
        if (v_color_mat.r > v_color_mat.g * 2.5) {
            base_color = vec3(0.76, 0.08, 0.09);
            spec_strength = 0.22;
        } else {
            float wall_az = clamp((N.x - N.y) * 0.70710678 * 0.5 + 0.5, 0.0, 1.0);
            float top_mask = smoothstep(0.45, 0.92, N.z);
            base_color = mix(mix(r_wall * 0.52, r_wall * 1.18, wall_az), r_trim, top_mask * 0.85);
        }
    } else if (mat_id == 5) {
        base_color = v_color_mat.rgb * 0.65;
        spec_strength = 0.20;
    } else if (mat_id == 8) {
        base_color = vec3(0.86, 0.62, 0.10);
    } else {
        float wall_az = clamp((N.x - N.y) * 0.70710678 * 0.5 + 0.5, 0.0, 1.0);
        float step_seam = (mat_id == 6) ? (1.0 - smoothstep(0.0, 0.06, abs(fract(v_uv.y * 2.0) - 0.5))) : 0.0;
        base_color = mix(r_wall * 0.44, r_wall * 1.12, wall_az) * (1.0 - 0.35 * step_seam);
        spec_strength = 0.03;
    }

    vec3 m_pos = u_marble_pos_radius.xyz;
    float mr = u_marble_pos_radius.w;
    vec3 s_pos = u_goal_pos_radius.xyz;
    float sr = u_goal_pos_radius.w;
    float contact_ao = 1.0;
    float sphere_shadow = 1.0;

    if (N.z > 0.25 && mat_id <= 3) {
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
        for (int i = 0; i < 8; ++i) {
            if (float(i) >= u_hazard_scene.x) break;
            vec4 hp = u_hazard_pos_rad[i];
            if (hp.w <= 0.01) continue;
            vec4 hm = u_hazard_meta[i];
            vec4 ha = u_hazard_aux[i];
            int hazard_type = int(floor(hm.x + 0.5));
            int hazard_phase = int(floor(hm.y + 0.5));
            float phase_t = clamp(hm.z, 0.0, 1.0);
            float base_r = max(ha.w, 0.05);
            vec2 rel = v_world_pos.xy - hp.xy;
            float d_xy_sq = dot(rel, rel);
            float influence_r = base_r * 6.5;
            if (abs(v_world_pos.z - ha.z) > 0.72 || d_xy_sq > influence_r * influence_r) continue;
            float d_xy = sqrt(d_xy_sq);
            if (hazard_type == 1) {
                float pool = 1.0 - smoothstep(hp.w * 0.82, hp.w * 1.12, d_xy);
                float rim = exp(-pow((d_xy - hp.w * 0.92) / max(0.035, hp.w * 0.08), 2.0));
                float ripple = 0.5 + 0.5 * sin(d_xy * 15.0 - u_camera_pos_time.w * 5.5 + phase_t * 8.0);
                base_color = mix(base_color, vec3(0.04, 0.42, 0.12), pool * 0.88);
                base_color = mix(base_color, vec3(0.28, 0.86, 0.28), pool * (0.28 + 0.25 * ripple) + rim * 0.45);
            } else {
                float actor_height = max(0.0, hp.z - ha.z - hp.w);
                float shadow_radius = base_r * (1.05 + 0.22 * clamp(actor_height / base_r, 0.0, 2.0));
                float shadow_core = exp(-d_xy * d_xy / max(0.02, shadow_radius * shadow_radius * 0.58));
                contact_ao *= 1.0 - shadow_core * exp(-actor_height * 0.48) * 0.65;
                if (hazard_type == 2) {
                    float armed = (hazard_phase == 1) ? phase_t :
                                  ((hazard_phase == 6) ? 1.0 : ((hazard_phase == 3) ? (1.0 - phase_t) : 0.14));
                    float ring_r = base_r * (1.10 + 0.42 * sin(u_camera_pos_time.w * (2.0 + armed * 5.0)));
                    float warning_ring = exp(-pow((d_xy - ring_r) / max(0.035, base_r * 0.075), 2.0));
                    vec3 warning_col = mix(vec3(0.95, 0.52, 0.08), vec3(0.95, 0.14, 0.42), armed);
                    base_color = mix(base_color, warning_col, clamp(warning_ring * (0.35 + armed * 0.45), 0.0, 0.85));
                }
            }
        }
    }

    float shadow = sample_shadow_pcf(v_light_clip, N, L) * sphere_shadow;
    float NdotL_diff = max(dot(N, L_eff), 0.0);
    float NdotL = max(dot(N, L), 0.0);
    vec3 H = normalize(V + L);
    float spec = pow(max(dot(N, H), 0.0), 32.0) * spec_strength * NdotL;
    vec3 ambient = base_color * 0.34 * slope_light_mod * contact_ao;
    vec3 direct = (base_color * 0.72 * NdotL_diff * slope_light_mod + vec3(spec)) * shadow;
    out_hdr = vec4(ambient + direct, 1.0);
}
