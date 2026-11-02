#version 450

layout(location = 0) in vec3 v_world_pos;

layout(location = 0) out vec4 out_hdr;

layout(set = 3, binding = 0) uniform MarbleFragUBO {
    mat4 u_view_proj;
    vec4 u_camera_pos_time;
    vec4 u_marble_pos_radius;
    vec4 u_marble_quat;
    vec4 u_light_dir_pad;
};

/* Rotate vector v by unit quaternion q (conjugate for world -> object space) */
vec3 quat_rotate_inv(vec4 q, vec3 v) {
    vec3 u = -q.xyz;
    float s = q.w;
    return 2.0 * dot(u, v) * u + (s * s - dot(u, u)) * v + 2.0 * s * cross(u, v);
}

vec3 eval_studio_env(vec3 R, float roughness) {
    float up = clamp(R.z * 0.5 + 0.5, 0.0, 1.0);
    vec3 sky = mix(vec3(0.08, 0.07, 0.10), vec3(0.46, 0.58, 0.76), pow(up, 0.8));
    vec3 key_dir = normalize(vec3(-0.48, -0.42, 0.77));
    vec3 fill_dir = normalize(vec3(0.55, 0.45, 0.70));
    float exp_val = mix(96.0, 6.0, roughness);
    float key_box = pow(max(dot(R, key_dir), 0.0), exp_val) * mix(4.2, 0.4, roughness);
    float fill_box = pow(max(dot(R, fill_dir), 0.0), exp_val * 0.5) * mix(1.6, 0.3, roughness);
    return sky + vec3(1.25, 1.08, 0.90) * key_box + vec3(0.60, 0.80, 1.05) * fill_box;
}

void main() {
    vec3 ro = u_camera_pos_time.xyz;
    vec3 rd = normalize(v_world_pos - ro);
    vec3 center = u_marble_pos_radius.xyz;
    float radius = u_marble_pos_radius.w;

    /* Analytic ray-sphere intersection */
    vec3 oc = ro - center;
    float b = dot(oc, rd);
    float c = dot(oc, oc) - radius * radius;
    float h = b * b - c;
    if (h < 0.0) {
        discard;
    }
    float sqrt_h = sqrt(h);
    float t_near = -b - sqrt_h;
    float t_far = -b + sqrt_h;
    if (t_near < 0.0) {
        discard;
    }

    vec3 hit_pos = ro + rd * t_near;
    vec3 N = normalize((hit_pos - center) / radius);
    vec3 V = -rd;
    vec3 L = normalize(u_light_dir_pad.xyz);

    /* Exact clip-space depth output so sphere intersects 3D curbs/bumpers cleanly */
    vec4 clip = u_view_proj * vec4(hit_pos, 1.0);
    gl_FragDepth = clip.z / clip.w;

    /* Borosilicate glass Fresnel (IOR = 1.52 -> F0 = 0.0426) */
    float NdotV = clamp(dot(N, V), 0.0, 1.0);
    vec3 F0 = vec3(0.043);
    vec3 F = F0 + (1.0 - F0) * pow(1.0 - NdotV, 5.0);

    /* Refracted interior ray through quaternion-rotated 3D Dichroic swirl */
    vec3 R_in = refract(rd, N, 1.0 / 1.52);
    float thickness = max(t_far - t_near, 0.01) / radius;

    vec3 swirl_accum = vec3(0.0);
    float density_accum = 0.0;
    const int STEPS = 7;
    for (int i = 0; i < STEPS; ++i) {
        float frac_t = (float(i) + 0.5) / float(STEPS);
        vec3 sample_world = hit_pos + R_in * (frac_t * radius * 1.65);
        vec3 local_p = (sample_world - center) / radius;
        float r_local = length(local_p);
        if (r_local > 1.0) continue;

        /* Rotate into marble's physical rolling frame using RenderView quaternion */
        vec3 m = quat_rotate_inv(u_marble_quat, local_p);

        /* Twisted cat's-eye Dichroic ribbon + gold-leaf core filament */
        float twist_angle = m.z * 3.8 + sin(m.x * 3.2) * 0.65;
        float cs = cos(twist_angle);
        float sn = sin(twist_angle);
        vec2 rot_xy = vec2(m.x * cs - m.y * sn, m.x * sn + m.y * cs);

        /* Ribbon sheet distance */
        float sheet1 = exp(-abs(rot_xy.y + 0.18 * sin(m.z * 5.0)) * 9.5);
        float sheet2 = exp(-abs(rot_xy.x - 0.15 * cos(m.z * 4.5)) * 11.0);
        float core_mask = clamp(1.0 - r_local * 0.92, 0.0, 1.0);

        float ribbon1 = sheet1 * core_mask;
        float ribbon2 = sheet2 * core_mask;

        /* Subsurface illumination of the internal ribbons by the sun */
        float internal_light = 0.35 + 0.65 * clamp(dot(normalize(local_p + L * 0.6), L), 0.0, 1.0);
        vec3 col1 = mix(vec3(0.04, 0.36, 0.95), vec3(0.18, 0.88, 1.05), sheet1) * internal_light * 2.2;
        vec3 col2 = vec3(1.15, 0.82, 0.28) * pow(ribbon2, 1.5) * internal_light * 2.4;

        swirl_accum += (col1 * ribbon1 + col2) / float(STEPS);
        density_accum += (ribbon1 + ribbon2 * 0.8) / float(STEPS);
    }

    /* Deep sapphire borosilicate glass Beer-Lambert absorption + back-wall caustic */
    vec3 absorption = exp(-vec3(1.55, 0.48, 0.10) * thickness * 1.15);
    vec3 back_normal = normalize((ro + rd * t_far - center) / radius);
    float back_caustic = pow(max(dot(back_normal, -L), 0.0), 4.0) * 0.85;
    vec3 glass_body = (vec3(0.03, 0.16, 0.42) + swirl_accum + vec3(0.15, 0.62, 1.10) * back_caustic) * absorption;

    /* Exterior studio IBL + dual-lobe GGX sun specular */
    vec3 R_out = reflect(-V, N);
    vec3 env_refl = eval_studio_env(R_out, 0.03);
    vec3 H = normalize(V + L);
    float NdotH = max(dot(N, H), 0.0);
    float spec_coat = pow(NdotH, 220.0) * 6.5 + pow(NdotH, 32.0) * 0.45;

    vec3 final_hdr = glass_body * (1.0 - F) + env_refl * F + vec3(1.0, 0.98, 0.94) * spec_coat;

    /* Subtle rim polish */
    final_hdr += vec3(0.22, 0.62, 1.05) * pow(1.0 - NdotV, 4.0) * 0.55;

    out_hdr = vec4(final_hdr, 1.0);
}
