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
};

const float PI = 3.14159265359;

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

float fbm2d(vec2 p) {
    float v = 0.0;
    float a = 0.5;
    mat2 rot = mat2(0.80, -0.60, 0.60, 0.80);
    for (int i = 0; i < 4; ++i) {
        v += a * noise2d(p);
        p = rot * p * 2.04 + vec2(11.7, 7.3);
        a *= 0.5;
    }
    return v;
}

/* 12-Tap Golden-Angle Vogel Disk Soft PCF Shadowing */
float sample_shadow_pcf(vec4 light_clip, vec3 N, vec3 L) {
    vec3 proj = light_clip.xyz / light_clip.w;
    vec2 uv = proj.xy * 0.5 + 0.5;
    uv.y = 1.0 - uv.y;
    if (uv.x <= 0.003 || uv.x >= 0.997 || uv.y <= 0.003 || uv.y >= 0.997 ||
        proj.z <= 0.0 || proj.z >= 1.0) {
        return 1.0;
    }

    float ndotl = max(dot(N, L), 0.0);
    float bias = max(0.0022 * (1.0 - ndotl), 0.00055);
    vec2 texel = 1.0 / vec2(textureSize(u_shadow_tex, 0));

    float ign = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
    float angle_off = ign * 6.2831853;

    float sum = 0.0;
    const int TAPS = 12;
    for (int i = 0; i < TAPS; ++i) {
        float r = sqrt((float(i) + 0.5) / float(TAPS)) * 2.2;
        float theta = float(i) * 2.3999632 + angle_off;
        vec2 offset = vec2(cos(theta), sin(theta)) * r * texel;
        float d = texture(u_shadow_tex, uv + offset).r;
        sum += (proj.z - bias <= d) ? 1.0 : 0.0;
    }
    return mix(0.22, 1.0, sum / float(TAPS));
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

/* Sunlit Courtyard & Sky Dome Image-Based Lighting */
vec3 eval_courtyard_ibl(vec3 R, float roughness) {
    vec3 zenith  = vec3(0.24, 0.44, 0.78);
    vec3 horizon = vec3(0.68, 0.56, 0.44);
    vec3 ground  = vec3(0.18, 0.14, 0.10);

    vec3 sky = (R.z >= 0.0)
        ? mix(horizon, zenith, pow(clamp(R.z, 0.0, 1.0), 0.55))
        : mix(horizon * 0.65, ground, pow(clamp(-R.z, 0.0, 1.0), 0.70));

    vec3 sun_dir  = normalize(vec3(-0.38, 0.48, 0.790569));
    vec3 fill_dir = normalize(vec3(0.62, -0.42, 0.66));
    float spec_exp = mix(140.0, 5.0, clamp(roughness, 0.0, 1.0));
    float sun_lobe  = pow(max(dot(R, sun_dir), 0.0), spec_exp) * mix(5.5, 0.35, roughness);
    float fill_lobe = pow(max(dot(R, fill_dir), 0.0), spec_exp * 0.45) * mix(1.4, 0.25, roughness);

    return sky + vec3(1.55, 1.25, 0.92) * sun_lobe + vec3(0.50, 0.72, 1.05) * fill_lobe;
}

void main() {
    vec3 N = normalize(v_normal);
    vec3 V = normalize(u_camera_pos_time.xyz - v_world_pos);
    vec3 L = normalize(u_light_dir_speed.xyz);
    float time = u_camera_pos_time.w;
    int mat_id = int(floor(v_color_mat.w + 0.5));

    vec3 ref_axis = (abs(N.z) > 0.5) ? vec3(0.0, 1.0, 0.0) : vec3(0.0, 0.0, 1.0);
    vec3 T = normalize(cross(ref_axis, N));
    vec3 B = cross(N, T);

    vec3 base_color = v_color_mat.rgb;
    float roughness = 0.24;
    float metallic = 0.02;
    float clearcoat = 0.35;
    float clearcoat_roughness = 0.06;
    float cavity_ao = 1.0;
    vec3 emissive = vec3(0.0);

    if (mat_id <= 3) {
        /* --- Subdivided 1.0m x 1.0m Honed & Polished Architectural Tiles --- */
        vec2 tuv = fract(v_uv);
        vec2 c_dist = abs(tuv - 0.5);
        float min_edge = 0.5 - max(c_dist.x, c_dist.y);
        float groove_w = 0.022;
        float bevel_w  = 0.070;

        /* Subtle brass corner diamond inlay at 4-tile intersections */
        float corner_d = (1.0 - (c_dist.x + c_dist.y));
        bool is_corner_inlay = (corner_d < 0.055 && min_edge >= groove_w * 0.5);

        if (is_corner_inlay) {
            base_color = vec3(0.82, 0.64, 0.30);
            metallic = 0.85;
            roughness = 0.20;
            clearcoat = 0.45;
            cavity_ao = 0.90;
        } else if (min_edge < groove_w) {
            /* Deep dark mortar / grout seam with strong crevice AO */
            cavity_ao = 0.14;
            roughness = 0.85;
            clearcoat = 0.0;
            base_color *= 0.18;
        } else if (min_edge < bevel_w) {
            /* 3D chamfered stone edge bevel that catches sunlight */
            float bt = clamp((min_edge - groove_w) / (bevel_w - groove_w), 0.0, 1.0);
            vec2 bgrad = sign(tuv - 0.5) * smoothstep(0.5 - bevel_w, 0.5, c_dist);
            N = normalize(N + (T * bgrad.x + B * bgrad.y) * (1.0 - bt) * 0.72);
            cavity_ao = mix(0.48, 1.0, bt);
            roughness *= 0.85;
        }

        vec2 tile_id = floor(v_uv);
        float checker = mod(tile_id.x + tile_id.y, 2.0);
        float tile_rand = hash12(tile_id);

        if (!is_corner_inlay && min_edge >= groove_w) {
            if (mat_id == 0) {
                /* Honed Roman Travertine, Calacatta Marble & Slate with Natural Mineral Veins */
                vec2 wp = v_world_pos.xy * 1.45 + vec2(tile_rand * 4.7, tile_rand * 3.1);
                float q1 = fbm2d(wp);
                float q2 = fbm2d(wp + vec2(q1 * 1.5, q1 * 1.2));
                float dark_seam = exp(-abs(q2 - 0.48) * 22.0);
                float warm_vein = exp(-abs(q1 - 0.52) * 26.0);
                float micro = noise2d(v_world_pos.xy * 24.0) - 0.5;

                /* Subtle alternating honed vs polished slab contrast */
                float slab_mod = (checker > 0.5 ? 1.08 : 0.88) * (0.95 + 0.10 * tile_rand);
                vec3 stone_col = base_color * slab_mod * mix(0.86, 1.14, q2);
                stone_col = mix(stone_col, stone_col * 0.52, dark_seam * 0.42);
                stone_col = mix(stone_col, mix(stone_col, vec3(0.84, 0.66, 0.34), 0.55), warm_vein * 0.45);

                base_color = stone_col;
                metallic = mix(0.02, 0.45, warm_vein * 0.40);
                roughness = clamp((checker > 0.5 ? 0.15 : 0.28) + (1.0 - q2) * 0.10, 0.10, 0.46);
                clearcoat = (checker > 0.5) ? 0.65 : 0.30;
                clearcoat_roughness = 0.05;
                N = normalize(N + (T * micro + B * (q2 - 0.5)) * 0.07);
            } else if (mat_id == 1) {
                /* Glacial Crystal Ice with Deep Parallax Internal Cracks */
                vec2 p_uv0 = v_world_pos.xy * 2.0;
                vec2 p_uv1 = (v_world_pos.xy - V.xy * 0.16) * 3.5;
                vec2 p_uv2 = (v_world_pos.xy - V.xy * 0.34) * 6.0;
                float f0 = fbm2d(p_uv0);
                float f1 = abs(noise2d(p_uv1) - 0.5) * 2.0;
                float f2 = abs(noise2d(p_uv2) - 0.5) * 2.0;
                float crack1 = exp(-f1 * 18.0);
                float crack2 = exp(-f2 * 22.0) * 0.60;

                vec3 deep_ice = vec3(0.08, 0.30, 0.54);
                vec3 mid_ice  = vec3(0.24, 0.62, 0.86);
                vec3 frost    = vec3(0.82, 0.96, 1.00);
                base_color = mix(deep_ice, mid_ice, f0);
                base_color = mix(base_color, frost, clamp(crack1 + crack2, 0.0, 1.0));
                roughness = 0.04 + (1.0 - crack1) * 0.04;
                clearcoat = 0.95;
                clearcoat_roughness = 0.02;
                N = normalize(N + (T * (f1 - 0.5) + B * (f2 - 0.5)) * 0.08);
            } else if (mat_id == 2) {
                /* Tactile High-Grip Slate-Emerald Elastomer with Machined Ribs & Bronze Trim */
                float border_band = smoothstep(0.37, 0.42, max(c_dist.x, c_dist.y));
                if (border_band > 0.5 && min_edge > bevel_w) {
                    base_color = vec3(0.68, 0.44, 0.22);
                    metallic = 0.82;
                    roughness = 0.24;
                    clearcoat = 0.35;
                } else {
                    float rib_phase = (tuv.x * 6.0 + abs(tuv.y - 0.5) * 6.0);
                    float rib = sin(rib_phase * PI * 2.0);
                    N = normalize(N + (T * cos(rib_phase * PI * 2.0) * 0.32));
                    base_color = mix(vec3(0.04, 0.16, 0.13), vec3(0.09, 0.32, 0.24), smoothstep(-0.3, 0.6, rib));
                    roughness = mix(0.58, 0.32, smoothstep(-0.2, 0.7, rib));
                    clearcoat = 0.18;
                    cavity_ao *= (0.78 + 0.22 * rib);
                }
            } else if (mat_id == 3) {
                /* Goal Sanctuary Plinth: Inlaid Obsidian, Ivory Calacatta & Gold Rosette */
                vec2 sub = floor(tuv * 2.0);
                float sub_chk = mod(sub.x + sub.y, 2.0);
                float dist_goal = length(v_world_pos.xy - u_goal_pos_radius.xy);
                float ring_wave = sin(dist_goal * 7.5 - time * 4.0);
                float gold_ring = smoothstep(0.84, 0.98, ring_wave) * exp(-dist_goal * 0.25);

                if (min_edge < 0.095) {
                    base_color = vec3(0.88, 0.68, 0.28);
                    metallic = 0.88;
                    roughness = 0.16;
                    clearcoat = 0.70;
                } else if (sub_chk < 0.5) {
                    float v = fbm2d(v_world_pos.xy * 3.0);
                    base_color = mix(vec3(0.86, 0.82, 0.74), vec3(0.95, 0.92, 0.86), v);
                    roughness = 0.10;
                    clearcoat = 0.80;
                } else {
                    float v = fbm2d(v_world_pos.xy * 3.5 + 4.0);
                    base_color = mix(vec3(0.025, 0.030, 0.042), vec3(0.06, 0.07, 0.09), v);
                    roughness = 0.08;
                    clearcoat = 0.88;
                }
                emissive += vec3(1.15, 0.80, 0.24) * gold_ring * 0.75;
            }
        }
    } else if (mat_id == 4) {
        /* Molded Architectural Bronze & Honed Coping Rail */
        metallic = 0.84;
        roughness = 0.22;
        clearcoat = 0.50;
        float grain = noise2d(v_world_pos.xy * 18.0) * 0.06 - 0.03;
        base_color = clamp(base_color + grain, 0.0, 1.0);
        cavity_ao = 0.88;
    } else if (mat_id == 5) {
        /* Kinetic Arcade Bumper: Brushed Bronze Collar, Warm Amber Ring, Glossy Enamel Dome */
        if (v_uv.y < 0.26) {
            base_color = vec3(0.72, 0.58, 0.34);
            metallic = 0.88;
            roughness = 0.20;
            clearcoat = 0.45;
        } else if (v_uv.y < 0.40) {
            float pulse = 0.88 + 0.12 * sin(time * 6.0 + v_uv.x * 12.566);
            vec3 ring_col = mix(base_color, vec3(1.0, 0.82, 0.35), 0.40);
            base_color = ring_col;
            emissive = ring_col * 2.2 * pulse;
            roughness = 0.10;
            metallic = 0.20;
        } else {
            float crown = smoothstep(0.80, 0.86, v_uv.y) * (1.0 - smoothstep(0.88, 0.94, v_uv.y));
            base_color = mix(base_color, vec3(0.92, 0.74, 0.32), crown);
            metallic = mix(0.08, 0.88, crown);
            roughness = 0.06;
            clearcoat = 0.95;
            clearcoat_roughness = 0.02;
        }
    } else if (mat_id == 6) {
        /* Dressed Ashlar Stone Masonry for Retaining Walls, Arches, Corbels & Courtyard Plazas */
        float row_h = 0.65;
        float col_w = 1.30;
        float wall_coord_u = (abs(N.z) > 0.5) ? v_world_pos.x : (v_world_pos.x * abs(N.y) + v_world_pos.y * abs(N.x));
        float wall_coord_v = (abs(N.z) > 0.5) ? v_world_pos.y : v_world_pos.z;

        float row_idx = floor(wall_coord_v / row_h);
        float stagger = mod(row_idx, 2.0) * 0.5;
        vec2 block_uv = vec2(fract(wall_coord_u / col_w + stagger), fract(wall_coord_v / row_h));
        vec2 block_id = vec2(floor(wall_coord_u / col_w + stagger), row_idx);

        float edge_x = min(block_uv.x, 1.0 - block_uv.x) * col_w;
        float edge_y = min(block_uv.y, 1.0 - block_uv.y) * row_h;
        float mortar_d = min(edge_x, edge_y);

        float block_var = hash12(block_id) * 0.16 - 0.08;
        float rock_f = fbm2d(vec2(wall_coord_u, wall_coord_v) * 2.2);

        if (mortar_d < 0.025) {
            /* Recessed dark mortar joint between ashlar stone blocks */
            base_color *= 0.32;
            roughness = 0.85;
            clearcoat = 0.0;
            cavity_ao = 0.22;
        } else if (mortar_d < 0.075) {
            /* Rusticated chamfer bevel around each dressed stone block */
            float bt = (mortar_d - 0.025) / 0.050;
            float bx = (block_uv.x < 0.5 ? -1.0 : 1.0) * step(edge_x, edge_y);
            float by = (block_uv.y < 0.5 ? -1.0 : 1.0) * step(edge_y, edge_x);
            N = normalize(N + (T * bx + B * by) * (1.0 - bt) * 0.55);
            cavity_ao = mix(0.52, 0.96, bt);
            base_color = base_color * (1.0 + block_var) * (0.90 + 0.20 * rock_f);
            roughness = 0.42;
            clearcoat = 0.12;
        } else {
            base_color = base_color * (1.0 + block_var) * (0.88 + 0.24 * rock_f);
            roughness = 0.38 + (1.0 - rock_f) * 0.12;
            clearcoat = 0.18;
            N = normalize(N + (T * (rock_f - 0.5)) * 0.08);
        }

        /* Strong architectural overhang AO under the deck cornice */
        if (abs(N.z) < 0.35 && v_uv.y > 0.0) {
            float under_deck_ao = clamp(0.32 + 0.68 * (1.0 - exp(-v_uv.y * 1.4)), 0.25, 1.0);
            cavity_ao *= under_deck_ao;
        }
    } else if (mat_id == 7) {
        /* Calm Subterranean Reflecting Basin with Submerged Coffered Mosaic Stone */
        vec2 p = v_world_pos.xy;

        /* Gentle water surface ripples */
        float w1 = sin(p.x * 1.4 + p.y * 1.1 + time * 1.3) * cos(p.x * 0.9 - p.y * 1.6 - time * 1.1);
        vec2 ripple_grad = vec2(
            cos(p.x * 1.4 + p.y * 1.1 + time * 1.3) * 0.018,
            sin(p.x * 0.9 - p.y * 1.6 - time * 1.1) * 0.018
        );
        N = normalize(vec3(ripple_grad.x, ripple_grad.y, 1.0));

        /* Submerged courtyard stone mosaic visible through calm water */
        vec2 basin_tile = fract(p * 0.5);
        float basin_seam = min(min(basin_tile.x, 1.0 - basin_tile.x), min(basin_tile.y, 1.0 - basin_tile.y));
        float tile_mask = smoothstep(0.02, 0.05, basin_seam);
        float stone_noise = fbm2d(p * 0.8);

        vec3 submerged_stone = mix(vec3(0.018, 0.032, 0.048), vec3(0.038, 0.068, 0.095), stone_noise) * (0.65 + 0.35 * tile_mask);
        base_color = submerged_stone;
        metallic = 0.12;
        roughness = 0.04 + 0.015 * abs(w1);
        clearcoat = 0.96;
        clearcoat_roughness = 0.015;
        cavity_ao = 0.85;
    } else if (mat_id == 8) {
        /* Inlaid Brushed Brass & Warm Amber Slope Chevron */
        float wave = 0.80 + 0.20 * sin(time * 4.5 - (v_world_pos.x + v_world_pos.y) * 1.2);
        base_color = vec3(0.88, 0.68, 0.28);
        metallic = 0.88;
        roughness = 0.16;
        clearcoat = 0.70;
        emissive = vec3(0.55, 0.38, 0.10) * wave;
    } else if (mat_id == 9) {
        /* Warm Courtyard Lantern / Accent Inlay */
        base_color = v_color_mat.rgb;
        roughness = 0.14;
        metallic = 0.35;
        emissive = v_color_mat.rgb * 1.45;
    } else if (mat_id == 10) {
        /* Classical Concave Fluted Cylindrical Column Shaft */
        float flute_freq = PI * 16.0;
        float flute = cos(v_uv.x * flute_freq);
        float fillet = smoothstep(0.75, 0.92, flute);
        float groove = 1.0 - fillet;
        N = normalize(N + T * sin(v_uv.x * flute_freq) * 0.38 * groove);

        float stone_v = fbm2d(vec2(v_uv.x * 6.0, v_world_pos.z * 1.2));
        base_color = base_color * (0.90 + 0.20 * stone_v) * (0.78 + 0.22 * fillet);
        roughness = mix(0.42, 0.26, fillet);
        clearcoat = 0.22;
        cavity_ao = (0.68 + 0.32 * fillet) * clamp(0.45 + 0.55 * exp(-v_uv.y * 0.08), 0.35, 1.0);
    }

    /* --- Tight Physical Hero Marble Contact AO, Cast Shadow & Focused Glass Caustic --- */
    vec3 m_pos = u_marble_pos_radius.xyz;
    float mr = u_marble_pos_radius.w;
    vec3 to_marble = v_world_pos - m_pos;
    float horiz_d = length(to_marble.xy);
    float vert_d = m_pos.z - v_world_pos.z;
    float contact_ao = 1.0;
    float marble_shadow = 1.0;
    vec3 caustic_light = vec3(0.0);
    vec3 dynamic_lights = vec3(0.0);

    if (vert_d > -0.15 && vert_d < mr * 3.5 && N.z > 0.25) {
        float h_factor = clamp(1.0 - (vert_d - mr) / (mr * 2.2), 0.0, 1.0);
        float r_norm = horiz_d / (mr * (1.05 + (1.0 - h_factor) * 0.55));
        if (r_norm < 1.0) {
            float falloff = 1.0 - r_norm * r_norm;
            /* Deep, tight contact shadow directly under the marble base */
            contact_ao = 1.0 - 0.92 * pow(falloff, 1.6) * h_factor;
        }
    }

    /* Ray-sphere directional shadow + focused internal refractive sun caustic */
    vec3 ray_to_m = m_pos - v_world_pos;
    float proj_l = dot(ray_to_m, L);
    if (proj_l > 0.0 && proj_l < mr * 4.5 && dot(N, L) > 0.0) {
        vec3 closest = ray_to_m - L * proj_l;
        float d_ray = length(closest);
        if (d_ray < mr * 1.05) {
            float dist_atten = exp(-max(0.0, proj_l - mr) * 0.45);
            float occ = (1.0 - smoothstep(mr * 0.35, mr * 1.05, d_ray)) * dist_atten;
            marble_shadow = mix(1.0, 0.14, occ);

            /* Focused sunlit glass lens caustic inside the shadow oval */
            float radial_norm = d_ray / mr;
            if (radial_norm < 0.62) {
                float lens_hotspot = pow(1.0 - radial_norm / 0.62, 2.4) * dist_atten;
                caustic_light = vec3(1.15, 0.95, 0.65) * lens_hotspot * 1.85 * max(dot(N, L), 0.0);
            }
        }
    }
    cavity_ao *= contact_ao;

    /* --- Subtle Bumper Point Lights --- */
    for (int i = 0; i < 4; ++i) {
        vec4 bp = u_bumper_pos_rad[i];
        vec4 bc = u_bumper_col_int[i];
        if (bc.w > 0.001) {
            vec3 to_b = (bp.xyz + vec3(0.0, 0.0, 0.35)) - v_world_pos;
            float dist_b = length(to_b);
            if (dist_b < 4.5 && dist_b > 0.01) {
                vec3 Lb = to_b / dist_b;
                float atten = exp(-dist_b * 0.85) * (1.0 - dist_b / 4.5);
                float ndotlb = max(dot(N, Lb), 0.0);
                dynamic_lights += bc.rgb * bc.w * base_color * ndotlb * atten * 0.85;
            }
        }
    }

    /* --- Dynamic Impact / Bumper Shockwave Rings --- */
    for (int i = 0; i < 4; ++i) {
        vec4 sw = u_shockwave_pos_rad[i];
        if (sw.w > 0.01 && sw.w < 6.0) {
            float d_sw = length(v_world_pos - sw.xyz);
            float wave_ring = exp(-abs(d_sw - sw.w) * 10.0) * clamp(1.0 - sw.w / 5.5, 0.0, 1.0);
            emissive += vec3(1.25, 0.88, 0.32) * wave_ring * 1.4;
        }
    }

    /* --- Cook-Torrance Dual-Lobe (Base + Clearcoat) GGX Direct Sun Lighting --- */
    vec3 H = normalize(V + L);
    float NdotL = max(dot(N, L), 0.0);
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

    float shadow = sample_shadow_pcf(v_light_clip, N, L) * marble_shadow;
    vec3 sun_radiance = vec3(4.10, 3.55, 2.95);
    vec3 direct = (diffuse + specular * (1.0 - Fc) + vec3(spec_coat)) * sun_radiance * NdotL * shadow + caustic_light;

    /* --- Directional Hemispheric & Warm Travertine Bounce Lighting (Strong Face Separation) --- */
    vec3 R = reflect(-V, N);
    vec3 F_ibl = F_Schlick(NdotV, F0);
    float Fc_ibl = (0.04 + 0.96 * pow(clamp(1.0 - NdotV, 0.0, 1.0), 5.0)) * clearcoat;
    vec3 kD_ibl = (vec3(1.0) - F_ibl) * (1.0 - metallic) * (1.0 - Fc_ibl);

    float sky_up = clamp(N.z * 0.5 + 0.5, 0.0, 1.0);
    /* Distinct cool skylight on +X/-Y faces vs warm travertine bounce on +Y/-X faces */
    float cool_fill = max(dot(N, normalize(vec3(0.68, -0.45, 0.35))), 0.0);
    float warm_bounce = max(dot(N, normalize(vec3(-0.55, -0.65, -0.30))), 0.0);
    vec3 irr = mix(vec3(0.16, 0.12, 0.09), vec3(0.38, 0.48, 0.66), sky_up) +
               vec3(0.18, 0.24, 0.34) * cool_fill +
               vec3(0.24, 0.16, 0.09) * warm_bounce;

    vec3 ibl_diff = kD_ibl * base_color * irr;
    vec3 ibl_spec = eval_courtyard_ibl(R, roughness) * mix(F_ibl, F0, roughness * 0.45) * (1.0 - Fc_ibl) +
                    eval_courtyard_ibl(R, clearcoat_roughness) * Fc_ibl;

    vec3 color = (ibl_diff + ibl_spec + dynamic_lights) * cavity_ao + direct + emissive;

    /* Subterranean courtyard atmospheric perspective & warm lantern pools (separates active course from lower hall) */
    float rel_depth = (u_marble_pos_radius.z - 3.2) - v_world_pos.z;
    if (rel_depth > 0.0 && mat_id != 9) {
        float depth_t = clamp(rel_depth / 14.0, 0.0, 0.78);
        /* Warm golden lantern light pools on every 12m courtyard island */
        vec2 grid12 = floor(v_world_pos.xy / 12.0 + 0.5) * 12.0;
        vec2 g_idx  = floor(v_world_pos.xy / 12.0 + 0.5);
        float has_lantern = 1.0 - mod(abs(g_idx.x + g_idx.y), 2.0);
        float d_lant = length(v_world_pos.xy - grid12);
        vec3 lantern_glow = vec3(1.15, 0.72, 0.24) * exp(-d_lant * d_lant / 14.0) * has_lantern * 0.42;

        color = color * mix(1.0, 0.38, depth_t) + lantern_glow * smoothstep(2.0, 8.0, rel_depth);
        vec3 haze_col = vec3(0.032, 0.048, 0.078);
        color = mix(color, haze_col, depth_t * depth_t * 0.72);
    }

    out_hdr = vec4(color, 1.0);
}
