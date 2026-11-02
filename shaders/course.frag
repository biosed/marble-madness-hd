#version 450

layout(location = 0) in vec3 v_world_pos;
layout(location = 1) in vec3 v_normal;
layout(location = 2) in vec2 v_uv;
layout(location = 3) in vec4 v_color_mat;
layout(location = 4) in vec4 v_light_clip;

layout(location = 0) out vec4 out_hdr;

layout(set = 2, binding = 0) uniform sampler2D u_shadow_map;

layout(set = 3, binding = 0) uniform SceneFragUBO {
    vec4 u_camera_pos_time;
    vec4 u_marble_pos_radius;
    vec4 u_light_dir_pad;
    vec4 u_goal_pos_radius;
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
    f = f * f * (3.0 - 2.0 * f);
    float a = hash12(i);
    float b = hash12(i + vec2(1.0, 0.0));
    float c = hash12(i + vec2(0.0, 1.0));
    float d = hash12(i + vec2(1.0, 1.0));
    return mix(mix(a, b, f.x), mix(c, d, f.x), f.y);
}

float fbm2d(vec2 p) {
    float v = 0.0;
    v += 0.500 * noise2d(p); p *= 2.03;
    v += 0.250 * noise2d(p); p *= 2.01;
    v += 0.125 * noise2d(p);
    return v;
}

float sample_shadow_pcf(vec4 light_clip, vec3 N, vec3 L) {
    vec3 proj = light_clip.xyz / max(light_clip.w, 0.0001);
    vec2 uv = proj.xy * 0.5 + 0.5;
    uv.y = 1.0 - uv.y;
    float current_depth = proj.z;
    if (uv.x <= 0.002 || uv.x >= 0.998 || uv.y <= 0.002 || uv.y >= 0.998 ||
        current_depth <= 0.0 || current_depth >= 1.0) {
        return 1.0;
    }
    float ndotl = max(dot(N, L), 0.0);
    float bias = max(0.0020 * (1.0 - ndotl), 0.00045);
    vec2 texel = 1.0 / vec2(textureSize(u_shadow_map, 0));

    const vec2 poisson[9] = vec2[9](
        vec2(0.0, 0.0),
        vec2(-0.707, -0.707),
        vec2(0.707, -0.707),
        vec2(-0.707, 0.707),
        vec2(0.707, 0.707),
        vec2(-1.0, 0.0),
        vec2(1.0, 0.0),
        vec2(0.0, -1.0),
        vec2(0.0, 1.0)
    );
    float shadow = 0.0;
    for (int i = 0; i < 9; ++i) {
        float d = texture(u_shadow_map, uv + poisson[i] * texel * 1.35).r;
        shadow += (current_depth - bias <= d) ? 1.0 : 0.0;
    }
    return shadow / 9.0;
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

vec3 eval_studio_ibl(vec3 R, float roughness) {
    float up = clamp(R.z * 0.5 + 0.5, 0.0, 1.0);
    vec3 sky = mix(vec3(0.06, 0.07, 0.10), vec3(0.40, 0.50, 0.66), pow(up, 0.85));
    vec3 key_dir = normalize(vec3(-0.38, 0.48, 0.79));
    vec3 fill_dir = normalize(vec3(0.62, -0.35, 0.70));
    float lobe_exp = mix(44.0, 3.0, roughness * roughness);
    float key_box = pow(max(dot(R, key_dir), 0.0), lobe_exp) * mix(2.5, 0.32, roughness);
    float fill_box = pow(max(dot(R, fill_dir), 0.0), lobe_exp * 0.6) * mix(1.2, 0.28, roughness);
    return sky + vec3(1.18, 0.98, 0.80) * key_box + vec3(0.58, 0.74, 0.96) * fill_box;
}

void main() {
    int mat_id = int(floor(v_color_mat.a + 0.5));
    vec3 base_color = v_color_mat.rgb;
    vec3 N = normalize(v_normal);
    vec3 V = normalize(u_camera_pos_time.xyz - v_world_pos);
    vec3 L = normalize(u_light_dir_pad.xyz);

    float roughness = 0.36;
    float metallic = 0.0;
    float cavity_ao = 1.0;

    /* NaN-free tangent basis for both horizontal tiles and vertical walls */
    vec3 ref_axis = (abs(N.z) > 0.5) ? vec3(0.0, 1.0, 0.0) : vec3(0.0, 0.0, 1.0);
    vec3 T = normalize(cross(ref_axis, N));
    vec3 B = normalize(cross(N, T));

    if (mat_id == 0 || mat_id == 1 || mat_id == 2 || mat_id == 3) {
        /* 1.0 x 1.0 world-unit architectural tile UV */
        vec2 tuv = fract(v_uv);
        vec2 edge_d = min(tuv, 1.0 - tuv);
        float min_edge = min(edge_d.x, edge_d.y);

        /* 3D chamfered tile bevel + recessed dark mortar groove */
        float bevel_w = 0.072;
        float groove_w = 0.019;
        if (min_edge < groove_w) {
            cavity_ao = 0.22;
            roughness = 0.82;
            base_color *= 0.28;
        } else if (min_edge < bevel_w) {
            float bt = (min_edge - groove_w) / (bevel_w - groove_w);
            vec2 bgrad = vec2(0.0);
            if (tuv.x < bevel_w) bgrad.x = -1.0;
            else if (tuv.x > 1.0 - bevel_w) bgrad.x = 1.0;
            if (tuv.y < bevel_w) bgrad.y = -1.0;
            else if (tuv.y > 1.0 - bevel_w) bgrad.y = 1.0;
            N = normalize(N + (T * bgrad.x + B * bgrad.y) * (1.0 - bt) * 0.52);
            cavity_ao = mix(0.64, 1.0, bt);
        }

        /* Per-tile stone slab variation & natural mineral veining */
        vec2 tile_id = floor(v_uv);
        float checker = mod(tile_id.x + tile_id.y, 2.0);
        float tile_rand = hash12(tile_id);
        float vein = fbm2d(v_world_pos.xy * 3.2 + vec2(tile_rand * 7.0));
        float micro_grain = noise2d(v_world_pos.xy * 18.0) - 0.5;

        if (mat_id == 0) {
            /* Honed travertine / limestone & glazed architectural ceramic */
            float slab_var = (checker > 0.5 ? 1.055 : 0.945) * (0.95 + 0.10 * tile_rand);
            vec3 vein_tint = mix(vec3(0.94, 0.91, 0.86), vec3(1.06, 1.03, 0.98), vein);
            base_color *= slab_var * vein_tint + micro_grain * 0.035;
            roughness = clamp(0.28 + (1.0 - vein) * 0.14 - micro_grain * 0.06, 0.16, 0.52);
            N = normalize(N + (T * micro_grain + B * (vein - 0.5)) * 0.055);
        } else if (mat_id == 1) {
            /* Frosted glacial quartz slab with crystalline subsurface tint */
            float frost = fbm2d(v_world_pos.xy * 6.5 + vec2(v_world_pos.z * 1.5));
            base_color = mix(vec3(0.36, 0.66, 0.86), vec3(0.84, 0.96, 1.0), 0.45 + 0.55 * frost);
            roughness = 0.06 + frost * 0.07;
            metallic = 0.08;
            N = normalize(N + (T * (frost - 0.5) + B * micro_grain) * 0.065);
        } else if (mat_id == 2) {
            /* Vulcanized charcoal-emerald elastomer with 3x3 tactile grip domes */
            roughness = 0.64;
            base_color *= (0.96 + 0.08 * tile_rand);
            vec2 guv = (tuv - 0.14) / 0.72 * 3.0;
            if (guv.x > 0.0 && guv.x < 3.0 && guv.y > 0.0 && guv.y < 3.0) {
                vec2 du = fract(guv) - 0.5;
                float r = length(du);
                if (r < 0.33) {
                    vec2 dn = du / 0.33;
                    N = normalize(N + (T * dn.x + B * dn.y) * 0.62);
                    roughness = 0.40;
                    base_color *= 1.12;
                    cavity_ao *= 0.94;
                } else if (r < 0.38) {
                    cavity_ao *= 0.72;
                }
            }
        } else if (mat_id == 3) {
            /* Inlaid ivory porcelain & obsidian finish plinth with satin brass trim */
            vec2 sub = floor(tuv * 2.0);
            float sub_chk = mod(sub.x + sub.y, 2.0);
            if (min_edge > groove_w && min_edge < 0.095) {
                base_color = vec3(0.88, 0.69, 0.26);
                metallic = 0.88;
                roughness = 0.18;
            } else if (sub_chk < 0.5) {
                base_color = vec3(0.92, 0.89, 0.83) * (0.97 + 0.05 * vein);
                roughness = 0.12;
            } else {
                base_color = vec3(0.045, 0.055, 0.072) * (0.95 + 0.10 * vein);
                roughness = 0.08;
            }
        }
    } else if (mat_id == 4) {
        /* Brushed anodized brass / bronze perimeter curb rail */
        metallic = 0.86;
        roughness = 0.22;
        float brush = sin(v_uv.x * 80.0) * 0.035;
        base_color = clamp(base_color + brush, 0.0, 1.0);
    } else if (mat_id == 5) {
        /* Turned-metal & kiln-fired enamel bumper */
        if (v_uv.y < 0.34) {
            base_color = vec3(0.78, 0.80, 0.84);
            metallic = 0.92;
            roughness = 0.18;
        } else if (v_uv.y < 0.42) {
            /* Brushed brass ring accent */
            base_color = vec3(0.88, 0.70, 0.28);
            metallic = 0.88;
            roughness = 0.20;
        } else {
            metallic = 0.04;
            roughness = 0.07;
        }
    } else if (mat_id == 6) {
        /* Fluted architectural retaining wall & support columns */
        float flute_freq = PI * 4.0;
        float flute = sin(v_uv.x * flute_freq);
        float course_band = fract(v_uv.y * 0.75);
        N = normalize(N + T * cos(v_uv.x * flute_freq) * 0.24);
        if (v_uv.y < 0.16) {
            /* Upper architectural brushed-brass cornice / column capital molding */
            base_color = vec3(0.68, 0.54, 0.26);
            metallic = 0.78;
            roughness = 0.26;
            cavity_ao = 0.92;
        } else {
            /* Carved dark basalt-limestone masonry with horizontal ashlar joints */
            float joint = smoothstep(0.0, 0.04, course_band) * (1.0 - smoothstep(0.96, 1.0, course_band));
            base_color = base_color * (0.88 + 0.12 * flute) * (0.75 + 0.25 * joint);
            roughness = 0.48;
            cavity_ao = clamp(0.35 + 0.65 * exp(-v_uv.y * 0.18), 0.15, 1.0) * (0.86 + 0.14 * flute);
        }
    } else if (mat_id == 7) {
        /* Deep obsidian-slate coffered architectural gallery floor */
        vec2 grid4 = fract(v_world_pos.xy * 0.25);
        vec2 grid1 = fract(v_world_pos.xy);
        float edge4 = min(min(grid4.x, 1.0 - grid4.x), min(grid4.y, 1.0 - grid4.y));
        float edge1 = min(min(grid1.x, 1.0 - grid1.x), min(grid1.y, 1.0 - grid1.y));
        float dist_from_focus = length(v_world_pos.xy - u_marble_pos_radius.xy);
        float pool = exp(-dist_from_focus * dist_from_focus / (28.0 * 28.0));

        if (edge4 < 0.018) {
            /* Subtle inlaid dark bronze coffer divider */
            base_color = vec3(0.09, 0.072, 0.042);
            metallic = 0.65;
            roughness = 0.32;
        } else {
            float sub_groove = (edge1 < 0.025) ? 0.65 : 1.0;
            base_color = vec3(0.016, 0.020, 0.028) * sub_groove;
            roughness = 0.34;
            metallic = 0.12;
        }
        cavity_ao = mix(0.18, 0.72, pool);
    } else if (mat_id == 8) {
        /* Inlaid brushed-brass directional slope chevron */
        base_color = vec3(0.90, 0.72, 0.30);
        metallic = 0.88;
        roughness = 0.18;
    }

    /* Analytic ray-sphere directional shadow, contact AO & refractive sapphire caustic from hero marble */
    vec3 m_pos = u_marble_pos_radius.xyz;
    float mr = u_marble_pos_radius.w;
    vec3 to_marble = v_world_pos - m_pos;
    float horiz_d = length(to_marble.xy);
    float vert_d = m_pos.z - v_world_pos.z;
    float contact_ao = 1.0;
    float marble_shadow = 1.0;
    vec3 caustic_light = vec3(0.0);

    if (vert_d > -0.2 && vert_d < mr * 4.5 && N.z > 0.3) {
        float h_factor = clamp(1.0 - (vert_d - mr) / (mr * 3.0), 0.0, 1.0);
        float r_norm = horiz_d / (mr * (1.10 + (1.0 - h_factor) * 0.80));
        if (r_norm < 1.0) {
            float falloff = (1.0 - r_norm * r_norm);
            contact_ao = 1.0 - 0.82 * falloff * falloff * h_factor;
        }
    }

    /* Ray from surface point toward directional sun L against borosilicate glass sphere */
    vec3 ray_to_m = m_pos - v_world_pos;
    float proj_l = dot(ray_to_m, L);
    if (proj_l > 0.0 && proj_l < mr * 3.6 && dot(N, L) > 0.0) {
        vec3 closest = ray_to_m - L * proj_l;
        float d_ray = length(closest);
        if (d_ray < mr * 1.10) {
            float dist_atten = exp(-max(0.0, proj_l - mr) * 0.55);
            float occ = (1.0 - smoothstep(mr * 0.55, mr * 1.10, d_ray)) * dist_atten;
            marble_shadow = mix(1.0, 0.30, occ);
            /* Paraxial refractive focal spot just past the shadow side of the glass sphere */
            vec3 focal_pt = m_pos - L * (mr * 1.08);
            float focal_d = length(v_world_pos - focal_pt) / (mr * 0.72);
            if (focal_d < 1.0) {
                float lens_focus = pow(1.0 - focal_d * focal_d, 2.0);
                caustic_light += vec3(0.16, 0.64, 1.38) * lens_focus * 1.45 * max(dot(N, L), 0.0);
            }
        }
    }
    cavity_ao *= contact_ao;

    /* Cook-Torrance GGX direct sun lighting + shadow map */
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

    vec3 kD = (vec3(1.0) - F) * (1.0 - metallic);
    vec3 diffuse = kD * base_color / PI;

    float shadow = sample_shadow_pcf(v_light_clip, N, L) * marble_shadow;
    vec3 sun_radiance = vec3(3.45, 3.10, 2.72);
    vec3 direct = (diffuse + specular) * sun_radiance * NdotL * shadow;

    /* Studio & hemisphere IBL + warm architectural bounce on vertical faces */
    vec3 R = reflect(-V, N);
    vec3 F_ibl = F_Schlick(NdotV, F0);
    vec3 kD_ibl = (vec3(1.0) - F_ibl) * (1.0 - metallic);
    float sky_up = clamp(N.z * 0.5 + 0.5, 0.0, 1.0);
    float front_rim = max(dot(N, normalize(vec3(0.65, 0.45, 0.20))), 0.0);
    vec3 irr = mix(vec3(0.12, 0.10, 0.09), vec3(0.38, 0.46, 0.58), sky_up) +
               vec3(0.16, 0.13, 0.10) * front_rim * (1.0 - abs(N.z));
    vec3 ibl_diff = kD_ibl * base_color * irr;
    vec3 ibl_spec = eval_studio_ibl(R, roughness) * mix(F_ibl, F0, roughness * 0.5);

    vec3 color = (ibl_diff + ibl_spec) * cavity_ao + direct + caustic_light;

    /* Vertical abyssal depth atmosphere below the active course elevation */
    float rel_depth = (u_marble_pos_radius.z - 2.5) - v_world_pos.z;
    float abyss_fog = clamp(rel_depth / 15.0, 0.0, 0.84);
    color = mix(color, vec3(0.012, 0.016, 0.024), abyss_fog * abyss_fog);

    out_hdr = vec4(color, 1.0);
}
