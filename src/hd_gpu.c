#include "hd_gpu.h"
#include "screen_basis.h"
#include "native_course.h"
#include "shaders_embedded.h"

#include <ctype.h>
#include <errno.h>
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PI_F 3.14159265358979323846f
#define TAU_F 6.28318530717958647692f

typedef struct CourseVertex {
    float x, y, z;
    float nx, ny, nz;
    float u, v;
    float r, g, b, mat;
} CourseVertex;

typedef struct MarbleVertex {
    float x, y, z;
} MarbleVertex;

typedef struct UiVertex {
    float x, y;
    float u, v;
    float r, g, b, a;
    float px, py, pz, pw;
} UiVertex;

typedef struct ShadowVertUBO {
    float light_vp[16];
} ShadowVertUBO;

typedef struct CourseVertUBO {
    float view_proj[16];
    float light_vp[16];
} CourseVertUBO;

typedef struct SceneFragUBO {
    float camera_pos_time[4];
    float marble_pos_radius[4];
    float light_dir_speed[4];
    float goal_pos_radius[4];
    float bumper_pos_rad[4][4];
    float bumper_col_int[4][4];
    float trail_pos_age[4][4];
    float shockwave_pos_rad[4][4];
    float finish_pos_rad[4];
    float finish_state[4];
    float hazard_pos_rad[NATIVE_GAME_MAX_HAZARDS][4];
    float hazard_meta[NATIVE_GAME_MAX_HAZARDS][4];
    float hazard_aux[NATIVE_GAME_MAX_HAZARDS][4];
    float hazard_scene[4];
} SceneFragUBO;

typedef struct MarbleVertUBO {
    float view_proj[16];
    float marble_pos_radius[4];
    float shape_scale[4];
} MarbleVertUBO;

typedef struct MarbleFragUBO {
    float view_proj[16];
    float camera_pos_time[4];
    float marble_pos_radius[4];
    float shape_scale[4];
    float marble_quat[4];
    float light_dir_speed[4];
} MarbleFragUBO;

typedef struct PostFragUBO {
    float resolution_exposure_bloom[4];
    float hdr_params[4];
} PostFragUBO;

typedef struct UiVertUBO {
    float screen_size[4];
} UiVertUBO;

enum {
    MAX_COURSE_VERTS = 524288,
    MAX_COURSE_INDICES = 1048576,
    MAX_UI_VERTS = 65536,
};

typedef struct FinishGatePose {
    Vec3 center;
    float radius;
    float dir_x;
    float dir_y;
    float span_half;
} FinishGatePose;

typedef struct HdGpuState {
    SDL_GPUDevice *device;
    SDL_Window *claimed_window;
    HdPreset preset;

    bool hdr_config_set;
    bool hdr_enabled;
    bool hdr_active;
    float peak_nits;
    float paper_white_nits;
    const char *composition_name;
    bool pace_60hz;
    uint64_t next_present_ns;

    SDL_GPUTextureFormat hdr_format;
    SDL_GPUTextureFormat depth_format;
    SDL_GPUTextureFormat ldr_format;

    SDL_GPUGraphicsPipeline *pipe_shadow;
    SDL_GPUGraphicsPipeline *pipe_course;
    SDL_GPUGraphicsPipeline *pipe_course_retro;
    SDL_GPUGraphicsPipeline *pipe_marble;
    SDL_GPUGraphicsPipeline *pipe_post;
    SDL_GPUGraphicsPipeline *pipe_ui;

    SDL_GPUSampler *sampler_linear;
    SDL_GPUSampler *sampler_shadow;

    uint32_t shadow_size;
    SDL_GPUTexture *tex_shadow;
    int internal_w;
    int internal_h;
    int target_w;
    int target_h;
    SDL_GPUTexture *tex_hdr;
    SDL_GPUTexture *tex_depth;
    SDL_GPUTexture *tex_ldr;
    SDL_GPUTransferBuffer *readback_tb;
    uint32_t readback_capacity;

    SDL_Renderer *bridge_renderer;
    SDL_Texture *bridge_tex;
    int bridge_w;
    int bridge_h;

    const NativeLevel *cached_level;
    const NativeCourseAsset *cached_course;
    uint64_t cached_course_hash;
    HdGpuCourseMeshKey cached_course_key;
    bool cached_course_key_valid;
    FinishGatePose cached_finish_pose;
    Vec3 cached_finish_level_goal;
    float cached_finish_level_goal_radius;
    SDL_GPUBuffer *vb_course;
    SDL_GPUBuffer *ib_course;
    uint32_t shadow_index_count;
    uint32_t course_index_count;

    SDL_GPUBuffer *vb_marble_box;
    SDL_GPUBuffer *ib_marble_box;
    uint32_t marble_box_index_count;

    SDL_GPUBuffer *vb_ui;
    SDL_GPUTransferBuffer *tb_ui;

    float cam_smooth_x;
    float cam_smooth_y;
    float cam_smooth_z;
    float cam_shake;
    bool cam_initialized;
    const NativeLevel *cam_floor_level;
    bool cam_floor_valid;

    Vec3 trail_pos[4];
    float trail_strength[4];
    float last_trail_time;

    Vec3 shock_pos[4];
    float shock_radius[4];
    unsigned next_shock_slot;

    uint64_t last_frame_ns;
    float smooth_frame_ms;
    float finish_effect_time;
    float dizzy_hit_time;
    float anim_clock;
} HdGpuState;

static HdCameraProfile g_camera_profile = HD_CAMERA_ARCADE;
static HdVisualStyle g_visual_style = HD_STYLE_NEON_HD;

static HdGpuState g_gpu;

/* --- Math & Matrix Utilities (Column-Major for GLSL) --- */

static float clamp_f(float v, float lo, float hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

static NativeHazardSpec view_hazard_spec(const RenderView *view, size_t index)
{
    NativeHazardSpec fallback = {0};
    if (view != NULL && view->level != NULL && view->level->hazards != NULL &&
        index < view->level->hazard_count) {
        return view->level->hazards[index];
    }
    if (view != NULL && view->hazards != NULL && index < view->hazard_count) {
        fallback.type = view->hazards[index].type;
        fallback.home = view->hazards[index].position;
        fallback.radius = view->hazards[index].effective_radius > 0.01f
                              ? view->hazards[index].effective_radius
                              : 0.22f;
        fallback.windup_duration = 0.25f;
        fallback.flight_duration = 0.45f;
        fallback.recover_duration = 0.30f;
        fallback.capture_duration = 0.55f;
    }
    return fallback;
}

static float hazard_phase_duration(const RenderView *view, size_t index)
{
    const NativeHazardState *state;
    NativeHazardSpec spec;

    if (view == NULL || view->level == NULL || view->hazards == NULL ||
        index >= view->hazard_count) {
        return 0.0f;
    }
    state = &view->hazards[index];
    spec = view_hazard_spec(view, index);
    if (state->phase == HAZARD_CAPTURE) {
        return spec.capture_duration;
    }
    if (state->type == HAZARD_MARBLE_MUNCHER) {
        switch (state->phase) {
        case HAZARD_WINDUP: return spec.windup_duration;
        case HAZARD_AIRBORNE: return spec.flight_duration;
        case HAZARD_RECOVER: return spec.recover_duration;
        default: return 0.0f;
        }
    }
    if (state->type == HAZARD_ACID_OOZE) {
        switch (state->phase) {
        case HAZARD_DORMANT: return spec.hold_duration;
        case HAZARD_WINDUP: return spec.windup_duration;
        case HAZARD_DISSOLVE: return spec.dissolve_duration;
        case HAZARD_MOVING: return spec.flight_duration;
        case HAZARD_RECOVER: return spec.recover_duration;
        default: return 0.0f;
        }
    }
    if (state->type == HAZARD_POPUP_BUMPER) {
        switch (state->phase) {
        case HAZARD_DORMANT: return spec.hold_duration;
        case HAZARD_WINDUP: return spec.windup_duration;
        case HAZARD_MOVING: return spec.flight_duration;
        case HAZARD_RECOVER: return spec.recover_duration;
        default: return 0.0f;
        }
    }
    return 0.0f;
}

static float hazard_phase_progress(const RenderView *view, size_t index)
{
    float duration = hazard_phase_duration(view, index);
    if (duration <= 0.00001f) return 0.0f;
    if (view->hazards[index].phase == HAZARD_CAPTURE &&
        view->capturing_hazard == index && view->hazard_capture_duration > 0.00001f) {
        return clamp_f(1.0f - view->hazard_capture_time /
                                  view->hazard_capture_duration,
                       0.0f, 1.0f);
    }
    return clamp_f(view->hazards[index].phase_time / duration, 0.0f, 1.0f);
}

static Vec3 hazard_visual_direction(const RenderView *view, size_t index,
                                    Vec3 position)
{
    const NativeHazardState *state = &view->hazards[index];
    float dx = state->hop_target.x - state->hop_start.x;
    float dy = state->hop_target.y - state->hop_start.y;
    float len;

    if (state->type == HAZARD_MARBLE_MUNCHER &&
        (state->phase == HAZARD_DORMANT || state->phase == HAZARD_WINDUP ||
         state->phase == HAZARD_CAPTURE)) {
        dx = view->marble_position.x - position.x;
        dy = view->marble_position.y - position.y;
    }
    len = hypotf(dx, dy);
    if (len <= 0.0001f) return (Vec3){0.0f, 1.0f, 0.0f};
    return (Vec3){dx / len, dy / len, 0.0f};
}

static float hazard_deck_height(const RenderView *view, size_t index,
                                Vec3 position)
{
    const NativeHazardState *state = &view->hazards[index];
    NativeHazardSpec spec = view_hazard_spec(view, index);
    float height = position.z;

    if (native_level_height(view->level, position.x, position.y, &height, NULL)) {
        return height;
    }
    if (state->type == HAZARD_MARBLE_MUNCHER) return position.z - spec.radius;
    if (state->type == HAZARD_ACID_OOZE) return position.z - 0.03f;
    if (state->type == HAZARD_POPUP_BUMPER) return spec.path_end.z - spec.radius;
    return position.z;
}

static float hazard_phase_pulse(const RenderView *view, size_t index)
{
    size_t i;
    for (i = 0; i < view->event_count; ++i) {
        const NativeGameEvent *event = &view->events[i];
        if (event->type == GAME_EVENT_HAZARD_PHASE &&
            event->actor_index == index &&
            event->hazard_type == view->hazards[index].type &&
            event->hazard_phase == view->hazards[index].phase) {
            return 1.0f;
        }
    }
    return 0.0f;
}

static void mat4_identity(float m[16])
{
    memset(m, 0, 16 * sizeof(float));
    m[0] = m[5] = m[10] = m[15] = 1.0f;
}

static void mat4_mul(float out[16], const float a[16], const float b[16])
{
    float r[16];
    int c, row;
    for (c = 0; c < 4; ++c) {
        for (row = 0; row < 4; ++row) {
            r[c * 4 + row] =
                a[0 * 4 + row] * b[c * 4 + 0] +
                a[1 * 4 + row] * b[c * 4 + 1] +
                a[2 * 4 + row] * b[c * 4 + 2] +
                a[3 * 4 + row] * b[c * 4 + 3];
        }
    }
    memcpy(out, r, sizeof(r));
}

static void mat4_look_at(float m[16], Vec3 eye, Vec3 center, Vec3 up)
{
    float fx = center.x - eye.x;
    float fy = center.y - eye.y;
    float fz = center.z - eye.z;
    float flen = sqrtf(fx * fx + fy * fy + fz * fz);
    float sx, sy, sz, slen;
    float ux, uy, uz;
    if (flen > 0.00001f) {
        fx /= flen; fy /= flen; fz /= flen;
    }
    sx = fy * up.z - fz * up.y;
    sy = fz * up.x - fx * up.z;
    sz = fx * up.y - fy * up.x;
    slen = sqrtf(sx * sx + sy * sy + sz * sz);
    if (slen > 0.00001f) {
        sx /= slen; sy /= slen; sz /= slen;
    }
    ux = sy * fz - sz * fy;
    uy = sz * fx - sx * fz;
    uz = sx * fy - sy * fx;

    mat4_identity(m);
    m[0] =  sx; m[4] =  sy; m[8]  =  sz; m[12] = -(sx * eye.x + sy * eye.y + sz * eye.z);
    m[1] =  ux; m[5] =  uy; m[9]  =  uz; m[13] = -(ux * eye.x + uy * eye.y + uz * eye.z);
    m[2] = -fx; m[6] = -fy; m[10] = -fz; m[14] =  (fx * eye.x + fy * eye.y + fz * eye.z);
}

static void mat4_perspective_vk(float m[16], float fov_y_rad, float aspect,
                                float z_near, float z_far)
{
    float f = 1.0f / tanf(fov_y_rad * 0.5f);
    memset(m, 0, 16 * sizeof(float));
    m[0] = f / fmaxf(0.01f, aspect);
    m[5] = f;
    m[10] = z_far / (z_near - z_far);
    m[11] = -1.0f;
    m[14] = (z_near * z_far) / (z_near - z_far);
}

static void mat4_ortho_vk(float m[16], float left, float right,
                          float bottom, float top, float z_near, float z_far)
{
    memset(m, 0, 16 * sizeof(float));
    m[0] = 2.0f / (right - left);
    m[5] = 2.0f / (top - bottom);
    m[10] = 1.0f / (z_near - z_far);
    m[12] = -(right + left) / (right - left);
    m[13] = -(top + bottom) / (top - bottom);
    m[14] = z_near / (z_near - z_far);
    m[15] = 1.0f;
}

static Vec3 lerp_vec3(Vec3 a, Vec3 b, float t)
{
    Vec3 r = {
        a.x + (b.x - a.x) * t,
        a.y + (b.y - a.y) * t,
        a.z + (b.z - a.z) * t,
    };
    return r;
}

static Quaternion nlerp_quat(Quaternion a, Quaternion b, float t)
{
    float dot = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
    float sign = dot < 0.0f ? -1.0f : 1.0f;
    Quaternion r = {
        a.x + (b.x * sign - a.x) * t,
        a.y + (b.y * sign - a.y) * t,
        a.z + (b.z * sign - a.z) * t,
        a.w + (b.w * sign - a.w) * t,
    };
    float len = sqrtf(r.x * r.x + r.y * r.y + r.z * r.z + r.w * r.w);
    if (len > 0.00001f) {
        r.x /= len; r.y /= len; r.z /= len; r.w /= len;
    } else {
        r = (Quaternion){0.0f, 0.0f, 0.0f, 1.0f};
    }
    return r;
}

/*
 * Rainbow Road / Tron / WipEout Linear Segment Color (tools/look_target/space.py):
 * Converts CourseSurface.color directly to saturated linear RGB.
 */
static void srgb_to_linear_rgb(Rgb design, float *out_r, float *out_g, float *out_b)
{
    *out_r = powf(clamp_f((float)design.r / 255.0f, 0.01f, 1.0f), 2.2f);
    *out_g = powf(clamp_f((float)design.g / 255.0f, 0.01f, 1.0f), 2.2f);
    *out_b = powf(clamp_f((float)design.b / 255.0f, 0.01f, 1.0f), 2.2f);
}

/* --- Shader Loading via SDL_GetBasePath() + Embedded Fallback --- */

static SDL_GPUShader *load_spirv_shader(SDL_GPUDevice *device, const char *name,
                                        SDL_GPUShaderStage stage,
                                        uint32_t num_samplers,
                                        uint32_t num_uniform_buffers)
{
    const char *base = SDL_GetBasePath();
    void *file_data = NULL;
    size_t file_size = 0;
    const uint8_t *code_ptr = NULL;
    size_t code_size = 0;
    SDL_GPUShaderCreateInfo info;
    SDL_GPUShader *shader;

    if (base != NULL) {
        char path[1024];
        snprintf(path, sizeof(path), "%sshaders/%s.spv", base, name);
        file_data = SDL_LoadFile(path, &file_size);
        if (file_data == NULL) {
            snprintf(path, sizeof(path), "%s../build/shaders/%s.spv", base, name);
            file_data = SDL_LoadFile(path, &file_size);
        }
    }
    if (file_data != NULL && file_size > 0) {
        code_ptr = (const uint8_t *)file_data;
        code_size = file_size;
    } else {
        char target[128];
        size_t i;
        snprintf(target, sizeof(target), "%s.spv", name);
        for (i = 0; i < sizeof(g_embedded_shaders) / sizeof(g_embedded_shaders[0]); ++i) {
            if (strcmp(g_embedded_shaders[i].name, target) == 0) {
                code_ptr = g_embedded_shaders[i].code;
                code_size = g_embedded_shaders[i].size;
                break;
            }
        }
    }
    if (code_ptr == NULL || code_size == 0) {
        SDL_SetError("missing SPIR-V shader: %s", name);
        if (file_data != NULL) SDL_free(file_data);
        return NULL;
    }

    memset(&info, 0, sizeof(info));
    info.code = code_ptr;
    info.code_size = code_size;
    info.entrypoint = "main";
    info.format = SDL_GPU_SHADERFORMAT_SPIRV;
    info.stage = stage;
    info.num_samplers = num_samplers;
    info.num_uniform_buffers = num_uniform_buffers;

    shader = SDL_CreateGPUShader(device, &info);
    if (file_data != NULL) {
        SDL_free(file_data);
    }
    return shader;
}

/* --- GPU Buffer Upload Helper --- */

static SDL_GPUBuffer *upload_gpu_buffer(SDL_GPUDevice *device,
                                        SDL_GPUBufferUsageFlags usage,
                                        const void *data, uint32_t size)
{
    SDL_GPUBufferCreateInfo binfo;
    SDL_GPUTransferBufferCreateInfo tinfo;
    SDL_GPUBuffer *buf;
    SDL_GPUTransferBuffer *tb;
    void *mapped;
    SDL_GPUCommandBuffer *cmd;
    SDL_GPUCopyPass *copy;
    SDL_GPUTransferBufferLocation src;
    SDL_GPUBufferRegion dst;

    memset(&binfo, 0, sizeof(binfo));
    binfo.usage = usage;
    binfo.size = size;
    buf = SDL_CreateGPUBuffer(device, &binfo);
    if (buf == NULL) return NULL;

    memset(&tinfo, 0, sizeof(tinfo));
    tinfo.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
    tinfo.size = size;
    tb = SDL_CreateGPUTransferBuffer(device, &tinfo);
    if (tb == NULL) {
        SDL_ReleaseGPUBuffer(device, buf);
        return NULL;
    }
    mapped = SDL_MapGPUTransferBuffer(device, tb, false);
    if (mapped == NULL) {
        SDL_ReleaseGPUTransferBuffer(device, tb);
        SDL_ReleaseGPUBuffer(device, buf);
        return NULL;
    }
    memcpy(mapped, data, size);
    SDL_UnmapGPUTransferBuffer(device, tb);

    cmd = SDL_AcquireGPUCommandBuffer(device);
    copy = SDL_BeginGPUCopyPass(cmd);
    memset(&src, 0, sizeof(src));
    src.transfer_buffer = tb;
    src.offset = 0;
    memset(&dst, 0, sizeof(dst));
    dst.buffer = buf;
    dst.offset = 0;
    dst.size = size;
    SDL_UploadToGPUBuffer(copy, &src, &dst, false);
    SDL_EndGPUCopyPass(copy);
    SDL_SubmitGPUCommandBuffer(cmd);
    SDL_ReleaseGPUTransferBuffer(device, tb);
    return buf;
}

/* --- 3D Architectural Course Mesh Builder --- */

typedef struct MeshBuilder {
    CourseVertex *verts;
    uint32_t *indices;
    uint32_t vcount;
    uint32_t icount;
    HdGpuCourseMeshProbe *probe;
} MeshBuilder;

static void mb_add_tri(MeshBuilder *mb,
                       Vec3 p0, Vec3 p1, Vec3 p2, Vec3 n,
                       float u0, float v0, float u1, float v1, float u2, float v2,
                       float r, float g, float b, float mat)
{
    uint32_t base = mb->vcount;
    if (mb->vcount + 3 > MAX_COURSE_VERTS || mb->icount + 3 > MAX_COURSE_INDICES) {
        return;
    }
    mb->verts[mb->vcount++] = (CourseVertex){p0.x, p0.y, p0.z, n.x, n.y, n.z, u0, v0, r, g, b, mat};
    mb->verts[mb->vcount++] = (CourseVertex){p1.x, p1.y, p1.z, n.x, n.y, n.z, u1, v1, r, g, b, mat};
    mb->verts[mb->vcount++] = (CourseVertex){p2.x, p2.y, p2.z, n.x, n.y, n.z, u2, v2, r, g, b, mat};
    mb->indices[mb->icount++] = base + 0;
    mb->indices[mb->icount++] = base + 1;
    mb->indices[mb->icount++] = base + 2;
}

static void mb_add_smooth_tri(MeshBuilder *mb,
                              Vec3 p0, Vec3 p1, Vec3 p2,
                              Vec3 n0, Vec3 n1, Vec3 n2,
                              float u0, float v0, float u1, float v1, float u2, float v2,
                              float r, float g, float b, float mat)
{
    uint32_t base = mb->vcount;
    if (mb->vcount + 3 > MAX_COURSE_VERTS || mb->icount + 3 > MAX_COURSE_INDICES) {
        return;
    }
    mb->verts[mb->vcount++] = (CourseVertex){p0.x, p0.y, p0.z, n0.x, n0.y, n0.z, u0, v0, r, g, b, mat};
    mb->verts[mb->vcount++] = (CourseVertex){p1.x, p1.y, p1.z, n1.x, n1.y, n1.z, u1, v1, r, g, b, mat};
    mb->verts[mb->vcount++] = (CourseVertex){p2.x, p2.y, p2.z, n2.x, n2.y, n2.z, u2, v2, r, g, b, mat};
    mb->indices[mb->icount++] = base + 0;
    mb->indices[mb->icount++] = base + 1;
    mb->indices[mb->icount++] = base + 2;
}

static void mb_add_quad(MeshBuilder *mb,
                        Vec3 p0, Vec3 p1, Vec3 p2, Vec3 p3,
                        Vec3 n, float u0, float v0, float u1, float v1,
                        float r, float g, float b, float mat)
{
    uint32_t base = mb->vcount;
    if (mb->vcount + 4 > MAX_COURSE_VERTS || mb->icount + 6 > MAX_COURSE_INDICES) {
        return;
    }
    mb->verts[mb->vcount++] = (CourseVertex){p0.x, p0.y, p0.z, n.x, n.y, n.z, u0, v0, r, g, b, mat};
    mb->verts[mb->vcount++] = (CourseVertex){p1.x, p1.y, p1.z, n.x, n.y, n.z, u1, v0, r, g, b, mat};
    mb->verts[mb->vcount++] = (CourseVertex){p2.x, p2.y, p2.z, n.x, n.y, n.z, u1, v1, r, g, b, mat};
    mb->verts[mb->vcount++] = (CourseVertex){p3.x, p3.y, p3.z, n.x, n.y, n.z, u0, v1, r, g, b, mat};
    mb->indices[mb->icount++] = base + 0;
    mb->indices[mb->icount++] = base + 1;
    mb->indices[mb->icount++] = base + 2;
    mb->indices[mb->icount++] = base + 0;
    mb->indices[mb->icount++] = base + 2;
    mb->indices[mb->icount++] = base + 3;
}

static void mb_add_smooth_quad(MeshBuilder *mb,
                               Vec3 p0, Vec3 p1, Vec3 p2, Vec3 p3,
                               Vec3 n0, Vec3 n1, Vec3 n2, Vec3 n3,
                               float u0, float v0, float u1, float v1,
                               float r, float g, float b, float mat)
{
    uint32_t base = mb->vcount;
    if (mb->vcount + 4 > MAX_COURSE_VERTS || mb->icount + 6 > MAX_COURSE_INDICES) {
        return;
    }
    mb->verts[mb->vcount++] = (CourseVertex){p0.x, p0.y, p0.z, n0.x, n0.y, n0.z, u0, v0, r, g, b, mat};
    mb->verts[mb->vcount++] = (CourseVertex){p1.x, p1.y, p1.z, n1.x, n1.y, n1.z, u1, v0, r, g, b, mat};
    mb->verts[mb->vcount++] = (CourseVertex){p2.x, p2.y, p2.z, n2.x, n2.y, n2.z, u1, v1, r, g, b, mat};
    mb->verts[mb->vcount++] = (CourseVertex){p3.x, p3.y, p3.z, n3.x, n3.y, n3.z, u0, v1, r, g, b, mat};
    mb->indices[mb->icount++] = base + 0;
    mb->indices[mb->icount++] = base + 1;
    mb->indices[mb->icount++] = base + 2;
    mb->indices[mb->icount++] = base + 0;
    mb->indices[mb->icount++] = base + 2;
    mb->indices[mb->icount++] = base + 3;
}

static float surface_z(const CourseSurface *s, float x, float y)
{
    return s->z + s->slope_x * (x - s->x0) + s->slope_y * (y - s->y0);
}

static Vec3 surface_norm(const CourseSurface *s)
{
    float nx = -s->slope_x;
    float ny = -s->slope_y;
    float nz = 1.0f;
    float len = sqrtf(nx * nx + ny * ny + nz * nz);
    return (Vec3){nx / len, ny / len, nz / len};
}

static void mb_add_box(MeshBuilder *mb,
                       float x0, float y0, float z0,
                       float x1, float y1, float z1,
                       float r, float g, float b, float mat)
{
    /* +Z top */
    mb_add_quad(mb,
                (Vec3){x0, y0, z1}, (Vec3){x1, y0, z1},
                (Vec3){x1, y1, z1}, (Vec3){x0, y1, z1},
                (Vec3){0.0f, 0.0f, 1.0f}, x0, y0, x1, y1, r, g, b, mat);
    /* -Z bottom */
    mb_add_quad(mb,
                (Vec3){x0, y1, z0}, (Vec3){x1, y1, z0},
                (Vec3){x1, y0, z0}, (Vec3){x0, y0, z0},
                (Vec3){0.0f, 0.0f, -1.0f}, x0, y0, x1, y1, r * 0.75f, g * 0.75f, b * 0.75f, mat);
    /* +X face */
    mb_add_quad(mb,
                (Vec3){x1, y0, z1}, (Vec3){x1, y1, z1},
                (Vec3){x1, y1, z0}, (Vec3){x1, y0, z0},
                (Vec3){1.0f, 0.0f, 0.0f}, y0, 0.0f, y1, z1 - z0, r, g, b, mat);
    /* -X face */
    mb_add_quad(mb,
                (Vec3){x0, y1, z1}, (Vec3){x0, y0, z1},
                (Vec3){x0, y0, z0}, (Vec3){x0, y1, z0},
                (Vec3){-1.0f, 0.0f, 0.0f}, y0, 0.0f, y1, z1 - z0, r, g, b, mat);
    /* +Y face */
    mb_add_quad(mb,
                (Vec3){x1, y1, z1}, (Vec3){x0, y1, z1},
                (Vec3){x0, y1, z0}, (Vec3){x1, y1, z0},
                (Vec3){0.0f, 1.0f, 0.0f}, x0, 0.0f, x1, z1 - z0, r, g, b, mat);
    /* -Y face */
    mb_add_quad(mb,
                (Vec3){x0, y0, z1}, (Vec3){x1, y0, z1},
                (Vec3){x1, y0, z0}, (Vec3){x0, y0, z0},
                (Vec3){0.0f, -1.0f, 0.0f}, x0, 0.0f, x1, z1 - z0, r, g, b, mat);
}

/*
 * Bright Neon Perimeter Rails on Open Edges (space.py lines 72-87):
 * w = 0.038m, z - 0.20 .. z + 0.11, mat_id = 4.0 (emits col * 5.2 in course.frag)
 */
static void mb_add_tron_edge_rail(MeshBuilder *mb, const NativeLevel *level,
                                  size_t self_index, const CourseSurface *s,
                                  float ax, float ay, float bx, float by,
                                  float out_nx, float out_ny,
                                  float r, float g, float b)
{
    const float w = 0.026f;
    float span = hypotf(bx - ax, by - ay);
    int steps = (int)ceilf(fmaxf(1.0f, span));
    int i;

    for (i = 0; i < steps; ++i) {
        float t0 = (float)i / (float)steps;
        float t1 = (float)(i + 1) / (float)steps;
        float x0 = ax + (bx - ax) * t0;
        float y0 = ay + (by - ay) * t0;
        float x1 = ax + (bx - ax) * t1;
        float y1 = ay + (by - ay) * t1;
        float mx = 0.5f * (x0 + x1);
        float my = 0.5f * (y0 + y1);
        float zm = surface_z(s, mx, my);
        float za = surface_z(s, x0, y0);
        float zb = surface_z(s, x1, y1);
        float adj_z = -1000.0f;
        unsigned adj_idx = (unsigned)self_index;

        if (native_level_height(level, mx + out_nx * 0.25f, my + out_ny * 0.25f,
                                &adj_z, &adj_idx) &&
            adj_idx != (unsigned)self_index &&
            fabsf(adj_z - zm) < 0.70f) {
            continue;
        }

        {
            float z_bot0 = za - 0.20f, z_top0 = za + 0.11f;
            float z_bot1 = zb - 0.20f, z_top1 = zb + 0.11f;
            Vec3 a_in_b  = {x0 - out_nx * w, y0 - out_ny * w, z_bot0};
            Vec3 b_in_b  = {x1 - out_nx * w, y1 - out_ny * w, z_bot1};
            Vec3 a_in_t  = {x0 - out_nx * w, y0 - out_ny * w, z_top0};
            Vec3 b_in_t  = {x1 - out_nx * w, y1 - out_ny * w, z_top1};
            Vec3 a_out_t = {x0 + out_nx * w, y0 + out_ny * w, z_top0};
            Vec3 b_out_t = {x1 + out_nx * w, y1 + out_ny * w, z_top1};
            Vec3 a_out_b = {x0 + out_nx * w, y0 + out_ny * w, z_bot0};
            Vec3 b_out_b = {x1 + out_nx * w, y1 + out_ny * w, z_bot1};

            /* Top, Inner, Outer faces of the glowing perimeter rail */
            mb_add_quad(mb, a_in_t, b_in_t, b_out_t, a_out_t,
                        (Vec3){0.0f, 0.0f, 1.0f}, (float)i, 0.0f, (float)(i + 1), 1.0f,
                        r, g, b, 4.0f);
            mb_add_quad(mb, a_in_b, b_in_b, b_in_t, a_in_t,
                        (Vec3){-out_nx, -out_ny, 0.0f}, (float)i, 0.0f, (float)(i + 1), 1.0f,
                        r, g, b, 4.0f);
            mb_add_quad(mb, a_out_t, b_out_t, b_out_b, a_out_b,
                        (Vec3){out_nx, out_ny, 0.0f}, (float)i, 0.0f, (float)(i + 1), 1.0f,
                        r, g, b, 4.0f);
        }
    }
}

/*
 * Sheer Dark Metallic Hull Walls + 5 Protruding Horizontal Glowing Tron Bands
 * (space.py lines 55-71: z - 0.25 .. z - 3.0, bands at -0.55, -1.05, -1.55, -2.05, -2.50)
 */
static void mb_add_hull_wall_and_bands(MeshBuilder *mb,
                                       const NativeLevel *level,
                                       size_t self_index,
                                       const CourseSurface *s,
                                       float ax, float ay, float bx, float by,
                                       float out_nx, float out_ny,
                                       float r, float g, float b)
{
    static const float band_dz[5] = {-0.55f, -1.05f, -1.55f, -2.05f, -2.50f};
    static const float band_th[5] = { 0.10f,  0.07f,  0.05f,  0.035f, 0.025f};
    float span = hypotf(bx - ax, by - ay);
    int steps = (int)ceilf(fmaxf(1.0f, span));
    int i, b_idx;
    const float wall_h = 3.0f;
    Vec3 n = {out_nx, out_ny, 0.0f};

    for (i = 0; i < steps; ++i) {
        float t0 = (float)i / (float)steps;
        float t1 = (float)(i + 1) / (float)steps;
        float x0 = ax + (bx - ax) * t0;
        float y0 = ay + (by - ay) * t0;
        float x1 = ax + (bx - ax) * t1;
        float y1 = ay + (by - ay) * t1;
        float z0 = surface_z(s, x0, y0);
        float z1 = surface_z(s, x1, y1);
        float mx = 0.5f * (x0 + x1);
        float my = 0.5f * (y0 + y1);
        float zm = 0.5f * (z0 + z1);
        float adj_z = -1000.0f;
        unsigned adj_idx = (unsigned)self_index;
        float drop = wall_h;

        if (native_level_height(level, mx + out_nx * 0.25f, my + out_ny * 0.25f,
                                &adj_z, &adj_idx) &&
            adj_idx != (unsigned)self_index) {
            if (adj_z >= zm - 0.15f) {
                continue;
            }
            if (zm - adj_z < drop) {
                drop = zm - adj_z;
            }
        }

        /* Sheer dark metallic hull face (z - 0.20 .. z - drop) */
        {
            Vec3 p0 = {x0, y0, z0 - 0.20f};
            Vec3 p1 = {x1, y1, z1 - 0.20f};
            Vec3 p2 = {x1, y1, z1 - drop};
            Vec3 p3 = {x0, y0, z0 - drop};
            mb_add_quad(mb, p0, p1, p2, p3, n, (float)i, 0.20f, (float)(i + 1), drop,
                        r, g, b, 6.0f);
        }

        /* 5 Protruding Horizontal Glowing Tron Bands (space.py lines 62-70) */
        for (b_idx = 0; b_idx < 5; ++b_idx) {
            float dz = band_dz[b_idx];
            float th = band_th[b_idx];
            float outset = 0.015f;
            if (drop < -dz + th + 0.05f) {
                continue;
            }
            {
                Vec3 f0 = {x0 + out_nx * outset, y0 + out_ny * outset, z0 + dz};
                Vec3 f1 = {x1 + out_nx * outset, y1 + out_ny * outset, z1 + dz};
                Vec3 f2 = {x1 + out_nx * outset, y1 + out_ny * outset, z1 + dz - th};
                Vec3 f3 = {x0 + out_nx * outset, y0 + out_ny * outset, z0 + dz - th};
                mb_add_quad(mb, f0, f1, f2, f3, n, (float)i, 0.0f, (float)(i + 1), 1.0f,
                            r * 2.6f, g * 2.6f, b * 2.6f, 9.0f);
            }
        }
    }
}

/*
 * WipEout V-Shaped Amber Speed-Pad Chevrons on Sloped Ramps (space.py lines 89-106)
 */
static void mb_add_wipeout_chevrons(MeshBuilder *mb, const NativeLevel *level, size_t index)
{
    const CourseSurface *s = &level->surfaces[index];
    /* Point along the route, not downhill: some ramps are climbed. */
    const CourseSurface *from = index > 0 ? &level->surfaces[index - 1] : s;
    const CourseSurface *to = index + 1 < level->surface_count
                                  ? &level->surfaces[index + 1] : s;
    float route_x = (to->x0 + to->x1) - (from->x0 + from->x1);
    float route_y = (to->y0 + to->y1) - (from->y0 + from->y1);
    float dx = s->x1 - s->x0;
    float dy = s->y1 - s->y0;
    float mx0 = 0.5f * (s->x0 + s->x1);
    float my0 = 0.5f * (s->y0 + s->y1);
    bool along_y;
    float d, length, widthv;
    int n_chev, k;
    float hw, th, sw;
    Vec3 n;

    if (fabsf(s->slope_x) + fabsf(s->slope_y) <= 0.05f) {
        return;
    }
    n = surface_norm(s);
    if (fabsf(s->slope_y) >= fabsf(s->slope_x)) {
        along_y = true;
        d = (route_y > 0.0f) ? 1.0f : -1.0f;
        length = dy;
        widthv = dx;
    } else {
        along_y = false;
        d = (route_x > 0.0f) ? 1.0f : -1.0f;
        length = dx;
        widthv = dy;
    }
    /* A long sweep keeps the V reading as an arrow from the 45 degree camera. */
    n_chev = (int)(length / 1.9f);
    if (n_chev < 2) n_chev = 2;
    hw = widthv * 0.22f;
    th = 0.30f;
    sw = 0.85f;

    for (k = 0; k < n_chev; ++k) {
        float t_off = ((float)k + 0.5f) / (float)n_chev * (length - 0.8f) + 0.4f;
        Vec3 pts[6];
        int p_idx;
        /* uv.x orders the chevrons along the route for the shader's running light. */
        float order = (d > 0.0f ? (float)k : (float)(n_chev - 1 - k)) * 0.22f;
        if (along_y) {
            float cy = s->y0 + t_off;
            float cx = mx0;
            float xy[6][2] = {
                {cx - hw, cy - d * sw},
                {cx,      cy + d * sw * 0.5f},
                {cx + hw, cy - d * sw},
                {cx + hw, cy - d * (sw + th)},
                {cx,      cy + d * (sw * 0.5f - th)},
                {cx - hw, cy - d * (sw + th)},
            };
            for (p_idx = 0; p_idx < 6; ++p_idx) {
                pts[p_idx] = (Vec3){
                    xy[p_idx][0],
                    xy[p_idx][1],
                    surface_z(s, xy[p_idx][0], xy[p_idx][1]) + 0.015f
                };
            }
        } else {
            float cx = s->x0 + t_off;
            float cy = my0;
            float xy[6][2] = {
                {cx - d * sw,               cy - hw},
                {cx + d * sw * 0.5f,        cy},
                {cx - d * sw,               cy + hw},
                {cx - d * (sw + th),        cy + hw},
                {cx + d * (sw * 0.5f - th), cy},
                {cx - d * (sw + th),        cy - hw},
            };
            for (p_idx = 0; p_idx < 6; ++p_idx) {
                pts[p_idx] = (Vec3){
                    xy[p_idx][0],
                    xy[p_idx][1],
                    surface_z(s, xy[p_idx][0], xy[p_idx][1]) + 0.015f
                };
            }
        }
        /* Left and right wings of the V-shaped WipEout speed chevron (mat_id = 8.0) */
        mb_add_quad(mb, pts[0], pts[1], pts[4], pts[5], n,
                    order, 0.0f, order, 1.0f, 1.0f, 0.42f, 0.05f, 8.0f);
        mb_add_quad(mb, pts[1], pts[2], pts[3], pts[4], n,
                    order, 0.0f, order, 1.0f, 1.0f, 0.42f, 0.05f, 8.0f);
    }
}

/*
 * Sleek Tapered Floating WipEout Underside Hull + Thruster Core (space.py lines 108-114)
 */
static void mb_add_tapered_hull(MeshBuilder *mb, const CourseSurface *s,
                                float r, float g, float b)
{
    float dx = s->x1 - s->x0;
    float dy = s->y1 - s->y0;
    float mx0 = 0.5f * (s->x0 + s->x1);
    float my0 = 0.5f * (s->y0 + s->y1);
    float depth = 4.5f + fminf(dx, dy) * 0.55f;
    float tx = dx * 0.25f;
    float ty = dy * 0.25f;
    float z_tip = surface_z(s, mx0, my0) - 3.0f - depth;

    Vec3 t0 = {s->x0, s->y0, surface_z(s, s->x0, s->y0) - 3.0f};
    Vec3 t1 = {s->x1, s->y0, surface_z(s, s->x1, s->y0) - 3.0f};
    Vec3 t2 = {s->x1, s->y1, surface_z(s, s->x1, s->y1) - 3.0f};
    Vec3 t3 = {s->x0, s->y1, surface_z(s, s->x0, s->y1) - 3.0f};

    Vec3 b0 = {mx0 - tx * 0.5f, my0 - ty * 0.5f, z_tip};
    Vec3 b1 = {mx0 + tx * 0.5f, my0 - ty * 0.5f, z_tip};
    Vec3 b2 = {mx0 + tx * 0.5f, my0 + ty * 0.5f, z_tip};
    Vec3 b3 = {mx0 - tx * 0.5f, my0 + ty * 0.5f, z_tip};

    mb_add_quad(mb, t0, t1, b1, b0, (Vec3){0.0f, -0.85f, -0.52f},
                0.0f, 3.0f, 1.0f, 4.0f, r, g, b, 6.0f);
    mb_add_quad(mb, t1, t2, b2, b1, (Vec3){0.85f, 0.0f, -0.52f},
                0.0f, 3.0f, 1.0f, 4.0f, r, g, b, 6.0f);
    mb_add_quad(mb, t2, t3, b3, b2, (Vec3){0.0f, 0.85f, -0.52f},
                0.0f, 3.0f, 1.0f, 4.0f, r, g, b, 6.0f);
    mb_add_quad(mb, t3, t0, b0, b3, (Vec3){-0.85f, 0.0f, -0.52f},
                0.0f, 3.0f, 1.0f, 4.0f, r, g, b, 6.0f);
    mb_add_quad(mb, b0, b1, b2, b3, (Vec3){0.0f, 0.0f, -1.0f},
                0.0f, 4.0f, 1.0f, 4.0f, r, g, b, 6.0f);

    /* Glowing Thruster Engine Tip at Bottom of Hull (space.py lines 112-113: fx = 0.13*dx, 0.8*fx = 0.416*tx) */
    mb_add_box(mb,
               mx0 - tx * 0.42f, my0 - ty * 0.42f, z_tip - 0.25f,
               mx0 + tx * 0.42f, my0 + ty * 0.42f, z_tip + 0.02f,
               r * 5.0f, g * 5.0f, b * 5.0f, 9.0f);
}

/*
 * Glowing Arcade Bumpers (space.py lines 125-129):
 * Dark metal cylinder base + glowing neon ring + glossy clearcoat dome
 */
static void mb_add_bumper_mesh_at_z(MeshBuilder *mb, const Bumper *bumper, float ground)
{
    enum { SLICES = 28, RINGS = 9 };
    float r, g, b;
    int ring, s;
    float rad = bumper->radius;

    srgb_to_linear_rgb(bumper->color, &r, &g, &b);

    /* 1. Dark Metal Cylinder Base (rad * 1.18, ground .. ground + 0.20) + Glowing Ring (rad * 1.08) */
    for (s = 0; s < SLICES; ++s) {
        float a0 = (float)s * TAU_F / (float)SLICES;
        float a1 = (float)(s + 1) * TAU_F / (float)SLICES;
        Vec3 n0 = {cosf(a0), sinf(a0), 0.0f};
        Vec3 n1 = {cosf(a1), sinf(a1), 0.0f};
        float rb = rad * 1.18f;
        float rg = rad * 1.19f;

        mb_add_smooth_quad(mb,
                           (Vec3){bumper->x + n0.x * rb, bumper->y + n0.y * rb, ground + 0.20f},
                           (Vec3){bumper->x + n1.x * rb, bumper->y + n1.y * rb, ground + 0.20f},
                           (Vec3){bumper->x + n1.x * rb, bumper->y + n1.y * rb, ground},
                           (Vec3){bumper->x + n0.x * rb, bumper->y + n0.y * rb, ground},
                           n0, n1, n1, n0, 0.0f, 3.0f, 1.0f, 3.2f, r, g, b, 6.0f);

        mb_add_smooth_quad(mb,
                           (Vec3){bumper->x + n0.x * rg, bumper->y + n0.y * rg, ground + 0.23f},
                           (Vec3){bumper->x + n1.x * rg, bumper->y + n1.y * rg, ground + 0.23f},
                           (Vec3){bumper->x + n1.x * rg, bumper->y + n1.y * rg, ground + 0.17f},
                           (Vec3){bumper->x + n0.x * rg, bumper->y + n0.y * rg, ground + 0.17f},
                           n0, n1, n1, n0, 0.0f, 0.0f, 1.0f, 1.0f,
                           r * 5.2f, g * 5.2f, b * 5.2f, 9.0f);
    }

    /* 2. Glossy Clearcoated Bumper Dome (rad * 0.90) */
    for (ring = 0; ring < RINGS; ++ring) {
        float v0 = (float)ring / (float)RINGS;
        float v1 = (float)(ring + 1) / (float)RINGS;
        float phi0 = v0 * (PI_F * 0.5f);
        float phi1 = v1 * (PI_F * 0.5f);
        float r0 = cosf(phi0) * (rad * 0.90f);
        float z0 = sinf(phi0) * (rad * 0.58f) + ground + 0.18f;
        float r1 = cosf(phi1) * (rad * 0.90f);
        float z1 = sinf(phi1) * (rad * 0.58f) + ground + 0.18f;

        for (s = 0; s < SLICES; ++s) {
            float u0 = (float)s / (float)SLICES;
            float u1 = (float)(s + 1) / (float)SLICES;
            float a0 = u0 * TAU_F;
            float a1 = u1 * TAU_F;
            Vec3 p00 = {bumper->x + cosf(a0) * r0, bumper->y + sinf(a0) * r0, z0};
            Vec3 p10 = {bumper->x + cosf(a1) * r0, bumper->y + sinf(a1) * r0, z0};
            Vec3 p11 = {bumper->x + cosf(a1) * r1, bumper->y + sinf(a1) * r1, z1};
            Vec3 p01 = {bumper->x + cosf(a0) * r1, bumper->y + sinf(a0) * r1, z1};
            Vec3 n00 = {cosf(a0) * cosf(phi0), sinf(a0) * cosf(phi0), sinf(phi0)};
            Vec3 n10 = {cosf(a1) * cosf(phi0), sinf(a1) * cosf(phi0), sinf(phi0)};
            Vec3 n11 = {cosf(a1) * cosf(phi1), sinf(a1) * cosf(phi1), sinf(phi1)};
            Vec3 n01 = {cosf(a0) * cosf(phi1), sinf(a0) * cosf(phi1), sinf(phi1)};
            mb_add_smooth_quad(mb, p00, p10, p11, p01, n00, n10, n11, n01,
                               u0, v0, u1, v1, r, g, b, 5.0f);
        }
    }
}

static void mb_add_bumper_mesh(MeshBuilder *mb, const NativeLevel *level,
                               const Bumper *bumper)
{
    float ground = 0.0f;
    if (!native_level_height(level, bumper->x, bumper->y, &ground, NULL)) {
        return;
    }
    mb_add_bumper_mesh_at_z(mb, bumper, ground);
}

/*
 * 3D Vertical Tron Light-Cycle Ribbon Trail (space.py lines 148-155)
 */
static void mb_add_tron_trail_ribbon(MeshBuilder *mb, const NativeLevel *level)
{
    static const float trail[9][2] = {
        {8.4f, 3.0f},  {10.0f, 3.0f}, {12.0f, 3.05f},
        {13.8f, 3.1f}, {15.4f, 3.2f}, {16.6f, 3.5f},
        {17.6f, 4.1f}, {18.5f, 4.9f}, {19.0f, 5.4f},
    };
    int k;
    if (level != native_practice_level()) {
        return;
    }
    for (k = 0; k < 8; ++k) {
        float x0 = trail[k][0],     y0 = trail[k][1];
        float x1 = trail[k + 1][0], y1 = trail[k + 1][1];
        float z0 = 10.0f, z1 = 10.0f;
        float f0 = (float)k / 8.0f;
        float f1 = (float)(k + 1) / 8.0f;
        float f_mid = (float)(k + 1) / 8.0f;
        float h0 = 0.02f + 0.42f * f0;
        float h1 = 0.02f + 0.42f * f1;
        float dx = x1 - x0, dy = y1 - y0;
        float len = hypotf(dx, dy);
        float nx = (len > 0.001f) ? (-dy / len * 0.014f) : 0.0f;
        float ny = (len > 0.001f) ? ( dx / len * 0.014f) : 0.014f;
        float er = 0.10f * 3.6f * f_mid * f_mid;
        float eg = 0.55f * 3.6f * f_mid * f_mid;
        float eb = 1.00f * 3.6f * f_mid * f_mid;

        native_level_height(level, x0, y0, &z0, NULL);
        native_level_height(level, x1, y1, &z1, NULL);

        /* Both sides + top edge of the vertical Tron light-cycle ribbon */
        mb_add_quad(mb,
                    (Vec3){x0 + nx, y0 + ny, z0 + h0},
                    (Vec3){x1 + nx, y1 + ny, z1 + h1},
                    (Vec3){x1 + nx, y1 + ny, z1 + 0.02f},
                    (Vec3){x0 + nx, y0 + ny, z0 + 0.02f},
                    (Vec3){nx, ny, 0.0f}, 0.0f, 0.0f, 1.0f, 1.0f, er, eg, eb, 9.0f);
        mb_add_quad(mb,
                    (Vec3){x1 - nx, y1 - ny, z1 + h1},
                    (Vec3){x0 - nx, y0 - ny, z0 + h0},
                    (Vec3){x0 - nx, y0 - ny, z0 + 0.02f},
                    (Vec3){x1 - nx, y1 - ny, z1 + 0.02f},
                    (Vec3){-nx, -ny, 0.0f}, 0.0f, 0.0f, 1.0f, 1.0f, er, eg, eb, 9.0f);
        mb_add_quad(mb,
                    (Vec3){x0 - nx, y0 - ny, z0 + h0},
                    (Vec3){x1 - nx, y1 - ny, z1 + h1},
                    (Vec3){x1 + nx, y1 + ny, z1 + h1},
                    (Vec3){x0 + nx, y0 + ny, z0 + h0},
                    (Vec3){0.0f, 0.0f, 1.0f}, 0.0f, 0.0f, 1.0f, 1.0f, er * 1.25f, eg * 1.25f, eb * 1.25f, 9.0f);
    }
}

/*
 * Enclosing Deep Space Sky Box (mat_id = 7.0: Nebula, Voronoi Stars & Banded Gas Giant Planet)
 * Drawn only in PASS 2A (excluded from PASS 1 shadow map via st->shadow_index_count).
 */
static void mb_add_space_skybox(MeshBuilder *mb)
{
    /* The camera must stay inside this: long courses put it past y = 100. The
     * shader shades from the view ray alone, so the box's size doesn't show. */
    const float S = 500.0f;
    mb_add_box(mb, -S, -S, -S, S, S, S, 0.02f, 0.04f, 0.08f, 7.0f);
}

/* --- Layered Arcade Course Format v1 (NativeCourseAsset) Mesh Generator --- */

static const NativeCoursePatch *course_find_patch_by_id(const NativeCourseAsset *asset,
                                                        uint32_t patch_id)
{
    size_t i;
    if (asset == NULL || asset->patches == NULL) return NULL;
    for (i = 0; i < asset->patch_count; ++i) {
        if (asset->patches[i].id == patch_id) return &asset->patches[i];
    }
    return NULL;
}

static const NativeCourseType *course_find_type_by_id(const NativeCourseAsset *asset,
                                                      uint16_t type_id)
{
    if (asset == NULL || asset->types == NULL || type_id >= asset->type_count) {
        return NULL;
    }
    if (asset->types[type_id].id != type_id) return NULL;
    return &asset->types[type_id];
}

static const NativeCourseWall *course_find_wall_by_id(const NativeCourseAsset *asset,
                                                      uint32_t wall_id,
                                                      size_t *out_wall_index)
{
    size_t i;
    if (asset == NULL || asset->walls == NULL) return NULL;
    for (i = 0; i < asset->wall_count; ++i) {
        if (asset->walls[i].id == wall_id) {
            if (out_wall_index != NULL) *out_wall_index = i;
            return &asset->walls[i];
        }
    }
    return NULL;
}

static void course_style_linear_rgb(const NativeCourseType *type,
                                    const NativeCoursePatch *patch,
                                    uint16_t region_id,
                                    float *out_r, float *out_g, float *out_b,
                                    float *out_mat)
{
    /* Rainbow Road / Tron 9-color saturated palette from tools/look_target/space.py */
    static const Rgb palette[9] = {
        { 77, 181, 221}, /* Cyan */
        {231, 106, 165}, /* Magenta-Pink */
        {236, 171,  73}, /* Gold-Amber */
        {112, 208, 146}, /* Mint-Green */
        {115, 183, 236}, /* Electric-Blue */
        {185, 136, 231}, /* Violet */
        {238, 117,  94}, /* Coral-Red */
        {229, 208,  91}, /* Laser-Yellow */
        {102, 224, 170}, /* Seafoam */
    };
    unsigned idx;

    if (type != NULL && (type->flags & NATIVE_COURSE_TYPE_GOAL) != 0) {
        srgb_to_linear_rgb(palette[8], out_r, out_g, out_b);
        *out_mat = 3.0f;
        return;
    }
    if (type != NULL && (type->flags & NATIVE_COURSE_TYPE_LETHAL_ACID) != 0) {
        *out_r = 0.06f;
        *out_g = 0.92f;
        *out_b = 0.22f;
        *out_mat = 1.0f;
        return;
    }

    if (type != NULL && type->render_style_id != 0) {
        idx = (unsigned)(type->render_style_id - 1u);
    } else if (patch != NULL && patch->style_id != 0) {
        idx = (unsigned)(patch->style_id - 1u);
    } else if (region_id != 0) {
        idx = (unsigned)(region_id - 1u);
    } else {
        idx = 0u;
    }
    srgb_to_linear_rgb(palette[idx % 9u], out_r, out_g, out_b);
    *out_mat = (type != NULL && type->material_id <= 2u) ? (float)type->material_id : 0.0f;
}

static Vec3 tri_normal_vec3(Vec3 a, Vec3 b, Vec3 c)
{
    float ax = b.x - a.x, ay = b.y - a.y, az = b.z - a.z;
    float bx = c.x - a.x, by = c.y - a.y, bz = c.z - a.z;
    float nx = ay * bz - az * by;
    float ny = az * bx - ax * bz;
    float nz = ax * by - ay * bx;
    float len = sqrtf(nx * nx + ny * ny + nz * nz);
    if (len > 1e-6f) {
        return (Vec3){nx / len, ny / len, nz / len};
    }
    return (Vec3){0.0f, 0.0f, 1.0f};
}

static void mb_add_edge_rail_segment(MeshBuilder *mb, Vec3 a, Vec3 b,
                                     float out_nx, float out_ny,
                                     float r, float g, float bl)
{
    const float w = 0.026f;
    float z_bot0 = a.z - 0.20f, z_top0 = a.z + 0.11f;
    float z_bot1 = b.z - 0.20f, z_top1 = b.z + 0.11f;
    Vec3 a_in_b  = {a.x - out_nx * w, a.y - out_ny * w, z_bot0};
    Vec3 b_in_b  = {b.x - out_nx * w, b.y - out_ny * w, z_bot1};
    Vec3 a_in_t  = {a.x - out_nx * w, a.y - out_ny * w, z_top0};
    Vec3 b_in_t  = {b.x - out_nx * w, b.y - out_ny * w, z_top1};
    Vec3 a_out_t = {a.x + out_nx * w, a.y + out_ny * w, z_top0};
    Vec3 b_out_t = {b.x + out_nx * w, b.y + out_ny * w, z_top1};
    Vec3 a_out_b = {a.x + out_nx * w, a.y + out_ny * w, z_bot0};
    Vec3 b_out_b = {b.x + out_nx * w, b.y + out_ny * w, z_bot1};

    mb_add_quad(mb, a_in_t, b_in_t, b_out_t, a_out_t,
                (Vec3){0.0f, 0.0f, 1.0f}, 0.0f, 0.0f, 1.0f, 1.0f, r, g, bl, 4.0f);
    mb_add_quad(mb, a_in_b, b_in_b, b_in_t, a_in_t,
                (Vec3){-out_nx, -out_ny, 0.0f}, 0.0f, 0.0f, 1.0f, 1.0f, r, g, bl, 4.0f);
    mb_add_quad(mb, a_out_t, b_out_t, b_out_b, a_out_b,
                (Vec3){out_nx, out_ny, 0.0f}, 0.0f, 0.0f, 1.0f, 1.0f, r, g, bl, 4.0f);
}

static void mb_add_mitered_edge_rail_segment(MeshBuilder *mb, Vec3 a, Vec3 b,
                                             float out_nx, float out_ny,
                                             int miter_a, int miter_b,
                                             bool cap_a, bool cap_b,
                                             float r, float g, float bl)
{
    const float w = 0.036f;
    float tx = -out_ny;
    float ty = out_nx;
    float s_out_a = (float)miter_a * w;
    float s_in_a = -(float)miter_a * w;
    float s_out_b = (float)miter_b * w;
    float s_in_b = -(float)miter_b * w;
    float z_bot0 = a.z - 0.16f, z_top0 = a.z + 0.11f;
    float z_bot1 = b.z - 0.16f, z_top1 = b.z + 0.11f;
    Vec3 a_in_b  = {a.x - out_nx * w + tx * s_in_a,  a.y - out_ny * w + ty * s_in_a,  z_bot0};
    Vec3 b_in_b  = {b.x - out_nx * w + tx * s_in_b,  b.y - out_ny * w + ty * s_in_b,  z_bot1};
    Vec3 a_in_t  = {a.x - out_nx * w + tx * s_in_a,  a.y - out_ny * w + ty * s_in_a,  z_top0};
    Vec3 b_in_t  = {b.x - out_nx * w + tx * s_in_b,  b.y - out_ny * w + ty * s_in_b,  z_top1};
    Vec3 a_out_t = {a.x + out_nx * w + tx * s_out_a, a.y + out_ny * w + ty * s_out_a, z_top0};
    Vec3 b_out_t = {b.x + out_nx * w + tx * s_out_b, b.y + out_ny * w + ty * s_out_b, z_top1};
    Vec3 a_out_b = {a.x + out_nx * w + tx * s_out_a, a.y + out_ny * w + ty * s_out_a, z_bot0};
    Vec3 b_out_b = {b.x + out_nx * w + tx * s_out_b, b.y + out_ny * w + ty * s_out_b, z_bot1};

    mb_add_quad(mb, a_in_t, b_in_t, b_out_t, a_out_t,
                (Vec3){0.0f, 0.0f, 1.0f}, 0.0f, 0.0f, 1.0f, 1.0f, r, g, bl, 4.0f);
    mb_add_quad(mb, a_in_b, b_in_b, b_in_t, a_in_t,
                (Vec3){-out_nx, -out_ny, 0.0f}, 0.0f, 0.0f, 1.0f, 1.0f, r, g, bl, 4.0f);
    mb_add_quad(mb, a_out_t, b_out_t, b_out_b, a_out_b,
                (Vec3){out_nx, out_ny, 0.0f}, 0.0f, 0.0f, 1.0f, 1.0f, r, g, bl, 4.0f);
    if (cap_a) {
        mb_add_quad(mb, a_in_b, a_in_t, a_out_t, a_out_b,
                    (Vec3){-tx, -ty, 0.0f}, 0.0f, 0.0f, 1.0f, 0.0f, r, g, bl, 4.0f);
    }
    if (cap_b) {
        mb_add_quad(mb, b_out_b, b_out_t, b_in_t, b_in_b,
                    (Vec3){tx, ty, 0.0f}, 0.0f, 0.0f, 1.0f, 0.0f, r, g, bl, 4.0f);
    }
}

static void mb_add_edge_hull_segment(MeshBuilder *mb, Vec3 a, Vec3 b,
                                     float out_nx, float out_ny, float drop,
                                     bool is_bridge_fascia, bool arcade_race_mesh,
                                     float r, float g, float bl)
{
    static const float band_dz[5] = {-0.55f, -1.05f, -1.55f, -2.05f, -2.50f};
    static const float band_th[5] = { 0.10f,  0.07f,  0.05f,  0.035f, 0.025f};
    Vec3 n = {out_nx, out_ny, 0.0f};
    float top_inset = is_bridge_fascia ? 0.0f : (arcade_race_mesh ? 0.16f : 0.20f);
    int b_idx;

    if (drop <= top_inset + 0.02f) return;

    mb_add_quad(mb,
                (Vec3){a.x, a.y, a.z - top_inset},
                (Vec3){b.x, b.y, b.z - top_inset},
                (Vec3){b.x, b.y, b.z - drop},
                (Vec3){a.x, a.y, a.z - drop},
                n, 0.0f, top_inset, 1.0f, fminf(drop, 2.95f), r, g, bl, 6.0f);

    if (is_bridge_fascia) {
        float th = fminf(0.06f, drop * 0.35f);
        float outset = 0.014f;
        mb_add_quad(mb,
                    (Vec3){a.x + out_nx * outset, a.y + out_ny * outset, a.z - drop + th},
                    (Vec3){b.x + out_nx * outset, b.y + out_ny * outset, b.z - drop + th},
                    (Vec3){b.x + out_nx * outset, b.y + out_ny * outset, b.z - drop},
                    (Vec3){a.x + out_nx * outset, a.y + out_ny * outset, a.z - drop},
                    n, 0.0f, 0.0f, 1.0f, 1.0f, r * 2.8f, g * 2.8f, bl * 2.8f, 9.0f);
        return;
    }

    for (b_idx = 0; b_idx < 5; ++b_idx) {
        float dz = band_dz[b_idx];
        float th = band_th[b_idx];
        float outset = arcade_race_mesh ? 0.004f : 0.015f;
        if (drop < -dz + th + 0.05f) continue;
        mb_add_quad(mb,
                    (Vec3){a.x + out_nx * outset, a.y + out_ny * outset, a.z + dz},
                    (Vec3){b.x + out_nx * outset, b.y + out_ny * outset, b.z + dz},
                    (Vec3){b.x + out_nx * outset, b.y + out_ny * outset, b.z + dz - th},
                    (Vec3){a.x + out_nx * outset, a.y + out_ny * outset, a.z + dz - th},
                    n, 0.0f, 0.0f, 1.0f, 1.0f, r * 2.6f, g * 2.6f, bl * 2.6f, 9.0f);
    }
}

/* Cardinal direction: 0=South(-Y, corners 0->1), 1=East(+X, corners 1->3),
 * 2=North(+Y, corners 3->2), 3=West(-X, corners 2->0) */
static bool course_cell_has_cardinal_edge(const NativeCourseCell *cell,
                                          uint8_t render_mask, int dir)
{
    uint8_t m;
    if (cell == NULL || cell->type_id == 0) return false;
    m = render_mask & 3u;
    if (m == 0) return false;
    if (m == 3u) return true;
    if (cell->diagonal == 0) {
        /* sub 0 (bit 0): (0,1,3) -> South(0), East(1)
         * sub 1 (bit 1): (0,3,2) -> North(2), West(3) */
        if (dir == 0 || dir == 1) return (m & 1u) != 0;
        return (m & 2u) != 0;
    } else {
        /* sub 0 (bit 0): (0,1,2) -> South(0), West(3)
         * sub 1 (bit 1): (1,3,2) -> East(1), North(2) */
        if (dir == 0 || dir == 3) return (m & 1u) != 0;
        return (m & 2u) != 0;
    }
}

static bool course_patch_cell_corners(const NativeCourseAsset *asset,
                                      const NativeCoursePatch *patch,
                                      const NativeCourseCornerOverlay *overlay,
                                      uint32_t col, uint32_t row,
                                      Vec3 base_corners[4],
                                      Vec3 top_corners[4],
                                      const NativeCourseCell **out_cell,
                                      const NativeCourseType **out_type)
{
    uint32_t cell_idx;
    uint32_t stride;
    uint32_t h_idx[4];
    const NativeCourseCell *cell;
    const NativeCourseType *type;
    float x0, x1, y0, y1, wall_h = 0.0f;
    int i;

    if (asset == NULL || patch == NULL || col >= patch->columns || row >= patch->rows) {
        return false;
    }
    cell_idx = row * (uint32_t)patch->columns + col;
    if (cell_idx >= patch->cell_count ||
        (uint64_t)patch->cell_offset + cell_idx >= asset->cell_count) {
        return false;
    }
    cell = &asset->cells[patch->cell_offset + cell_idx];
    type = course_find_type_by_id(asset, cell->type_id);
    if (out_cell != NULL) *out_cell = cell;
    if (out_type != NULL) *out_type = type;
    if (cell->type_id == 0 || (cell->triangle_mask & 3u) == 0 || type == NULL) {
        return false;
    }
    if ((type->flags & NATIVE_COURSE_TYPE_WALL_COLUMN) != 0) {
        wall_h = native_course_q_to_float(type->wall_height_q);
    }

    stride = (uint32_t)patch->columns + 1u;
    h_idx[0] = row * stride + col;
    h_idx[1] = h_idx[0] + 1u;
    h_idx[2] = h_idx[0] + stride;
    h_idx[3] = h_idx[2] + 1u;

    x0 = native_course_q_to_float(patch->origin_x_q + (int32_t)col * (int32_t)patch->cell_size_q);
    x1 = native_course_q_to_float(patch->origin_x_q + (int32_t)(col + 1u) * (int32_t)patch->cell_size_q);
    y0 = native_course_q_to_float(patch->origin_y_q + (int32_t)row * (int32_t)patch->cell_size_q);
    y1 = native_course_q_to_float(patch->origin_y_q + (int32_t)(row + 1u) * (int32_t)patch->cell_size_q);

    base_corners[0] = (Vec3){x0, y0, 0.0f};
    base_corners[1] = (Vec3){x1, y0, 0.0f};
    base_corners[2] = (Vec3){x0, y1, 0.0f};
    base_corners[3] = (Vec3){x1, y1, 0.0f};

    for (i = 0; i < 4; ++i) {
        int32_t z_q;
        if ((patch->flags & NATIVE_COURSE_PATCH_CELL_CORNERS_I32) != 0) {
            const NativeCourseExtension *extension = asset->extension;
            uint64_t local = (uint64_t)cell_idx * 4u + (uint64_t)i;
            uint64_t global = (uint64_t)patch->corner_height_offset + local;
            int64_t sum;
            if (extension == NULL || local >= patch->corner_height_count ||
                global >= extension->cell_corner_delta_q32_count) {
                return false;
            }
            sum = (int64_t)patch->origin_z_q +
                  extension->cell_corner_deltas_q32[global];
            if (sum < INT32_MIN || sum > INT32_MAX) return false;
            z_q = (int32_t)sum;
        } else if ((patch->flags & NATIVE_COURSE_PATCH_CELL_CORNERS) != 0) {
            uint64_t local = (uint64_t)cell_idx * 4u + (uint64_t)i;
            uint64_t global = (uint64_t)patch->corner_height_offset + local;
            if (local >= patch->corner_height_count ||
                global >= asset->cell_corner_delta_count) {
                return false;
            }
            z_q = patch->origin_z_q +
                  (int32_t)asset->cell_corner_deltas_q[global];
        } else {
            if (h_idx[i] >= patch->height_count ||
                (uint64_t)patch->height_offset + h_idx[i] >=
                    asset->height_delta_count) {
                return false;
            }
            z_q = patch->origin_z_q +
                  (int32_t)asset->height_deltas_q[
                      patch->height_offset + h_idx[i]];
        }
        base_corners[i].z = native_course_q_to_float(z_q);
        top_corners[i] = base_corners[i];
        top_corners[i].z += wall_h;
    }
    if (overlay != NULL) {
        uint16_t subindex;
        bool found = false;
        for (subindex = 0; subindex < 2; ++subindex) {
            NativeCourseFace face;
            int indices[3];
            if ((cell->triangle_mask & (uint8_t)(1u << subindex)) == 0) {
                continue;
            }
            if (!native_course_face_from_ref_with_overlay(
                    asset, overlay,
                    (NativeFaceRef){patch->id, cell_idx,
                                    NATIVE_COURSE_FACE_TOP, subindex},
                    &face)) {
                return false;
            }
            if (cell->diagonal == 0) {
                if (subindex == 0) {
                    indices[0] = 0; indices[1] = 1; indices[2] = 3;
                } else {
                    indices[0] = 0; indices[1] = 3; indices[2] = 2;
                }
            } else if (subindex == 0) {
                indices[0] = 0; indices[1] = 1; indices[2] = 2;
            } else {
                indices[0] = 1; indices[1] = 3; indices[2] = 2;
            }
            for (i = 0; i < 3; ++i) {
                float top_z = native_course_q_to_float(face.vertices_q[i].z);
                top_corners[indices[i]].z = top_z;
                base_corners[indices[i]].z = top_z - wall_h;
            }
            found = true;
        }
        if (!found) return false;
    }
    return true;
}

/*
 * Crease-aware vertex normal for banked curves and bowls:
 * Smooths across shared grid vertices when adjacent cells meet at < 35 degrees (dot > 0.82),
 * while preserving razor-sharp facet normals at architectural creases and wall steps.
 */
static Vec3 course_smooth_vertex_normal(const NativeCourseAsset *asset,
                                        const NativeCoursePatch *patch,
                                        const NativeCourseCornerOverlay *overlay,
                                        Vec3 v_pos, Vec3 face_n)
{
    float pitch;
    int gx, gy, dy, dx;
    Vec3 sum = face_n;

    if (asset == NULL || patch == NULL || patch->cell_size_q == 0) {
        return face_n;
    }
    /*
     * Sentinel patches have independently visible triangles.  Until the
     * arcade's authored fascia primitives are decoded, keep their exact face
     * normals: the hidden sentinel corner must not bend a visible triangle.
     * Legacy patches retain the established crease-aware smoothing below.
     */
    if (native_course_patch_requires_authored_fascia(asset, patch)) {
        return face_n;
    }
    pitch = native_course_q_to_float(patch->cell_size_q);
    gx = (int)floorf((v_pos.x - native_course_q_to_float(patch->origin_x_q)) / pitch + 0.5f);
    gy = (int)floorf((v_pos.y - native_course_q_to_float(patch->origin_y_q)) / pitch + 0.5f);

    for (dy = -1; dy <= 0; ++dy) {
        for (dx = -1; dx <= 0; ++dx) {
            int col = gx + dx;
            int row = gy + dy;
            Vec3 bc[4], tc[4], cn;
            float dz_dx, dz_dy, len, dot;
            if (col < 0 || col >= (int)patch->columns ||
                row < 0 || row >= (int)patch->rows) {
                continue;
            }
            if (!course_patch_cell_corners(asset, patch, overlay,
                                           (uint32_t)col, (uint32_t)row,
                                           bc, tc, NULL, NULL) ||
                native_course_effective_render_mask_with_overlay(
                    asset, patch,
                    (uint32_t)row * (uint32_t)patch->columns +
                        (uint32_t)col, overlay) == 0) {
                continue;
            }
            dz_dx = ((tc[1].z - tc[0].z) + (tc[3].z - tc[2].z)) / (2.0f * pitch);
            dz_dy = ((tc[2].z - tc[0].z) + (tc[3].z - tc[1].z)) / (2.0f * pitch);
            cn = (Vec3){-dz_dx, -dz_dy, 1.0f};
            len = sqrtf(cn.x * cn.x + cn.y * cn.y + cn.z * cn.z);
            if (len > 1e-6f) {
                cn.x /= len; cn.y /= len; cn.z /= len;
            }
            dot = cn.x * face_n.x + cn.y * face_n.y + cn.z * face_n.z;
            if (dot > 0.82f) {
                sum.x += cn.x;
                sum.y += cn.y;
                sum.z += cn.z;
            }
        }
    }
    {
        float slen = sqrtf(sum.x * sum.x + sum.y * sum.y + sum.z * sum.z);
        if (slen > 1e-6f) {
            return (Vec3){sum.x / slen, sum.y / slen, sum.z / slen};
        }
    }
    return face_n;
}

static void mb_add_bar_end_post(MeshBuilder *mb, float px, float py,
                                float z_bot, float z_top)
{
    enum { POST_SIDES = 8 };
    const float r_shaft  = 0.044f;
    const float r_collar = 0.062f;
    const float r_cap    = 0.052f;
    float h = fmaxf(0.06f, z_top - z_bot);
    float z_collar_top = z_bot + h * 0.24f;
    float z_cap_bot    = z_top - h * 0.16f;
    int k;

    for (k = 0; k < POST_SIDES; ++k) {
        float a0 = (float)k * (TAU_F / (float)POST_SIDES);
        float a1 = (float)(k + 1) * (TAU_F / (float)POST_SIDES);
        float am = 0.5f * (a0 + a1);
        float c0 = cosf(a0), s0 = sinf(a0);
        float c1 = cosf(a1), s1 = sinf(a1);
        Vec3 n_out = {cosf(am), sinf(am), 0.0f};
        Vec3 n_up  = {0.0f, 0.0f, 1.0f};

        /* 1. Brushed-chrome / dark gunmetal vertical post shaft */
        mb_add_quad(mb,
                    (Vec3){px + c0 * r_shaft, py + s0 * r_shaft, z_top},
                    (Vec3){px + c1 * r_shaft, py + s1 * r_shaft, z_top},
                    (Vec3){px + c1 * r_shaft, py + s1 * r_shaft, z_bot},
                    (Vec3){px + c0 * r_shaft, py + s0 * r_shaft, z_bot},
                    n_out, 0.0f, 0.0f, 1.0f, 0.0f,
                    0.45f, 0.52f, 0.62f, 6.0f);

        /* 2. Glowing arcade-gold base collar side + top bevel rim */
        mb_add_quad(mb,
                    (Vec3){px + c0 * r_collar, py + s0 * r_collar, z_collar_top},
                    (Vec3){px + c1 * r_collar, py + s1 * r_collar, z_collar_top},
                    (Vec3){px + c1 * r_collar, py + s1 * r_collar, z_bot},
                    (Vec3){px + c0 * r_collar, py + s0 * r_collar, z_bot},
                    n_out, 0.0f, 0.0f, 1.0f, 1.0f,
                    0.95f, 0.64f, 0.10f, 9.0f);
        mb_add_quad(mb,
                    (Vec3){px + c0 * r_shaft,  py + s0 * r_shaft,  z_collar_top},
                    (Vec3){px + c1 * r_shaft,  py + s1 * r_shaft,  z_collar_top},
                    (Vec3){px + c1 * r_collar, py + s1 * r_collar, z_collar_top},
                    (Vec3){px + c0 * r_collar, py + s0 * r_collar, z_collar_top},
                    n_up, 0.0f, 0.0f, 1.0f, 1.0f,
                    1.15f, 0.78f, 0.14f, 9.0f);

        /* 3. Crimson-red / chrome crown collar + top cap */
        mb_add_quad(mb,
                    (Vec3){px + c0 * r_cap, py + s0 * r_cap, z_top},
                    (Vec3){px + c1 * r_cap, py + s1 * r_cap, z_top},
                    (Vec3){px + c1 * r_cap, py + s1 * r_cap, z_cap_bot},
                    (Vec3){px + c0 * r_cap, py + s0 * r_cap, z_cap_bot},
                    n_out, 0.25f, 0.5f, 0.25f, 0.5f,
                    0.92f, 0.05f, 0.08f, 4.0f);
        mb_add_quad(mb,
                    (Vec3){px,               py,               z_top},
                    (Vec3){px + c0 * r_cap,  py + s0 * r_cap,  z_top},
                    (Vec3){px + c1 * r_cap,  py + s1 * r_cap,  z_top},
                    (Vec3){px,               py,               z_top},
                    n_up, 0.25f, 0.5f, 0.25f, 0.5f,
                    0.92f, 0.05f, 0.08f, 4.0f);
    }
}

static void mb_add_explicit_wall_tubular_bar(MeshBuilder *mb,
                                             const NativeCourseAsset *asset,
                                             const NativeCourseWall *wall,
                                             size_t wall_index)
{
    /*
     * Sloped-deck base heights for the 10 Practice proxy bars
     * (ROM scripts 0x1DA22..0x1DAFA). Rail orientation is derived from the
     * wall's authored axis (matching arcade_wall_box_axes()), and the paired
     * collision box (asset->extension->wall_collision_boxes[wall_index])
     * supplies only the transverse centerline and longitudinal endpoint
     * insets. Practice deck heights are stored as spatial min/max-axis
     * heights and swapped when the wall's authored endpoints are reversed.
     */
    static const struct {
        int32_t wmin_x_q, wmin_y_q, wmax_x_q, wmax_y_q;
        float z_bot_min, z_bot_max;
    } practice_bar_z_bot[10] = {
        {1536,  768, 1536, 1024,  0.0000f, -0.1875f}, /* Bar 0: 0x1DA22 (0x1A) */
        { 768, 1536, 1024, 1536,  0.0000f, -0.1875f}, /* Bar 1: 0x1DA3A (0x1B) */
        {1536, 1056, 1792, 1056, -0.1875f, -0.3750f}, /* Bar 2: 0x1DA52 (0x1C) */
        {1056, 1536, 1056, 1792, -0.1875f, -0.3750f}, /* Bar 3: 0x1DA6A (0x1D) */
        {1536, 1536, 1792, 1536, -0.3750f, -0.5625f}, /* Bar 4: 0x1DA82 (0x1B) */
        {1536, 1536, 1536, 1792, -0.3750f, -0.5625f}, /* Bar 5: 0x1DA9A (0x1A) */
        {1920, 1536, 2176, 1536, -0.5625f, -0.7500f}, /* Bar 6: 0x1DAB2 (0x1B) */
        {1536, 1920, 1536, 2176, -0.5625f, -0.7500f}, /* Bar 7: 0x1DACA (0x1A) */
        {3328, 2368, 3328, 3008, -1.1250f, -1.1250f}, /* Bar 8: 0x1DAE2 (0x1F) */
        {2304, 3264, 3072, 3264, -1.1250f, -1.1250f}, /* Bar 9: 0x1DAFA (0x1E) */
    };
    enum { TUBE_SIDES = 8 };
    float x0 = native_course_q_to_float(wall->x0_q);
    float y0 = native_course_q_to_float(wall->y0_q);
    float x1 = native_course_q_to_float(wall->x1_q);
    float y1 = native_course_q_to_float(wall->y1_q);
    float z_bot0 = native_course_q_to_float(wall->bottom0_q);
    float z_bot1 = native_course_q_to_float(wall->bottom1_q);
    float z_top0 = native_course_q_to_float(wall->top0_q);
    float z_top1 = native_course_q_to_float(wall->top1_q);
    float h0 = fmaxf(0.08f, z_top0 - z_bot0);
    float h1 = fmaxf(0.08f, z_top1 - z_bot1);
    bool along_x = (wall->y0_q == wall->y1_q)
                       ? true
                       : ((wall->x0_q == wall->x1_q)
                              ? false
                              : (fabsf(x1 - x0) >= fabsf(y1 - y0)));
    bool asc = along_x ? (wall->x0_q <= wall->x1_q)
                       : (wall->y0_q <= wall->y1_q);
    float dx, dy, len, nx, ny;
    float z_mid0, z_mid1, r_tube;
    uint32_t v_start = mb->vcount;
    int k;

    if (asset != NULL && asset->extension != NULL &&
        asset->extension->wall_collision_boxes != NULL &&
        wall_index < asset->extension->wall_collision_box_count) {
        const NativeCourseWallCollisionBox *cbox =
            &asset->extension->wall_collision_boxes[wall_index];
        float min_x = native_course_q_to_float(cbox->min_x_q);
        float min_y = native_course_q_to_float(cbox->min_y_q);
        float max_x = native_course_q_to_float(cbox->max_x_q);
        float max_y = native_course_q_to_float(cbox->max_y_q);
        float span_x = max_x - min_x;
        float span_y = max_y - min_y;
        if (along_x) {
            float cy = 0.5f * (min_y + max_y);
            float r_half = fminf(0.5f * span_y, 0.25f * span_x);
            x0 = asc ? (min_x + r_half) : (max_x - r_half);
            y0 = cy;
            x1 = asc ? (max_x - r_half) : (min_x + r_half);
            y1 = cy;
        } else {
            float cx = 0.5f * (min_x + max_x);
            float r_half = fminf(0.5f * span_x, 0.25f * span_y);
            x0 = cx;
            y0 = asc ? (min_y + r_half) : (max_y - r_half);
            x1 = cx;
            y1 = asc ? (max_y - r_half) : (min_y + r_half);
        }
    }
    if (asset != NULL && asset->course_id == NATIVE_COURSE_ID_PRACTICE) {
        int32_t wmin_x_q = wall->x0_q < wall->x1_q ? wall->x0_q : wall->x1_q;
        int32_t wmin_y_q = wall->y0_q < wall->y1_q ? wall->y0_q : wall->y1_q;
        int32_t wmax_x_q = wall->x0_q > wall->x1_q ? wall->x0_q : wall->x1_q;
        int32_t wmax_y_q = wall->y0_q > wall->y1_q ? wall->y0_q : wall->y1_q;
        size_t pb;
        for (pb = 0; pb < 10u; ++pb) {
            if (wmin_x_q == practice_bar_z_bot[pb].wmin_x_q &&
                wmin_y_q == practice_bar_z_bot[pb].wmin_y_q &&
                wmax_x_q == practice_bar_z_bot[pb].wmax_x_q &&
                wmax_y_q == practice_bar_z_bot[pb].wmax_y_q) {
                z_bot0 = asc ? practice_bar_z_bot[pb].z_bot_min
                             : practice_bar_z_bot[pb].z_bot_max;
                z_bot1 = asc ? practice_bar_z_bot[pb].z_bot_max
                             : practice_bar_z_bot[pb].z_bot_min;
                z_top0 = z_bot0 + h0;
                z_top1 = z_bot1 + h1;
                break;
            }
        }
    }

    dx = x1 - x0;
    dy = y1 - y0;
    len = hypotf(dx, dy);
    if (len <= 1e-4f) return;
    nx = -dy / len;
    ny =  dx / len;

    /* 1. Two vertical brushed-chrome end posts with gold base collars */
    mb_add_bar_end_post(mb, x0, y0, z_bot0, z_top0);
    mb_add_bar_end_post(mb, x1, y1, z_bot1, z_top1);

    /* 2. Elevated 8-sided crimson-red neon / chrome horizontal tubular rail */
    z_mid0 = z_bot0 + h0 * 0.66f;
    z_mid1 = z_bot1 + h1 * 0.66f;
    r_tube = fminf(0.052f, 0.21f * fminf(h0, h1));
    for (k = 0; k < TUBE_SIDES; ++k) {
        float a0 = (float)k * (TAU_F / (float)TUBE_SIDES);
        float a1 = (float)(k + 1) * (TAU_F / (float)TUBE_SIDES);
        float am = 0.5f * (a0 + a1);
        float c0 = cosf(a0), s0 = sinf(a0);
        float c1 = cosf(a1), s1 = sinf(a1);
        float cm = cosf(am), sm = sinf(am);
        Vec3 p00 = {x0 + nx * c0 * r_tube, y0 + ny * c0 * r_tube, z_mid0 + s0 * r_tube};
        Vec3 p10 = {x1 + nx * c0 * r_tube, y1 + ny * c0 * r_tube, z_mid1 + s0 * r_tube};
        Vec3 p11 = {x1 + nx * c1 * r_tube, y1 + ny * c1 * r_tube, z_mid1 + s1 * r_tube};
        Vec3 p01 = {x0 + nx * c1 * r_tube, y0 + ny * c1 * r_tube, z_mid0 + s1 * r_tube};
        Vec3 n_tube = {nx * cm, ny * cm, sm};
        mb_add_quad(mb, p00, p10, p11, p01, n_tube,
                    0.05f, 0.5f, len + 0.05f, 0.5f,
                    0.92f, 0.05f, 0.08f, 4.0f);
    }

    if (mb->probe != NULL && mb->vcount > v_start) {
        uint32_t slot = mb->probe->explicit_wall_count++;
        if (slot < 10u) {
            float min_x = mb->verts[v_start].x;
            float min_y = mb->verts[v_start].y;
            float min_z = mb->verts[v_start].z;
            float max_x = min_x;
            float max_y = min_y;
            float max_z = min_z;
            uint32_t vi;
            for (vi = v_start + 1u; vi < mb->vcount; ++vi) {
                const CourseVertex *v = &mb->verts[vi];
                if (v->x < min_x) min_x = v->x;
                if (v->y < min_y) min_y = v->y;
                if (v->z < min_z) min_z = v->z;
                if (v->x > max_x) max_x = v->x;
                if (v->y > max_y) max_y = v->y;
                if (v->z > max_z) max_z = v->z;
            }
            mb->probe->explicit_wall_endpoints[slot][0] = x0;
            mb->probe->explicit_wall_endpoints[slot][1] = y0;
            mb->probe->explicit_wall_endpoints[slot][2] = z_bot0;
            mb->probe->explicit_wall_endpoints[slot][3] = x1;
            mb->probe->explicit_wall_endpoints[slot][4] = y1;
            mb->probe->explicit_wall_endpoints[slot][5] = z_bot1;
            mb->probe->explicit_wall_aabb_min[slot][0] = min_x;
            mb->probe->explicit_wall_aabb_min[slot][1] = min_y;
            mb->probe->explicit_wall_aabb_min[slot][2] = min_z;
            mb->probe->explicit_wall_aabb_max[slot][0] = max_x;
            mb->probe->explicit_wall_aabb_max[slot][1] = max_y;
            mb->probe->explicit_wall_aabb_max[slot][2] = max_z;
        }
    }
}

static bool course_patch_cell_has_rail_edge(
    const NativeCourseAsset *asset, const NativeCoursePatch *patch,
    const NativeCourseCornerOverlay *overlay, bool patch_has_rail_flags,
    int col, int row, int dir, Vec3 *out_a, Vec3 *out_b)
{
    static const int dc[4] = { 0,  1,  0, -1};
    static const int dr[4] = {-1,  0,  1,  0};
    static const int opp[4] = {2,  3,  0,  1};
    static const int c_a[4] = {0,  1,  3,  2};
    static const int c_b[4] = {1,  3,  2,  0};
    static const uint16_t rail_bits[4] = {
        NATIVE_COURSE_CELL_RAIL_SOUTH,
        NATIVE_COURSE_CELL_RAIL_EAST,
        NATIVE_COURSE_CELL_RAIL_NORTH,
        NATIVE_COURSE_CELL_RAIL_WEST,
    };
    Vec3 base_c[4], top_c[4];
    const NativeCourseCell *cell = NULL;
    const NativeCourseType *type = NULL;
    uint8_t render_mask;
    bool is_wall_col;
    bool neighbor_shared = false;
    int ncol, nrow;

    if (col < 0 || row < 0 || (uint32_t)col >= patch->columns ||
        (uint32_t)row >= patch->rows) {
        return false;
    }
    if (!course_patch_cell_corners(asset, patch, overlay,
                                     (uint32_t)col, (uint32_t)row,
                                     base_c, top_c, &cell, &type)) {
        return false;
    }
    render_mask = native_course_effective_render_mask_with_overlay(
        asset, patch, (uint32_t)row * (uint32_t)patch->columns + (uint32_t)col,
        overlay);
    if (!course_cell_has_cardinal_edge(cell, render_mask, dir)) {
        return false;
    }
    is_wall_col = (type->flags & NATIVE_COURSE_TYPE_WALL_COLUMN) != 0 &&
                  type->wall_height_q > 0;
    ncol = col + dc[dir];
    nrow = row + dr[dir];
    if (ncol >= 0 && ncol < (int)patch->columns &&
        nrow >= 0 && nrow < (int)patch->rows) {
        Vec3 n_base[4], n_top[4];
        const NativeCourseCell *n_cell = NULL;
        const NativeCourseType *n_type = NULL;
        if (course_patch_cell_corners(asset, patch, overlay,
                                      (uint32_t)ncol, (uint32_t)nrow,
                                      n_base, n_top, &n_cell, &n_type) &&
            course_cell_has_cardinal_edge(
                n_cell,
                native_course_effective_render_mask_with_overlay(
                    asset, patch,
                    (uint32_t)nrow * (uint32_t)patch->columns + (uint32_t)ncol,
                    overlay),
                opp[dir])) {
            neighbor_shared = true;
        }
    }
    if ((cell->flags & rail_bits[dir]) == 0 &&
        (neighbor_shared || patch_has_rail_flags || is_wall_col)) {
        return false;
    }
    if (out_a != NULL) *out_a = base_c[c_a[dir]];
    if (out_b != NULL) *out_b = base_c[c_b[dir]];
    return true;
}

static void mb_build_native_course_asset(MeshBuilder *mb,
                                         const NativeLevel *level,
                                         const NativeCourseAsset *asset,
                                         const NativeCourseCornerOverlay *overlay)
{
    const bool arcade_race_mesh = (level != NULL && level->has_arcade_race);
    NativeCourseFaceIterator it;
    NativeCourseFace face;
    size_t p_idx, a_idx, i;

    /* 1. Emit canonical Top, Underside, and Explicit Wall faces from the shared iterator */
    native_course_face_iterator_init(&it);
    while (native_course_face_next_with_overlay(asset, overlay, &it, &face)) {
        const NativeCoursePatch *patch = course_find_patch_by_id(asset, face.ref.patch_id);
        const NativeCourseType *type = course_find_type_by_id(asset, face.type_id);
        Vec3 p0 = {
            native_course_q_to_float(face.vertices_q[0].x),
            native_course_q_to_float(face.vertices_q[0].y),
            native_course_q_to_float(face.vertices_q[0].z),
        };
        Vec3 p1 = {
            native_course_q_to_float(face.vertices_q[1].x),
            native_course_q_to_float(face.vertices_q[1].y),
            native_course_q_to_float(face.vertices_q[1].z),
        };
        Vec3 p2 = {
            native_course_q_to_float(face.vertices_q[2].x),
            native_course_q_to_float(face.vertices_q[2].y),
            native_course_q_to_float(face.vertices_q[2].z),
        };
        Vec3 n = tri_normal_vec3(p0, p1, p2);
        float r, g, b, mat;

        course_style_linear_rgb(type, patch, face.region_id, &r, &g, &b, &mat);

        if ((face.ref.face_kind == NATIVE_COURSE_FACE_TOP ||
             face.ref.face_kind == NATIVE_COURSE_FACE_UNDERSIDE) &&
            !native_course_face_is_visible_with_overlay(
                asset, overlay, face.ref)) {
            continue;
        }
        if (face.ref.face_kind == NATIVE_COURSE_FACE_TOP) {
            Vec3 n0 = course_smooth_vertex_normal(asset, patch, overlay, p0, n);
            Vec3 n1 = course_smooth_vertex_normal(asset, patch, overlay, p1, n);
            Vec3 n2 = course_smooth_vertex_normal(asset, patch, overlay, p2, n);
            mb_add_smooth_tri(mb, p0, p1, p2, n0, n1, n2,
                              p0.x, p0.y, p1.x, p1.y, p2.x, p2.y,
                              r, g, b, mat);
        } else if (face.ref.face_kind == NATIVE_COURSE_FACE_UNDERSIDE) {
            mb_add_tri(mb, p0, p1, p2, n,
                       0.1f, 3.2f, 0.9f, 3.2f, 0.5f, 3.6f,
                       r, g, b, 6.0f);
        } else if (face.ref.face_kind == NATIVE_COURSE_FACE_EXPLICIT_WALL) {
            if (face.ref.subindex == 0) {
                size_t wall_index = 0;
                const NativeCourseWall *wall =
                    course_find_wall_by_id(asset, face.ref.cell_index,
                                           &wall_index);
                if (wall != NULL) {
                    mb_add_explicit_wall_tubular_bar(mb, asset, wall,
                                                     wall_index);
                }
            }
        }
    }

    /* 2. Derive per-patch Wall-Column risers, Bridge Fascias, 5-Band Hulls, Tapered Hulls & Tron Rails */
    for (p_idx = 0; p_idx < asset->patch_count; ++p_idx) {
        const NativeCoursePatch *patch = &asset->patches[p_idx];
        bool is_bridge = (patch->flags & NATIVE_COURSE_PATCH_SOLID_UNDERSIDE) != 0 &&
                         patch->deck_thickness_q > 0;
        bool no_fascia = (patch->flags & NATIVE_COURSE_PATCH_NO_FASCIA) != 0;
        bool needs_authored_fascia =
            native_course_patch_requires_authored_fascia(asset, patch);
        float deck_thick = is_bridge ? native_course_q_to_float(patch->deck_thickness_q) : 3.0f;
        bool patch_has_rail_flags = false;
        float min_x = 1e9f, min_y = 1e9f, min_z = 1e9f, max_x = -1e9f, max_y = -1e9f, sum_z = 0.0f;
        uint32_t active_cells = 0;
        uint32_t row, col;

        for (i = 0; i < patch->cell_count; ++i) {
            if ((uint64_t)patch->cell_offset + i < asset->cell_count) {
                uint16_t cf = asset->cells[patch->cell_offset + i].flags;
                if ((cf & (NATIVE_COURSE_CELL_RAIL_WEST | NATIVE_COURSE_CELL_RAIL_EAST |
                           NATIVE_COURSE_CELL_RAIL_SOUTH | NATIVE_COURSE_CELL_RAIL_NORTH)) != 0) {
                    patch_has_rail_flags = true;
                    break;
                }
            }
        }

        for (row = 0; row < patch->rows; ++row) {
            for (col = 0; col < patch->columns; ++col) {
                Vec3 base_c[4], top_c[4];
                const NativeCourseCell *cell = NULL;
                const NativeCourseType *type = NULL;
                float r, g, b, mat;
                bool is_wall_col;
                bool step_eval_valid = false;
                NativeCourseTerrainStepEval step_eval;
                uint8_t render_mask;
                int dir;

                if (!course_patch_cell_corners(asset, patch, overlay, col, row,
                                               base_c, top_c, &cell, &type)) {
                    continue;
                }
                render_mask = native_course_effective_render_mask_with_overlay(
                    asset, patch, row * (uint32_t)patch->columns + col,
                    overlay);
                if (render_mask == 0) continue;
                course_style_linear_rgb(type, patch, cell->region_id, &r, &g, &b, &mat);
                is_wall_col = (type->flags & NATIVE_COURSE_TYPE_WALL_COLUMN) != 0 &&
                              type->wall_height_q > 0;
                if (!is_wall_col &&
                    (asset->required_features &
                     NATIVE_COURSE_FEATURE_ARCADE_TERRAIN_STEPS) != 0) {
                    int32_t sample_x_sub8 = (int32_t)col * 8;
                    int32_t sample_y_sub8 = (int32_t)row * 8;
                    step_eval_valid = native_course_terrain_step_eval(
                        asset, overlay, sample_x_sub8, sample_y_sub8,
                        sample_x_sub8, sample_y_sub8, 0, &step_eval);
                }

                if (base_c[0].x < min_x) min_x = base_c[0].x;
                if (base_c[0].y < min_y) min_y = base_c[0].y;
                if (base_c[3].x > max_x) max_x = base_c[3].x;
                if (base_c[3].y > max_y) max_y = base_c[3].y;
                for (int ci = 0; ci < 4; ++ci) {
                    if (base_c[ci].z > -100.0f && base_c[ci].z < min_z) {
                        min_z = base_c[ci].z;
                    }
                }
                sum_z += 0.25f * (base_c[0].z + base_c[1].z + base_c[2].z + base_c[3].z);
                ++active_cells;

                /* Check the 4 cardinal edges: 0=South, 1=East, 2=North, 3=West */
                for (dir = 0; dir < 4; ++dir) {
                    static const int dc[4] = { 0,  1,  0, -1};
                    static const int dr[4] = {-1,  0,  1,  0};
                    static const int opp[4] = {2,  3,  0,  1};
                    static const int c_a[4] = {0,  1,  3,  2};
                    static const int c_b[4] = {1,  3,  2,  0};
                    static const int n_a[4] = {2,  0,  1,  3};
                    static const int n_b[4] = {3,  2,  0,  1};
                    static const int step_side_for_dir[4] = {
                        NATIVE_COURSE_STEP_SOUTH,
                        NATIVE_COURSE_STEP_EAST,
                        NATIVE_COURSE_STEP_NORTH,
                        NATIVE_COURSE_STEP_WEST,
                    };
                    static const float out_nx[4] = { 0.0f,  1.0f,  0.0f, -1.0f};
                    static const float out_ny[4] = {-1.0f,  0.0f,  1.0f,  0.0f};
                    static const uint16_t rail_bits[4] = {
                        NATIVE_COURSE_CELL_RAIL_SOUTH,
                        NATIVE_COURSE_CELL_RAIL_EAST,
                        NATIVE_COURSE_CELL_RAIL_NORTH,
                        NATIVE_COURSE_CELL_RAIL_WEST,
                    };
                    int ncol = (int)col + dc[dir];
                    int nrow = (int)row + dr[dir];
                    Vec3 n_base[4], n_top[4];
                    const NativeCourseCell *n_cell = NULL;
                    const NativeCourseType *n_type = NULL;
                    bool neighbor_shared = false;

                    if (!course_cell_has_cardinal_edge(cell, render_mask, dir)) {
                        continue;
                    }
                    if (ncol >= 0 && ncol < (int)patch->columns &&
                        nrow >= 0 && nrow < (int)patch->rows &&
                        course_patch_cell_corners(asset, patch, overlay,
                                                  (uint32_t)ncol, (uint32_t)nrow,
                                                  n_base, n_top, &n_cell, &n_type) &&
                        course_cell_has_cardinal_edge(
                            n_cell,
                            native_course_effective_render_mask_with_overlay(
                                asset, patch,
                                (uint32_t)nrow * (uint32_t)patch->columns +
                                    (uint32_t)ncol, overlay),
                            opp[dir])) {
                        neighbor_shared = true;
                    }

                    /* Wall-column vertical side prism riser or terrain step-down riser */
                    if (is_wall_col) {
                        float bot_a = neighbor_shared ? fminf(top_c[c_a[dir]].z, n_top[n_a[dir]].z) : base_c[c_a[dir]].z;
                        float bot_b = neighbor_shared ? fminf(top_c[c_b[dir]].z, n_top[n_b[dir]].z) : base_c[c_b[dir]].z;
                        if (top_c[c_a[dir]].z > bot_a + 0.02f || top_c[c_b[dir]].z > bot_b + 0.02f) {
                            Vec3 n_side = {out_nx[dir], out_ny[dir], 0.0f};
                            mb_add_quad(mb,
                                        top_c[c_a[dir]], top_c[c_b[dir]],
                                        (Vec3){top_c[c_b[dir]].x, top_c[c_b[dir]].y, bot_b},
                                        (Vec3){top_c[c_a[dir]].x, top_c[c_a[dir]].y, bot_a},
                                        n_side, 0.0f, 0.2f, 1.0f, 1.2f, r, g, b, 6.0f);
                            mb_add_edge_rail_segment(mb, top_c[c_a[dir]], top_c[c_b[dir]],
                                                     out_nx[dir], out_ny[dir], r, g, b);
                        }
                    } else if (neighbor_shared && step_eval_valid &&
                               step_eval.edge_flag[step_side_for_dir[dir]] >= 3u) {
                        float bot_a = n_top[n_a[dir]].z;
                        float bot_b = n_top[n_b[dir]].z;
                        Vec3 n_side = {out_nx[dir], out_ny[dir], 0.0f};
                        mb_add_quad(mb,
                                    top_c[c_a[dir]], top_c[c_b[dir]],
                                    (Vec3){top_c[c_b[dir]].x, top_c[c_b[dir]].y, bot_b},
                                    (Vec3){top_c[c_a[dir]].x, top_c[c_a[dir]].y, bot_a},
                                    n_side, 0.0f, 0.2f, 1.0f, 1.2f, r, g, b, 6.0f);
                        if (mb->probe != NULL) {
                            ++mb->probe->terrain_step_riser_count;
                        }
                    } else if (neighbor_shared &&
                               (asset->required_features &
                                NATIVE_COURSE_FEATURE_TERRAIN_RISERS) != 0) {
                        NativeCourseFace riser_face;
                        if (native_course_terrain_riser_face_with_overlay(
                                asset, overlay, patch->id,
                                row * (uint32_t)patch->columns + col,
                                (uint16_t)(dir * 2), &riser_face)) {
                            float bot_a = n_top[n_a[dir]].z;
                            float bot_b = n_top[n_b[dir]].z;
                            Vec3 n_side = {out_nx[dir], out_ny[dir], 0.0f};
                            mb_add_quad(mb,
                                        top_c[c_a[dir]], top_c[c_b[dir]],
                                        (Vec3){top_c[c_b[dir]].x, top_c[c_b[dir]].y, bot_b},
                                        (Vec3){top_c[c_a[dir]].x, top_c[c_a[dir]].y, bot_a},
                                        n_side, 0.0f, 0.2f, 1.0f, 1.2f, r, g, b, 6.0f);
                            if (!arcade_race_mesh) {
                                mb_add_edge_rail_segment(mb, top_c[c_a[dir]], top_c[c_b[dir]],
                                                         out_nx[dir], out_ny[dir], r, g, b);
                            }
                        }
                    }

                    /* Explicit rail flag or exposed outer edge rail + fascia/hull */
                    if ((cell->flags & rail_bits[dir]) != 0 ||
                        (!neighbor_shared && !patch_has_rail_flags && !is_wall_col)) {
                        if (arcade_race_mesh) {
                            int prev_dir = (dir + 3) & 3;
                            int next_dir = (dir + 1) & 3;
                            Vec3 n_a_pt = {0}, n_b_pt = {0};
                            int miter_a = 0, miter_b = 0;
                            bool cap_a = true, cap_b = true;

                            if (course_patch_cell_has_rail_edge(
                                    asset, patch, overlay, patch_has_rail_flags,
                                    (int)col, (int)row, prev_dir, &n_a_pt, &n_b_pt)) {
                                miter_a = -1;
                                cap_a = false;
                            } else if (course_patch_cell_has_rail_edge(
                                           asset, patch, overlay, patch_has_rail_flags,
                                           (int)col + dc[dir] + dc[prev_dir],
                                           (int)row + dr[dir] + dr[prev_dir],
                                           next_dir, &n_a_pt, &n_b_pt) &&
                                       fabsf(n_b_pt.z - base_c[c_a[dir]].z) <= 0.02f) {
                                miter_a = 1;
                                cap_a = false;
                            } else if (course_patch_cell_has_rail_edge(
                                           asset, patch, overlay, patch_has_rail_flags,
                                           (int)col + dc[prev_dir],
                                           (int)row + dr[prev_dir],
                                           dir, &n_a_pt, &n_b_pt) &&
                                       fabsf(n_b_pt.z - base_c[c_a[dir]].z) <= 0.02f) {
                                miter_a = 0;
                                cap_a = false;
                            }

                            if (course_patch_cell_has_rail_edge(
                                    asset, patch, overlay, patch_has_rail_flags,
                                    (int)col, (int)row, next_dir, &n_a_pt, &n_b_pt)) {
                                miter_b = 1;
                                cap_b = false;
                            } else if (course_patch_cell_has_rail_edge(
                                           asset, patch, overlay, patch_has_rail_flags,
                                           (int)col + dc[dir] + dc[next_dir],
                                           (int)row + dr[dir] + dr[next_dir],
                                           prev_dir, &n_a_pt, &n_b_pt) &&
                                       fabsf(n_a_pt.z - base_c[c_b[dir]].z) <= 0.02f) {
                                miter_b = -1;
                                cap_b = false;
                            } else if (course_patch_cell_has_rail_edge(
                                           asset, patch, overlay, patch_has_rail_flags,
                                           (int)col + dc[next_dir],
                                           (int)row + dr[next_dir],
                                           dir, &n_a_pt, &n_b_pt) &&
                                       fabsf(n_a_pt.z - base_c[c_b[dir]].z) <= 0.02f) {
                                miter_b = 0;
                                cap_b = false;
                            }

                            mb_add_mitered_edge_rail_segment(
                                mb, base_c[c_a[dir]], base_c[c_b[dir]],
                                out_nx[dir], out_ny[dir], miter_a, miter_b,
                                cap_a, cap_b, r, g, b);
                        } else {
                            mb_add_edge_rail_segment(mb, base_c[c_a[dir]], base_c[c_b[dir]],
                                                     out_nx[dir], out_ny[dir], r, g, b);
                        }
                    }
                    if (!neighbor_shared && !no_fascia &&
                        !needs_authored_fascia) {
                        mb_add_edge_hull_segment(mb, base_c[c_a[dir]], base_c[c_b[dir]],
                                                 out_nx[dir], out_ny[dir], deck_thick,
                                                 is_bridge, arcade_race_mesh, r, g, b);
                    }
                }

                /* Half-cell diagonal boundary in the visible topology. */
                if (!needs_authored_fascia &&
                    (render_mask == 1u || render_mask == 2u)) {
                    Vec3 da, db;
                    float dx, dy, len, nx, ny;
                    if (cell->diagonal == 0) {
                        /* Diagonal connects corners 0 and 3 */
                        if ((render_mask & 1u) != 0) {
                            /* Sub 0 (0,1,3) kept -> outward points toward corner 2 (-X, +Y) */
                            da = top_c[3]; db = top_c[0];
                        } else {
                            /* Sub 1 (0,3,2) kept -> outward points toward corner 1 (+X, -Y) */
                            da = top_c[0]; db = top_c[3];
                        }
                    } else {
                        /* Diagonal connects corners 1 and 2 */
                        if ((render_mask & 1u) != 0) {
                            /* Sub 0 (0,1,2) kept -> outward points toward corner 3 (+X, +Y) */
                            da = top_c[1]; db = top_c[2];
                        } else {
                            /* Sub 1 (1,3,2) kept -> outward points toward corner 0 (-X, -Y) */
                            da = top_c[2]; db = top_c[1];
                        }
                    }
                    dx = db.x - da.x;
                    dy = db.y - da.y;
                    len = hypotf(dx, dy);
                    if (len > 1e-4f) {
                        nx = dy / len;
                        ny = -dx / len;
                        if (!patch_has_rail_flags ||
                            (cell->flags & (NATIVE_COURSE_CELL_RAIL_WEST | NATIVE_COURSE_CELL_RAIL_EAST |
                                            NATIVE_COURSE_CELL_RAIL_SOUTH | NATIVE_COURSE_CELL_RAIL_NORTH)) != 0) {
                            if (arcade_race_mesh) {
                                mb_add_mitered_edge_rail_segment(
                                    mb, da, db, nx, ny, 0, 0, true, true, r, g, b);
                            } else {
                                mb_add_edge_rail_segment(mb, da, db, nx, ny, r, g, b);
                            }
                        }
                        if (!no_fascia) {
                            mb_add_edge_hull_segment(mb, da, db, nx, ny, deck_thick,
                                                     is_bridge, arcade_race_mesh, r, g, b);
                        }
                    }
                }
            }
        }

        /* Sleek Tapered Floating WipEout Underside Hull + Thruster Core beneath main patches */
        if (active_cells > 0 && !no_fascia && !is_bridge &&
            !needs_authored_fascia) {
            CourseSurface proxy;
            float r, g, b, mat;
            memset(&proxy, 0, sizeof(proxy));
            proxy.x0 = min_x;
            proxy.y0 = min_y;
            proxy.x1 = max_x;
            proxy.y1 = max_y;
            proxy.z = (arcade_race_mesh && min_z < 1e8f)
                          ? min_z
                          : (sum_z / (float)active_cells);
            course_style_linear_rgb(NULL, patch, 1u, &r, &g, &b, &mat);
            mb_add_tapered_hull(mb, &proxy, r, g, b);
        }
    }

    /* 3. Render active Bumper anchors from NativeCourseAsset (plus legacy level->bumpers if any) */
    for (a_idx = 0; a_idx < asset->anchor_count; ++a_idx) {
        const NativeCourseAnchor *anchor = &asset->anchors[a_idx];
        if ((anchor->flags & NATIVE_COURSE_ANCHOR_INACTIVE) != 0) continue;
        if (anchor->kind == NATIVE_COURSE_ANCHOR_BUMPER) {
            Bumper b_proxy;
            b_proxy.x = native_course_q_to_float(anchor->x_q);
            b_proxy.y = native_course_q_to_float(anchor->y_q);
            b_proxy.radius = anchor->parameters[0] > 0
                                 ? native_course_q_to_float(anchor->parameters[0])
                                 : 0.65f;
            b_proxy.color = (Rgb){255, 42, 68};
            mb_add_bumper_mesh_at_z(mb, &b_proxy, native_course_q_to_float(anchor->z_q));
        }
    }
    if (level != NULL) {
        for (i = 0; i < level->bumper_count; ++i) {
            mb_add_bumper_mesh(mb, level, &level->bumpers[i]);
        }
    }
}

/* Optional synthetic NativeCourseAsset v1 visual verification scene (MARBLE_COURSE_DEMO=1) */
static const NativeCourseAsset *get_demo_course_asset(void)
{
    enum {
        P0_COLS = 44, P0_ROWS = 36,
        P0_HCOUNT = (P0_COLS + 1) * (P0_ROWS + 1),
        P0_CCOUNT = P0_COLS * P0_ROWS,
        P1_COLS = 8,  P1_ROWS = 28,
        P1_HCOUNT = (P1_COLS + 1) * (P1_ROWS + 1),
        P1_CCOUNT = P1_COLS * P1_ROWS,
    };
    static bool initialized = false;
    static NativeCourseType types[7];
    static NativeCoursePatch patches[2];
    static int16_t heights[P0_HCOUNT + P1_HCOUNT];
    static NativeCourseCell cells[P0_CCOUNT + P1_CCOUNT];
    static NativeCourseWall walls[1];
    static NativeCourseAnchor anchors[1];
    static NativeCourseAsset asset;

    if (!initialized) {
        uint32_t r, c;
        memset(&types, 0, sizeof(types));
        types[0] = (NativeCourseType){0, 0, 0, 0, 0};
        types[1] = (NativeCourseType){1, 0, 1, 0, NATIVE_COURSE_TYPE_RENDER_TOP | NATIVE_COURSE_TYPE_TOP_COLLISION};
        types[2] = (NativeCourseType){2, 1, 2, 0, NATIVE_COURSE_TYPE_RENDER_TOP | NATIVE_COURSE_TYPE_TOP_COLLISION};
        types[3] = (NativeCourseType){3, 4, 3, 0, NATIVE_COURSE_TYPE_RENDER_TOP | NATIVE_COURSE_TYPE_TOP_COLLISION | NATIVE_COURSE_TYPE_LETHAL_ACID};
        types[4] = (NativeCourseType){4, 3, 4, 192, NATIVE_COURSE_TYPE_RENDER_TOP | NATIVE_COURSE_TYPE_TOP_COLLISION | NATIVE_COURSE_TYPE_WALL_COLUMN | NATIVE_COURSE_TYPE_WALL_COLLISION};
        types[5] = (NativeCourseType){5, 5, 9, 0, NATIVE_COURSE_TYPE_RENDER_TOP | NATIVE_COURSE_TYPE_TOP_COLLISION | NATIVE_COURSE_TYPE_GOAL};
        types[6] = (NativeCourseType){6, 3, 3, 0, NATIVE_COURSE_TYPE_RENDER_TOP | NATIVE_COURSE_TYPE_TOP_COLLISION};

        patches[0] = (NativeCoursePatch){
            .id = 10, .layer = 0, .columns = P0_COLS, .rows = P0_ROWS,
            .cell_size_q = 64, .deck_thickness_q = 48,
            .style_id = 1, .flags = 0,
            .origin_x_q = 14 * 256, .origin_y_q = 1 * 256,
            .origin_z_q = 10 * 256,
            .height_offset = 0, .height_count = P0_HCOUNT,
            .corner_height_offset = 0, .corner_height_count = 0,
            .cell_offset = 0, .cell_count = P0_CCOUNT,
        };
        patches[1] = (NativeCoursePatch){
            .id = 20, .layer = 1, .columns = P1_COLS, .rows = P1_ROWS,
            .cell_size_q = 64, .deck_thickness_q = 64,
            .style_id = 3, .flags = NATIVE_COURSE_PATCH_SOLID_UNDERSIDE,
            .origin_x_q = 18 * 256, .origin_y_q = 2 * 256,
            .origin_z_q = 12 * 256 + 128,
            .height_offset = P0_HCOUNT, .height_count = P1_HCOUNT,
            .corner_height_offset = 0, .corner_height_count = 0,
            .cell_offset = P0_CCOUNT, .cell_count = P1_CCOUNT,
        };

        /* Populate Patch 0 height field with a sweeping banked curve / funnel bowl */
        for (r = 0; r <= P0_ROWS; ++r) {
            for (c = 0; c <= P0_COLS; ++c) {
                float fx = (float)c * 0.25f;
                float fy = (float)r * 0.25f;
                float dx = fx - 5.5f;
                float dy = fy - 4.5f;
                float rad = hypotf(dx, dy);
                float bank = clamp_f((rad - 2.0f) / 3.2f, 0.0f, 1.0f);
                float z_m = bank * bank * 1.65f - 0.35f * expf(-rad * rad * 0.35f);
                heights[r * (P0_COLS + 1) + c] = (int16_t)(z_m * 256.0f);
            }
        }
        for (r = 0; r < P0_ROWS; ++r) {
            for (c = 0; c < P0_COLS; ++c) {
                uint32_t idx = r * P0_COLS + c;
                int dist_corner = (int)c + (int)r;
                NativeCourseCell cell = {1, 1, NATIVE_COURSE_CELL_CHECKPOINT_SAFE, 3, 0};
                if (dist_corner < 6 || (c > P0_COLS - 7 && r < 6 - (P0_COLS - 1 - c))) {
                    cell.type_id = 0;
                    cell.triangle_mask = 0;
                } else if (dist_corner == 6) {
                    cell.diagonal = 1;
                    cell.triangle_mask = 2;
                } else if (c > P0_COLS - 8 && r == 6 - (P0_COLS - 1 - c)) {
                    cell.diagonal = 0;
                    cell.triangle_mask = 2;
                } else if (c >= 6 && c <= 10 && r >= 14 && r <= 18) {
                    cell.type_id = 4; /* Raised wall-column prism */
                    cell.region_id = 4;
                } else if (c >= 26 && c <= 31 && r >= 8 && r <= 13) {
                    cell.type_id = 3; /* Lethal acid pool */
                    cell.region_id = 3;
                    cell.flags = 0;
                } else if (c >= 34 && c <= 40 && r >= 26 && r <= 32) {
                    cell.type_id = 5; /* Checkered goal pad */
                    cell.region_id = 9;
                } else if (hypotf((float)c * 0.25f - 5.5f, (float)r * 0.25f - 4.5f) > 3.2f) {
                    cell.type_id = 2; /* Outer banked curve region */
                    cell.region_id = 2;
                }
                cells[idx] = cell;
            }
        }

        /* Populate Patch 1 (elevated bridge overpass with gentle arch) */
        for (r = 0; r <= P1_ROWS; ++r) {
            float u = (float)r / (float)P1_ROWS;
            int16_t arch_q = (int16_t)(sinf(u * PI_F) * 140.0f);
            for (c = 0; c <= P1_COLS; ++c) {
                heights[P0_HCOUNT + r * (P1_COLS + 1) + c] = arch_q;
            }
        }
        for (r = 0; r < P1_ROWS; ++r) {
            for (c = 0; c < P1_COLS; ++c) {
                uint16_t flags = NATIVE_COURSE_CELL_CHECKPOINT_SAFE;
                if (c == 0) flags |= NATIVE_COURSE_CELL_RAIL_WEST;
                if (c + 1 == P1_COLS) flags |= NATIVE_COURSE_CELL_RAIL_EAST;
                cells[P0_CCOUNT + r * P1_COLS + c] = (NativeCourseCell){3, 6, flags, 3, 0};
            }
        }

        walls[0] = (NativeCourseWall){
            3001, 10, 4, 4, NATIVE_COURSE_WALL_TWO_SIDED | NATIVE_COURSE_WALL_COLLIDABLE, 0, 0,
            21 * 256, 5 * 256, 24 * 256, 5 * 256,
            10 * 256, 10 * 256 + 64, 11 * 256 + 64, 11 * 256 + 128,
        };
        anchors[0] = (NativeCourseAnchor){
            1001, 10, 1, NATIVE_COURSE_ANCHOR_BUMPER, 1, 0, 0, 0,
            21 * 256 + 128, 3 * 256 + 128, 10 * 256 + 32,
            {166, 0, 0, 0},
        };

        memset(&asset, 0, sizeof(asset));
        asset.magic = NATIVE_COURSE_MAGIC;
        asset.version_major = NATIVE_COURSE_VERSION_MAJOR;
        asset.version_minor = NATIVE_COURSE_VERSION_MINOR;
        asset.q_shift = NATIVE_COURSE_Q_SHIFT;
        asset.region_count = 10;
        asset.required_features = NATIVE_COURSE_SUPPORTED_FEATURES;
        asset.course_id = NATIVE_COURSE_ID_BEGINNER;
        asset.name = "DEMO COURSE V1";
        asset.name_length = 14;
        asset.bounds_min_x_q = 12 * 256;
        asset.bounds_min_y_q = 0;
        asset.bounds_min_z_q = 8 * 256;
        asset.bounds_max_x_q = 28 * 256;
        asset.bounds_max_y_q = 12 * 256;
        asset.bounds_max_z_q = 15 * 256;
        asset.types = types;
        asset.type_count = 7;
        asset.patches = patches;
        asset.patch_count = 2;
        asset.height_deltas_q = heights;
        asset.height_delta_count = P0_HCOUNT + P1_HCOUNT;
        asset.cells = cells;
        asset.cell_count = P0_CCOUNT + P1_CCOUNT;
        asset.walls = walls;
        asset.wall_count = 1;
        asset.anchors = anchors;
        asset.anchor_count = 1;
        asset.content_hash = native_course_content_hash(&asset);
        initialized = true;
    }
    return &asset;
}

/* --- Arcade-scale finish strip and flags --- */

static FinishGatePose compute_finish_gate_pose(const NativeLevel *level,
                                               const NativeCourseAsset *course,
                                               const NativeCourseCornerOverlay *overlay)
{
    float gx = (level != NULL) ? level->goal.x : 22.0f;
    float gy = (level != NULL) ? level->goal.y : 8.5f;
    float gz = (level != NULL) ? level->goal.z : 10.0f;
    float g_rad = (level != NULL && level->goal_radius > 0.1f) ? level->goal_radius : 1.15f;
    float dir_x = 0.0f;
    float dir_y = 1.0f;
    float span_half = fmaxf(g_rad * 2.15f, 2.50f);

    if (course != NULL) {
        size_t i;
        bool has_gate_anchor = false;
        bool has_route_goal = false;
        float goal_sum_x = 0.0f, goal_sum_y = 0.0f, goal_sum_z = 0.0f;
        float other_sum_x = 0.0f, other_sum_y = 0.0f;
        float goal_min_x = 1e9f, goal_max_x = -1e9f;
        float goal_min_y = 1e9f, goal_max_y = -1e9f;
        uint32_t goal_cells = 0, other_cells = 0;

        for (i = 0; i < course->anchor_count; ++i) {
            const NativeCourseAnchor *an = &course->anchors[i];
            if ((an->flags & NATIVE_COURSE_ANCHOR_INACTIVE) == 0 &&
                an->kind == NATIVE_COURSE_ANCHOR_GATE) {
                gx = native_course_q_to_float(an->x_q);
                gy = native_course_q_to_float(an->y_q);
                gz = native_course_q_to_float(an->z_q);
                if (an->parameters[0] > 0) {
                    g_rad = fmaxf(0.85f, native_course_q_to_float(an->parameters[0]));
                }
                has_gate_anchor = true;
                break;
            }
        }

        if (course->route_count > 0) {
            const NativeCourseRouteNode *last = &course->route[course->route_count - 1];
            if ((last->flags & NATIVE_COURSE_ROUTE_GOAL) != 0) {
                if (!has_gate_anchor) {
                    gx = native_course_q_to_float(last->x_q);
                    gy = native_course_q_to_float(last->y_q);
                    gz = native_course_q_to_float(last->z_q);
                    g_rad = fmaxf(0.85f, native_course_q_to_float(last->radius_q));
                }
                has_route_goal = true;
            }
        }

        for (i = 0; i < course->patch_count; ++i) {
            const NativeCoursePatch *p = &course->patches[i];
            uint32_t row, col;
            for (row = 0; row < p->rows; ++row) {
                for (col = 0; col < p->columns; ++col) {
                    Vec3 base_c[4], top_c[4];
                    const NativeCourseCell *cell = NULL;
                    const NativeCourseType *type = NULL;
                    if (!course_patch_cell_corners(course, p, overlay,
                                                   col, row,
                                                   base_c, top_c, &cell, &type)) {
                        continue;
                    }
                    if ((type->flags & NATIVE_COURSE_TYPE_GOAL) != 0) {
                        float cx = 0.5f * (top_c[0].x + top_c[3].x);
                        float cy = 0.5f * (top_c[0].y + top_c[3].y);
                        float cz = 0.25f * (top_c[0].z + top_c[1].z + top_c[2].z + top_c[3].z);
                        goal_sum_x += cx;
                        goal_sum_y += cy;
                        goal_sum_z += cz;
                        if (top_c[0].x < goal_min_x) goal_min_x = top_c[0].x;
                        if (top_c[3].x > goal_max_x) goal_max_x = top_c[3].x;
                        if (top_c[0].y < goal_min_y) goal_min_y = top_c[0].y;
                        if (top_c[3].y > goal_max_y) goal_max_y = top_c[3].y;
                        ++goal_cells;
                    } else {
                        other_sum_x += top_c[0].x;
                        other_sum_y += top_c[0].y;
                        ++other_cells;
                    }
                }
            }
        }

        if (!has_gate_anchor && !has_route_goal && goal_cells > 0) {
            gx = goal_sum_x / (float)goal_cells;
            gy = goal_sum_y / (float)goal_cells;
            gz = goal_sum_z / (float)goal_cells;
        }

        if (course->route_count >= 2) {
            const NativeCourseRouteNode *prev = &course->route[course->route_count - 2];
            float dx = gx - native_course_q_to_float(prev->x_q);
            float dy = gy - native_course_q_to_float(prev->y_q);
            if (fabsf(dx) >= fabsf(dy)) {
                dir_x = (dx >= 0.0f) ? 1.0f : -1.0f;
                dir_y = 0.0f;
            } else {
                dir_x = 0.0f;
                dir_y = (dy >= 0.0f) ? 1.0f : -1.0f;
            }
        } else if (goal_cells > 0 && other_cells > 0) {
            float dx = (goal_sum_x / (float)goal_cells) - (other_sum_x / (float)other_cells);
            float dy = (goal_sum_y / (float)goal_cells) - (other_sum_y / (float)other_cells);
            if (fabsf(dx) >= fabsf(dy)) {
                dir_x = (dx >= 0.0f) ? 1.0f : -1.0f;
                dir_y = 0.0f;
            } else {
                dir_x = 0.0f;
                dir_y = (dy >= 0.0f) ? 1.0f : -1.0f;
            }
        }

        if (goal_cells > 0) {
            float max_lat = (fabsf(dir_y) > 0.5f)
                                ? fminf(gx - goal_min_x, goal_max_x - gx) - 0.15f
                                : fminf(gy - goal_min_y, goal_max_y - gy) - 0.15f;
            span_half = clamp_f(span_half, g_rad * 1.40f, fmaxf(g_rad * 1.40f, max_lat));
        }

        if (course->course_id == NATIVE_COURSE_ID_PRACTICE &&
            course->cell_count > 100u && !has_gate_anchor) {
            /*
             * Presentation-only Practice finish gate alignment:
             * Center the GOAL banner on the chute's lateral symmetry axis
             * (y = 16.50f) and elevate its base to the flat rim-deck plane
             * (z = -1.125f) so the strip bridges the V-trough without clipping
             * the outer G and L glyphs into the sloped side walls.
             */
            gx = 19.00f;
            gy = 16.50f;
            gz = -0.740f;
            span_half = 0.88f;
        }
    } else if (level != NULL && level->surface_count > 0) {
        unsigned goal_surf_idx = 0;
        size_t i;
        float dx = 0.0f, dy = 1.0f;

        if (!native_level_height(level, gx, gy, &gz, &goal_surf_idx)) {
            for (i = 0; i < level->surface_count; ++i) {
                if (level->surfaces[i].material == SURFACE_GOAL) {
                    goal_surf_idx = (unsigned)i;
                }
            }
            gz = level->surfaces[goal_surf_idx].z;
        }

        if (goal_surf_idx > 0 && goal_surf_idx < level->surface_count) {
            const CourseSurface *s_prev = &level->surfaces[goal_surf_idx - 1];
            float prev_cx = 0.5f * (s_prev->x0 + s_prev->x1);
            float prev_cy = 0.5f * (s_prev->y0 + s_prev->y1);
            dx = gx - prev_cx;
            dy = gy - prev_cy;
        } else {
            dx = gx - level->spawn.x;
            dy = gy - level->spawn.y;
        }

        if (fabsf(dx) >= fabsf(dy)) {
            dir_x = (dx >= 0.0f) ? 1.0f : -1.0f;
            dir_y = 0.0f;
        } else {
            dir_x = 0.0f;
            dir_y = (dy >= 0.0f) ? 1.0f : -1.0f;
        }

        if (goal_surf_idx < level->surface_count) {
            const CourseSurface *s_goal = &level->surfaces[goal_surf_idx];
            float max_lat = (fabsf(dir_y) > 0.5f)
                                ? fminf(gx - s_goal->x0, s_goal->x1 - gx) - 0.55f
                                : fminf(gy - s_goal->y0, s_goal->y1 - gy) - 0.55f;
            span_half = clamp_f(span_half, g_rad * 1.55f, fmaxf(g_rad * 1.55f, max_lat));
        }
    }

    return (FinishGatePose){
        .center = {gx, gy, gz},
        .radius = g_rad,
        .dir_x = dir_x,
        .dir_y = dir_y,
        .span_half = span_half,
    };
}

static bool finish_pose_float_bits_equal(float a, float b)
{
    uint32_t a_bits, b_bits;
    memcpy(&a_bits, &a, sizeof(a_bits));
    memcpy(&b_bits, &b, sizeof(b_bits));
    return a_bits == b_bits;
}

static bool finish_pose_level_inputs_match(const HdGpuState *st,
                                           const NativeLevel *level)
{
    if (level == NULL) return st->cached_level == NULL;
    return st->cached_level == level &&
           finish_pose_float_bits_equal(st->cached_finish_level_goal.x,
                                        level->goal.x) &&
           finish_pose_float_bits_equal(st->cached_finish_level_goal.y,
                                        level->goal.y) &&
           finish_pose_float_bits_equal(st->cached_finish_level_goal.z,
                                        level->goal.z) &&
           finish_pose_float_bits_equal(st->cached_finish_level_goal_radius,
                                        level->goal_radius);
}

static uint64_t mesh_probe_hash_u32(uint64_t hash, uint32_t value)
{
    int i;
    for (i = 0; i < 4; ++i) {
        hash ^= (uint8_t)(value >> (unsigned)(i * 8));
        hash *= UINT64_C(1099511628211);
    }
    return hash;
}

static uint64_t mesh_probe_hash_float(uint64_t hash, float value)
{
    uint32_t bits;
    memcpy(&bits, &value, sizeof(bits));
    return mesh_probe_hash_u32(hash, bits);
}

static void mb_add_finish_goal_marker(MeshBuilder *mb,
                                      const FinishGatePose *pose);

static void apply_course_mesh_render_z_scale(MeshBuilder *mb)
{
    uint32_t i;
    if (mb == NULL || mb->verts == NULL) return;
    for (i = 0; i < mb->vcount; ++i) {
        if (fabsf(mb->verts[i].mat - 7.0f) < 0.1f) continue;
        mb->verts[i].z = hd_gpu_render_z(mb->verts[i].z);
    }
    if (mb->probe != NULL) {
        uint32_t walls = mb->probe->explicit_wall_count < 10u
                             ? mb->probe->explicit_wall_count
                             : 10u;
        for (i = 0; i < walls; ++i) {
            mb->probe->explicit_wall_endpoints[i][2] =
                hd_gpu_render_z(mb->probe->explicit_wall_endpoints[i][2]);
            mb->probe->explicit_wall_endpoints[i][5] =
                hd_gpu_render_z(mb->probe->explicit_wall_endpoints[i][5]);
            mb->probe->explicit_wall_aabb_min[i][2] =
                hd_gpu_render_z(mb->probe->explicit_wall_aabb_min[i][2]);
            mb->probe->explicit_wall_aabb_max[i][2] =
                hd_gpu_render_z(mb->probe->explicit_wall_aabb_max[i][2]);
        }
    }
}

bool hd_gpu_probe_course_mesh(const RenderView *view,
                              HdGpuCourseMeshProbe *probe)
{
    const NativeLevel *level;
    const NativeCourseAsset *course;
    const NativeCourseCornerOverlay *overlay;
    MeshBuilder mb;
    FinishGatePose finish_pose;
    uint64_t hash = UINT64_C(14695981039346656037);
    uint64_t topology_hash = UINT64_C(14695981039346656037);
    uint32_t i;

    if (probe == NULL) return false;
    memset(probe, 0, sizeof(*probe));
    if (view == NULL || view->level == NULL ||
        view->level->course == NULL) {
        return false;
    }
    level = view->level;
    course = level->course;
    overlay = render_view_course_overlay(view, course, false);
    mb.verts = malloc(MAX_COURSE_VERTS * sizeof(CourseVertex));
    mb.indices = malloc(MAX_COURSE_INDICES * sizeof(uint32_t));
    mb.vcount = 0;
    mb.icount = 0;
    mb.probe = probe;
    if (mb.verts == NULL || mb.indices == NULL) {
        free(mb.verts);
        free(mb.indices);
        return false;
    }
    probe->vertex_capacity = MAX_COURSE_VERTS;
    probe->index_capacity = MAX_COURSE_INDICES;
    probe->all_vertices_finite = true;
    probe->indices_in_bounds = true;
    mb_build_native_course_asset(&mb, level, course, overlay);
    probe->terrain_vertex_count = mb.vcount;
    probe->terrain_index_count = mb.icount;
    finish_pose = compute_finish_gate_pose(level, course, overlay);
    mb_add_finish_goal_marker(&mb, &finish_pose);
    probe->finish_vertex_count = mb.vcount - probe->terrain_vertex_count;
    probe->finish_index_count = mb.icount - probe->terrain_index_count;
    apply_course_mesh_render_z_scale(&mb);
    if (probe->terrain_vertex_count >= 3) {
        probe->first_terrain_triangle_z[0] = mb.verts[0].z;
        probe->first_terrain_triangle_z[1] = mb.verts[1].z;
        probe->first_terrain_triangle_z[2] = mb.verts[2].z;
    }
    for (i = probe->terrain_vertex_count; i < mb.vcount; ++i) {
        probe->finish_height = fmaxf(
            probe->finish_height,
            mb.verts[i].z - hd_gpu_render_z(finish_pose.center.z));
    }

    hash = mesh_probe_hash_u32(hash, mb.vcount);
    hash = mesh_probe_hash_u32(hash, mb.icount);
    topology_hash = mesh_probe_hash_u32(topology_hash, mb.vcount);
    topology_hash = mesh_probe_hash_u32(topology_hash, mb.icount);
    for (i = 0; i < mb.vcount; ++i) {
        const CourseVertex *vertex = &mb.verts[i];
        if (!isfinite(vertex->x) || !isfinite(vertex->y) ||
            !isfinite(vertex->z) || !isfinite(vertex->nx) ||
            !isfinite(vertex->ny) || !isfinite(vertex->nz) ||
            !isfinite(vertex->u) || !isfinite(vertex->v) ||
            !isfinite(vertex->r) || !isfinite(vertex->g) ||
            !isfinite(vertex->b) || !isfinite(vertex->mat)) {
            probe->all_vertices_finite = false;
        }
        hash = mesh_probe_hash_float(hash, vertex->x);
        hash = mesh_probe_hash_float(hash, vertex->y);
        hash = mesh_probe_hash_float(hash, vertex->z);
        hash = mesh_probe_hash_float(hash, vertex->nx);
        hash = mesh_probe_hash_float(hash, vertex->ny);
        hash = mesh_probe_hash_float(hash, vertex->nz);
        hash = mesh_probe_hash_float(hash, vertex->u);
        hash = mesh_probe_hash_float(hash, vertex->v);
        hash = mesh_probe_hash_float(hash, vertex->r);
        hash = mesh_probe_hash_float(hash, vertex->g);
        hash = mesh_probe_hash_float(hash, vertex->b);
        hash = mesh_probe_hash_float(hash, vertex->mat);
    }
    for (i = 0; i < mb.icount; ++i) {
        if (mb.indices[i] >= mb.vcount) {
            probe->indices_in_bounds = false;
        }
        hash = mesh_probe_hash_u32(hash, mb.indices[i]);
        topology_hash = mesh_probe_hash_u32(topology_hash, mb.indices[i]);
    }
    probe->content_hash = hash;
    probe->topology_hash = topology_hash;
    probe->vertex_count = mb.vcount;
    probe->index_count = mb.icount;
    free(mb.verts);
    free(mb.indices);
    return true;
}

static Vec3 finish_local_pt(Vec3 origin, float dir_x, float dir_y,
                            float f, float r, float h)
{
    float rx = -dir_y;
    float ry =  dir_x;
    return (Vec3){
        origin.x + dir_x * f + rx * r,
        origin.y + dir_y * f + ry * r,
        origin.z + h,
    };
}

static Vec3 finish_local_norm(float dir_x, float dir_y,
                              float nf, float nr, float nh)
{
    float rx = -dir_y;
    float ry =  dir_x;
    float wx = dir_x * nf + rx * nr;
    float wy = dir_y * nf + ry * nr;
    float wz = nh;
    float len = sqrtf(wx * wx + wy * wy + wz * wz);
    if (len > 1e-5f) {
        wx /= len; wy /= len; wz /= len;
    } else {
        wz = 1.0f;
    }
    return (Vec3){wx, wy, wz};
}

static void mb_add_finish_frustum(MeshBuilder *mb, Vec3 origin,
                                  float dir_x, float dir_y,
                                  float bf0, float br0, float bf1, float br1, float bh,
                                  float tf0, float tr0, float tf1, float tr1, float th,
                                  float u0, float v0, float u1, float v1,
                                  float cr, float cg, float cb, float mat)
{
    Vec3 b00 = finish_local_pt(origin, dir_x, dir_y, bf0, br0, bh);
    Vec3 b10 = finish_local_pt(origin, dir_x, dir_y, bf1, br0, bh);
    Vec3 b11 = finish_local_pt(origin, dir_x, dir_y, bf1, br1, bh);
    Vec3 b01 = finish_local_pt(origin, dir_x, dir_y, bf0, br1, bh);

    Vec3 t00 = finish_local_pt(origin, dir_x, dir_y, tf0, tr0, th);
    Vec3 t10 = finish_local_pt(origin, dir_x, dir_y, tf1, tr0, th);
    Vec3 t11 = finish_local_pt(origin, dir_x, dir_y, tf1, tr1, th);
    Vec3 t01 = finish_local_pt(origin, dir_x, dir_y, tf0, tr1, th);

    Vec3 n_top   = finish_local_norm(dir_x, dir_y,  0.0f,  0.0f,  1.0f);
    Vec3 n_bot   = finish_local_norm(dir_x, dir_y,  0.0f,  0.0f, -1.0f);
    Vec3 n_front = finish_local_norm(dir_x, dir_y, -1.0f,  0.0f,  0.15f);
    Vec3 n_back  = finish_local_norm(dir_x, dir_y,  1.0f,  0.0f,  0.15f);
    Vec3 n_left  = finish_local_norm(dir_x, dir_y,  0.0f, -1.0f,  0.15f);
    Vec3 n_right = finish_local_norm(dir_x, dir_y,  0.0f,  1.0f,  0.15f);

    /* Top & Bottom */
    mb_add_quad(mb, t00, t10, t11, t01, n_top,   u0, v0, u1, v1, cr, cg, cb, mat);
    mb_add_quad(mb, b01, b11, b10, b00, n_bot,   u0, v0, u1, v1, cr, cg, cb, mat);
    /* Front (-f, facing approaching marble) & Back (+f) */
    mb_add_quad(mb, b00, b01, t01, t00, n_front, u0, v0, u1, v1, cr, cg, cb, mat);
    mb_add_quad(mb, b11, b10, t10, t11, n_back,  u0, v0, u1, v1, cr, cg, cb, mat);
    /* Left (-r) & Right (+r) */
    mb_add_quad(mb, b10, b00, t00, t10, n_left,  u0, v0, u1, v1, cr, cg, cb, mat);
    mb_add_quad(mb, b01, b11, t11, t01, n_right, u0, v0, u1, v1, cr, cg, cb, mat);
}

static void mb_add_finish_goal_letters(MeshBuilder *mb, Vec3 origin,
                                       float dir_x, float dir_y,
                                       float f_center, float span_half)
{
    static const uint8_t glyphs[4][5] = {
        {0x7u, 0x4u, 0x5u, 0x5u, 0x7u}, /* G */
        {0x7u, 0x5u, 0x5u, 0x5u, 0x7u}, /* O */
        {0x2u, 0x5u, 0x7u, 0x5u, 0x5u}, /* A */
        {0x4u, 0x4u, 0x4u, 0x4u, 0x7u}, /* L */
    };
    const float cell_r = clamp_f(span_half * 0.112f, 0.080f, 0.130f);
    const float cell_f = 0.082f;
    const float gap = cell_r * 0.62f;
    const float glyph_width = 3.0f * cell_r;
    const float word_width = 4.0f * glyph_width + 3.0f * gap;
    const float half_r = cell_r * 0.52f;
    const float half_f = cell_f * 0.52f;
    const Vec3 n_up = {0.0f, 0.0f, 1.0f};
    int glyph;
    int row;
    int column;

    for (glyph = 0; glyph < 4; ++glyph) {
        float glyph_left = -0.5f * word_width +
            (float)glyph * (glyph_width + gap);
        for (row = 0; row < 5; ++row) {
            for (column = 0; column < 3; ++column) {
                float f;
                float r;
                Vec3 p00;
                Vec3 p10;
                Vec3 p11;
                Vec3 p01;
                if ((glyphs[glyph][row] &
                     (UINT8_C(1) << (unsigned)(2 - column))) == 0) {
                    continue;
                }
                /*
                 * +f points down-course (screen-down), so row 0 (letter top)
                 * sits at -2*cell_f and row 4 (letter bottom) sits at +2*cell_f.
                 */
                f = f_center + ((float)row - 2.0f) * cell_f;
                r = glyph_left + ((float)column + 0.5f) * cell_r;
                p00 = finish_local_pt(origin, dir_x, dir_y,
                                      f - half_f, r - half_r, 0.032f);
                p10 = finish_local_pt(origin, dir_x, dir_y,
                                      f + half_f, r - half_r, 0.032f);
                p11 = finish_local_pt(origin, dir_x, dir_y,
                                      f + half_f, r + half_r, 0.032f);
                p01 = finish_local_pt(origin, dir_x, dir_y,
                                      f - half_f, r + half_r, 0.032f);
                mb_add_quad(mb, p00, p10, p11, p01, n_up,
                            0.0f, 0.0f, 1.0f, 1.0f,
                            1.25f, 1.22f, 1.12f, 9.0f);
            }
        }
    }
}

static void mb_add_finish_goal_marker(MeshBuilder *mb,
                                      const FinishGatePose *pose)
{
    Vec3 origin;
    float dir_x;
    float dir_y;
    float span_half;
    float f_line;
    int side_index;

    if (pose == NULL) return;
    origin = pose->center;
    dir_x = pose->dir_x;
    dir_y = pose->dir_y;
    span_half = clamp_f(
        fmaxf(0.84f, pose->radius * 1.15f), 0.84f, 1.15f);
    span_half = fminf(span_half, pose->span_half);
    f_line = -fminf(0.28f, pose->radius * 0.28f);

    /*
     * The arcade finish is a low crimson-red GOAL banner strip with bold white
     * lettering and two small checkered flags. Keep the marker below four
     * preview-marble diameters (0.650f world units) and preserve exact mesh
     * vertex/index topology.
     */
    mb_add_finish_frustum(
        mb, origin, dir_x, dir_y,
        f_line - 0.26f, -span_half, f_line + 0.26f, span_half, 0.003f,
        f_line - 0.26f, -span_half, f_line + 0.26f, span_half, 0.025f,
        0.0f, 0.0f, 1.0f, 1.0f,
        0.58f, 0.035f, 0.045f, 9.0f);
    mb_add_finish_frustum(
        mb, origin, dir_x, dir_y,
        f_line - 0.290f, -span_half, f_line - 0.255f, span_half, 0.004f,
        f_line - 0.290f, -span_half, f_line - 0.255f, span_half, 0.030f,
        0.0f, 0.0f, 1.0f, 1.0f,
        0.98f, 0.84f, 0.22f, 4.0f);
    mb_add_finish_frustum(
        mb, origin, dir_x, dir_y,
        f_line + 0.255f, -span_half, f_line + 0.290f, span_half, 0.004f,
        f_line + 0.255f, -span_half, f_line + 0.290f, span_half, 0.030f,
        0.0f, 0.0f, 1.0f, 1.0f,
        0.98f, 0.84f, 0.22f, 4.0f);
    mb_add_finish_goal_letters(mb, origin, dir_x, dir_y, f_line, span_half);

    for (side_index = -1; side_index <= 1; side_index += 2) {
        float side = (float)side_index;
        float pole_r = side * span_half;
        float flag_inner_r = pole_r - side * 0.30f;
        float r0 = fminf(pole_r, flag_inner_r);
        float r1 = fmaxf(pole_r, flag_inner_r);

        mb_add_finish_frustum(
            mb, origin, dir_x, dir_y,
            f_line - 0.025f, pole_r - 0.025f,
            f_line + 0.025f, pole_r + 0.025f, 0.010f,
            f_line - 0.020f, pole_r - 0.020f,
            f_line + 0.020f, pole_r + 0.020f, 0.620f,
            0.0f, 0.0f, 1.0f, 1.0f,
            0.30f, 0.34f, 0.38f, 6.0f);
        mb_add_finish_frustum(
            mb, origin, dir_x, dir_y,
            f_line - 0.025f, r0, f_line + 0.025f, r1, 0.365f,
            f_line - 0.022f, r0, f_line + 0.022f, r1, 0.590f,
            0.0f, 0.0f, 2.0f, 2.0f,
            0.96f, 0.70f, 0.08f, 3.0f);
        mb_add_finish_frustum(
            mb, origin, dir_x, dir_y,
            f_line - 0.040f, pole_r - 0.040f,
            f_line + 0.040f, pole_r + 0.040f, 0.590f,
            f_line - 0.028f, pole_r - 0.028f,
            f_line + 0.028f, pole_r + 0.028f, 0.650f,
            0.0f, 0.0f, 1.0f, 1.0f,
            0.98f, 0.84f, 0.22f, 4.0f);
    }
}

static void mb_build_legacy_level_surfaces(MeshBuilder *mb,
                                           const NativeLevel *level)
{
    size_t i;
    if (mb == NULL || level == NULL) return;
    /* 1. Subdivided 1.0 x 1.0 Rainbow Road / Tron Grid Decks, WipEout Chevrons, Rails & Hulls */
    for (i = 0; i < level->surface_count; ++i) {
        const CourseSurface *s = &level->surfaces[i];
        Vec3 n = surface_norm(s);
        float r, g, b;
        float mat = (float)s->material;
        float x, y;

        srgb_to_linear_rgb(s->color, &r, &g, &b);

        for (y = s->y0; y < s->y1 - 0.001f; y += 1.0f) {
            float y1 = fminf(s->y1, y + 1.0f);
            for (x = s->x0; x < s->x1 - 0.001f; x += 1.0f) {
                float x1 = fminf(s->x1, x + 1.0f);
                Vec3 p00 = {x,  y,  surface_z(s, x,  y)};
                Vec3 p10 = {x1, y,  surface_z(s, x1, y)};
                Vec3 p11 = {x1, y1, surface_z(s, x1, y1)};
                Vec3 p01 = {x,  y1, surface_z(s, x,  y1)};
                mb_add_quad(mb, p00, p10, p11, p01, n, x, y, x1, y1, r, g, b, mat);
            }
        }

        /* Sheer Dark Metallic Hull Walls + 5 Protruding Horizontal Glowing Tron Bands */
        mb_add_hull_wall_and_bands(mb, level, i, s, s->x1, s->y0, s->x1, s->y1,  1.0f,  0.0f, r, g, b);
        mb_add_hull_wall_and_bands(mb, level, i, s, s->x0, s->y1, s->x1, s->y1,  0.0f,  1.0f, r, g, b);
        mb_add_hull_wall_and_bands(mb, level, i, s, s->x0, s->y0, s->x0, s->y1, -1.0f,  0.0f, r, g, b);
        mb_add_hull_wall_and_bands(mb, level, i, s, s->x0, s->y0, s->x1, s->y0,  0.0f, -1.0f, r, g, b);

        /* Bright Neon Perimeter Rails on Open Edges */
        mb_add_tron_edge_rail(mb, level, i, s, s->x0, s->y0, s->x1, s->y0,  0.0f, -1.0f, r, g, b);
        mb_add_tron_edge_rail(mb, level, i, s, s->x0, s->y1, s->x1, s->y1,  0.0f,  1.0f, r, g, b);
        mb_add_tron_edge_rail(mb, level, i, s, s->x0, s->y0, s->x0, s->y1, -1.0f,  0.0f, r, g, b);
        mb_add_tron_edge_rail(mb, level, i, s, s->x1, s->y0, s->x1, s->y1,  1.0f,  0.0f, r, g, b);

        /* WipEout V-Shaped Amber Speed-Pad Chevrons on Ramps */
        mb_add_wipeout_chevrons(mb, level, i);

        /* Tapered Floating WipEout Underside Hull + Thruster Core */
        mb_add_tapered_hull(mb, s, r, g, b);
    }

    for (i = 0; i < level->bumper_count; ++i) {
        mb_add_bumper_mesh(mb, level, &level->bumpers[i]);
    }
    mb_add_tron_trail_ribbon(mb, level);
}

static bool rebuild_course_mesh(HdGpuState *st, const RenderView *view)
{
    MeshBuilder mb;
    const NativeLevel *level = view != NULL ? view->level : NULL;
    const NativeCourseAsset *course = (level != NULL) ? level->course : NULL;
    const NativeCourseCornerOverlay *overlay = NULL;
    HdGpuCourseMeshKey key = hd_gpu_course_mesh_key(view);
    FinishGatePose finish_pose;
    SDL_GPUBuffer *new_vb;
    SDL_GPUBuffer *new_ib;
    uint32_t new_shadow_index_count;
    bool level_changed = st->cached_level != level;

    if (course == NULL && SDL_getenv("MARBLE_COURSE_DEMO") != NULL) {
        course = get_demo_course_asset();
        key.course = course;
        key.course_hash = course->content_hash != 0
                              ? course->content_hash
                              : native_course_content_hash(course);
        key.overlay_identity = 0;
        key.geometry_epoch = 0;
    }
    /*
     * Rebuild from the authoritative current snapshot only. This full-course
     * rebuild is correctness plumbing; splitting immutable/dynamic submeshes
     * remains a separate target-performance optimization.
     */
    if (course != NULL && level != NULL && level->course == course) {
        overlay = render_view_course_overlay(view, course, false);
    }

    if (st->cached_course_key_valid &&
        hd_gpu_course_mesh_key_equal(st->cached_course_key, key) &&
        st->vb_course != NULL && st->ib_course != NULL) {
        return true;
    }

    finish_pose = compute_finish_gate_pose(level, course, overlay);

    mb.verts = malloc(MAX_COURSE_VERTS * sizeof(CourseVertex));
    mb.indices = malloc(MAX_COURSE_INDICES * sizeof(uint32_t));
    mb.vcount = 0;
    mb.icount = 0;
    mb.probe = NULL;
    if (mb.verts == NULL || mb.indices == NULL) {
        free(mb.verts);
        free(mb.indices);
        return false;
    }

    if (course != NULL) {
        mb_build_native_course_asset(&mb, level, course, overlay);
    } else if (level != NULL) {
        mb_build_legacy_level_surfaces(&mb, level);
    }

    /* Arcade-scale GOAL strip and flags. */
    mb_add_finish_goal_marker(
        &mb, (level != NULL || course != NULL) ? &finish_pose : NULL);
    apply_course_mesh_render_z_scale(&mb);

    /* Record shadow caster index count before appending the enclosing Space Skybox */
    new_shadow_index_count = mb.icount;
    mb_add_space_skybox(&mb);

    new_vb = upload_gpu_buffer(st->device, SDL_GPU_BUFFERUSAGE_VERTEX,
                               mb.verts,
                               mb.vcount * (uint32_t)sizeof(CourseVertex));
    new_ib = new_vb != NULL
                 ? upload_gpu_buffer(st->device, SDL_GPU_BUFFERUSAGE_INDEX,
                                     mb.indices,
                                     mb.icount * (uint32_t)sizeof(uint32_t))
                 : NULL;
    if (new_vb == NULL || new_ib == NULL) {
        if (new_vb != NULL) SDL_ReleaseGPUBuffer(st->device, new_vb);
        if (new_ib != NULL) SDL_ReleaseGPUBuffer(st->device, new_ib);
        free(mb.verts);
        free(mb.indices);
        return false;
    }
    if (st->vb_course != NULL) {
        SDL_ReleaseGPUBuffer(st->device, st->vb_course);
    }
    if (st->ib_course != NULL) {
        SDL_ReleaseGPUBuffer(st->device, st->ib_course);
    }
    st->vb_course = new_vb;
    st->ib_course = new_ib;
    st->shadow_index_count = new_shadow_index_count;
    st->course_index_count = mb.icount;
    st->cached_level = level;
    st->cached_course = course;
    st->cached_course_hash = key.course_hash;
    st->cached_course_key = key;
    st->cached_course_key_valid = true;
    st->cached_finish_pose = finish_pose;
    if (level_changed) {
        st->cam_initialized = false;
        st->cam_floor_level = NULL;
        st->cam_floor_valid = false;
    }
    if (level != NULL) {
        st->cached_finish_level_goal = level->goal;
        st->cached_finish_level_goal_radius = level->goal_radius;
    }

    free(mb.verts);
    free(mb.indices);
    return true;
}

static bool level_screen_right_bounds(const NativeLevel *level,
                                      float *minimum, float *maximum)
{
    float min_x;
    float min_y;
    float max_x;
    float max_y;
    size_t i;
    if (level == NULL || minimum == NULL || maximum == NULL) return false;
    if (level->course != NULL) {
        min_x = native_course_q_to_float(level->course->bounds_min_x_q);
        min_y = native_course_q_to_float(level->course->bounds_min_y_q);
        max_x = native_course_q_to_float(level->course->bounds_max_x_q);
        max_y = native_course_q_to_float(level->course->bounds_max_y_q);
    } else if (level->surfaces != NULL && level->surface_count != 0) {
        min_x = level->surfaces[0].x0;
        min_y = level->surfaces[0].y0;
        max_x = level->surfaces[0].x1;
        max_y = level->surfaces[0].y1;
        for (i = 1; i < level->surface_count; ++i) {
            const CourseSurface *surface = &level->surfaces[i];
            min_x = fminf(min_x, surface->x0);
            min_y = fminf(min_y, surface->y0);
            max_x = fmaxf(max_x, surface->x1);
            max_y = fmaxf(max_y, surface->y1);
        }
    } else {
        return false;
    }
    *minimum = marble_screen_right(max_x, min_y);
    *maximum = marble_screen_right(min_x, max_y);
    return isfinite(*minimum) && isfinite(*maximum) && *maximum >= *minimum;
}

static bool build_marble_meshes(HdGpuState *st)
{
    static const MarbleVertex box_verts[8] = {
        {-1.0f, -1.0f, -1.0f}, { 1.0f, -1.0f, -1.0f},
        { 1.0f,  1.0f, -1.0f}, {-1.0f,  1.0f, -1.0f},
        {-1.0f, -1.0f,  1.0f}, { 1.0f, -1.0f,  1.0f},
        { 1.0f,  1.0f,  1.0f}, {-1.0f,  1.0f,  1.0f},
    };
    static const uint16_t box_indices[36] = {
        0, 1, 2, 0, 2, 3,
        4, 6, 5, 4, 7, 6,
        0, 4, 5, 0, 5, 1,
        1, 5, 6, 1, 6, 2,
        2, 6, 7, 2, 7, 3,
        3, 7, 4, 3, 4, 0,
    };
    st->vb_marble_box = upload_gpu_buffer(st->device, SDL_GPU_BUFFERUSAGE_VERTEX,
                                          box_verts, sizeof(box_verts));
    st->ib_marble_box = upload_gpu_buffer(st->device, SDL_GPU_BUFFERUSAGE_INDEX,
                                          box_indices, sizeof(box_indices));
    st->marble_box_index_count = 36;
    return st->vb_marble_box != NULL && st->ib_marble_box != NULL;
}

/* --- Pipeline & Target Creation --- */

static void init_hdr_defaults(HdGpuState *st)
{
    const char *env_hdr;
    const char *env_peak;
    const char *env_pw;
    if (st->hdr_config_set) return;

    st->hdr_enabled = true;
    st->peak_nits = 800.0f;
    st->paper_white_nits = 200.0f;
    st->composition_name = "OFFSCREEN_SDR";

    env_hdr = SDL_getenv("MARBLE_HDR");
    if (env_hdr != NULL) {
        st->hdr_enabled = (strcmp(env_hdr, "0") != 0 &&
                           SDL_strcasecmp(env_hdr, "false") != 0 &&
                           SDL_strcasecmp(env_hdr, "sdr") != 0);
    }
    env_peak = SDL_getenv("MARBLE_HDR_PEAK_NITS");
    if (env_peak != NULL) {
        float val = (float)atof(env_peak);
        if (val >= 200.0f && val <= 10000.0f) st->peak_nits = val;
    }
    env_pw = SDL_getenv("MARBLE_HDR_PAPER_WHITE_NITS");
    if (env_pw != NULL) {
        float val = (float)atof(env_pw);
        if (val >= 80.0f && val <= 1000.0f) st->paper_white_nits = val;
    }
    st->hdr_config_set = true;
}

static bool rebuild_present_pipelines(HdGpuState *st, SDL_GPUTextureFormat target_format)
{
    SDL_GPUShader *sh_post_v = NULL, *sh_post_f = NULL;
    SDL_GPUShader *sh_ui_v = NULL, *sh_ui_f = NULL;
    SDL_GPUVertexBufferDescription ui_vbd = {
        0, sizeof(UiVertex), SDL_GPU_VERTEXINPUTRATE_VERTEX, 0
    };
    SDL_GPUVertexAttribute ui_attrs[4] = {
        {0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, 0},
        {1, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, 8},
        {2, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, 16},
        {3, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, 32},
    };
    bool ok = false;

    if (st->ldr_format == target_format && st->pipe_post != NULL && st->pipe_ui != NULL) {
        return true;
    }
    if (st->pipe_post) { SDL_ReleaseGPUGraphicsPipeline(st->device, st->pipe_post); st->pipe_post = NULL; }
    if (st->pipe_ui)   { SDL_ReleaseGPUGraphicsPipeline(st->device, st->pipe_ui);   st->pipe_ui = NULL; }

    sh_post_v = load_spirv_shader(st->device, "post.vert", SDL_GPU_SHADERSTAGE_VERTEX, 0, 0);
    sh_post_f = load_spirv_shader(st->device, "post.frag", SDL_GPU_SHADERSTAGE_FRAGMENT, 1, 1);
    sh_ui_v   = load_spirv_shader(st->device, "ui.vert",   SDL_GPU_SHADERSTAGE_VERTEX, 0, 1);
    sh_ui_f   = load_spirv_shader(st->device, "ui.frag",   SDL_GPU_SHADERSTAGE_FRAGMENT, 0, 0);
    if (!sh_post_v || !sh_post_f || !sh_ui_v || !sh_ui_f) goto cleanup;

    {
        SDL_GPUColorTargetDescription col_desc;
        SDL_GPUGraphicsPipelineCreateInfo pinfo;
        memset(&col_desc, 0, sizeof(col_desc));
        col_desc.format = target_format;
        memset(&pinfo, 0, sizeof(pinfo));
        pinfo.vertex_shader = sh_post_v;
        pinfo.fragment_shader = sh_post_f;
        pinfo.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
        pinfo.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
        pinfo.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
        pinfo.target_info.color_target_descriptions = &col_desc;
        pinfo.target_info.num_color_targets = 1;
        st->pipe_post = SDL_CreateGPUGraphicsPipeline(st->device, &pinfo);
    }
    {
        SDL_GPUColorTargetDescription col_desc;
        SDL_GPUGraphicsPipelineCreateInfo pinfo;
        memset(&col_desc, 0, sizeof(col_desc));
        col_desc.format = target_format;
        col_desc.blend_state.enable_blend = true;
        col_desc.blend_state.src_color_blendfactor = SDL_GPU_BLENDFACTOR_SRC_ALPHA;
        col_desc.blend_state.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
        col_desc.blend_state.color_blend_op = SDL_GPU_BLENDOP_ADD;
        col_desc.blend_state.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
        col_desc.blend_state.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
        col_desc.blend_state.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
        memset(&pinfo, 0, sizeof(pinfo));
        pinfo.vertex_shader = sh_ui_v;
        pinfo.fragment_shader = sh_ui_f;
        pinfo.vertex_input_state.vertex_buffer_descriptions = &ui_vbd;
        pinfo.vertex_input_state.num_vertex_buffers = 1;
        pinfo.vertex_input_state.vertex_attributes = ui_attrs;
        pinfo.vertex_input_state.num_vertex_attributes = 4;
        pinfo.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
        pinfo.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
        pinfo.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
        pinfo.target_info.color_target_descriptions = &col_desc;
        pinfo.target_info.num_color_targets = 1;
        st->pipe_ui = SDL_CreateGPUGraphicsPipeline(st->device, &pinfo);
    }
    st->ldr_format = target_format;
    ok = st->pipe_post != NULL && st->pipe_ui != NULL;

cleanup:
    if (sh_post_v) SDL_ReleaseGPUShader(st->device, sh_post_v);
    if (sh_post_f) SDL_ReleaseGPUShader(st->device, sh_post_f);
    if (sh_ui_v)   SDL_ReleaseGPUShader(st->device, sh_ui_v);
    if (sh_ui_f)   SDL_ReleaseGPUShader(st->device, sh_ui_f);
    return ok;
}

static bool init_gpu_pipelines(HdGpuState *st)
{
    SDL_GPUShader *sh_shadow_v = NULL, *sh_shadow_f = NULL;
    SDL_GPUShader *sh_course_v = NULL, *sh_course_f = NULL, *sh_course_retro_f = NULL;
    SDL_GPUShader *sh_marble_v = NULL, *sh_marble_f = NULL;
    SDL_GPUSamplerCreateInfo sinfo;
    bool ok = false;

    SDL_GPUVertexBufferDescription course_vbd = {
        0, sizeof(CourseVertex), SDL_GPU_VERTEXINPUTRATE_VERTEX, 0
    };
    SDL_GPUVertexAttribute course_attrs[4] = {
        {0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, 0},
        {1, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, 12},
        {2, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, 24},
        {3, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, 32},
    };

    SDL_GPUVertexBufferDescription marble_vbd = {
        0, sizeof(MarbleVertex), SDL_GPU_VERTEXINPUTRATE_VERTEX, 0
    };
    SDL_GPUVertexAttribute marble_attrs[1] = {
        {0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, 0},
    };

    sh_shadow_v = load_spirv_shader(st->device, "shadow.vert", SDL_GPU_SHADERSTAGE_VERTEX, 0, 1);
    sh_shadow_f = load_spirv_shader(st->device, "shadow.frag", SDL_GPU_SHADERSTAGE_FRAGMENT, 0, 0);
    sh_course_v = load_spirv_shader(st->device, "course.vert", SDL_GPU_SHADERSTAGE_VERTEX, 0, 1);
    sh_course_f = load_spirv_shader(st->device, "course.frag", SDL_GPU_SHADERSTAGE_FRAGMENT, 1, 1);
    sh_course_retro_f = load_spirv_shader(st->device, "course_retro.frag", SDL_GPU_SHADERSTAGE_FRAGMENT, 1, 1);
    sh_marble_v = load_spirv_shader(st->device, "marble.vert", SDL_GPU_SHADERSTAGE_VERTEX, 0, 1);
    sh_marble_f = load_spirv_shader(st->device, "marble.frag", SDL_GPU_SHADERSTAGE_FRAGMENT, 0, 1);

    if (!sh_shadow_v || !sh_shadow_f || !sh_course_v || !sh_course_f ||
        !sh_course_retro_f || !sh_marble_v || !sh_marble_f) {
        goto cleanup;
    }

    /* 1. Shadow Depth Pipeline */
    {
        SDL_GPUGraphicsPipelineCreateInfo pinfo;
        memset(&pinfo, 0, sizeof(pinfo));
        pinfo.vertex_shader = sh_shadow_v;
        pinfo.fragment_shader = sh_shadow_f;
        pinfo.vertex_input_state.vertex_buffer_descriptions = &course_vbd;
        pinfo.vertex_input_state.num_vertex_buffers = 1;
        pinfo.vertex_input_state.vertex_attributes = course_attrs;
        pinfo.vertex_input_state.num_vertex_attributes = 4;
        pinfo.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
        pinfo.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
        pinfo.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
        pinfo.rasterizer_state.enable_depth_clip = true;
        pinfo.depth_stencil_state.compare_op = SDL_GPU_COMPAREOP_LESS_OR_EQUAL;
        pinfo.depth_stencil_state.enable_depth_test = true;
        pinfo.depth_stencil_state.enable_depth_write = true;
        pinfo.target_info.has_depth_stencil_target = true;
        pinfo.target_info.depth_stencil_format = st->depth_format;
        st->pipe_shadow = SDL_CreateGPUGraphicsPipeline(st->device, &pinfo);
    }

    /* 2. Course Linear HDR PBR Pipeline */
    {
        SDL_GPUColorTargetDescription col_desc;
        SDL_GPUGraphicsPipelineCreateInfo pinfo;
        memset(&col_desc, 0, sizeof(col_desc));
        col_desc.format = st->hdr_format;
        memset(&pinfo, 0, sizeof(pinfo));
        pinfo.vertex_shader = sh_course_v;
        pinfo.fragment_shader = sh_course_f;
        pinfo.vertex_input_state.vertex_buffer_descriptions = &course_vbd;
        pinfo.vertex_input_state.num_vertex_buffers = 1;
        pinfo.vertex_input_state.vertex_attributes = course_attrs;
        pinfo.vertex_input_state.num_vertex_attributes = 4;
        pinfo.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
        pinfo.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
        pinfo.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
        pinfo.rasterizer_state.enable_depth_clip = true;
        pinfo.depth_stencil_state.compare_op = SDL_GPU_COMPAREOP_LESS_OR_EQUAL;
        pinfo.depth_stencil_state.enable_depth_test = true;
        pinfo.depth_stencil_state.enable_depth_write = true;
        pinfo.target_info.color_target_descriptions = &col_desc;
        pinfo.target_info.num_color_targets = 1;
        pinfo.target_info.has_depth_stencil_target = true;
        pinfo.target_info.depth_stencil_format = st->depth_format;
        st->pipe_course = SDL_CreateGPUGraphicsPipeline(st->device, &pinfo);
        pinfo.fragment_shader = sh_course_retro_f;
        st->pipe_course_retro = SDL_CreateGPUGraphicsPipeline(st->device, &pinfo);
    }

    /* 3. Analytic Ray-Sphere Hero Marble Pipeline */
    {
        SDL_GPUColorTargetDescription col_desc;
        SDL_GPUGraphicsPipelineCreateInfo pinfo;
        memset(&col_desc, 0, sizeof(col_desc));
        col_desc.format = st->hdr_format;
        memset(&pinfo, 0, sizeof(pinfo));
        pinfo.vertex_shader = sh_marble_v;
        pinfo.fragment_shader = sh_marble_f;
        pinfo.vertex_input_state.vertex_buffer_descriptions = &marble_vbd;
        pinfo.vertex_input_state.num_vertex_buffers = 1;
        pinfo.vertex_input_state.vertex_attributes = marble_attrs;
        pinfo.vertex_input_state.num_vertex_attributes = 1;
        pinfo.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
        pinfo.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
        pinfo.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
        pinfo.rasterizer_state.enable_depth_clip = true;
        pinfo.depth_stencil_state.compare_op = SDL_GPU_COMPAREOP_LESS_OR_EQUAL;
        pinfo.depth_stencil_state.enable_depth_test = true;
        pinfo.depth_stencil_state.enable_depth_write = true;
        pinfo.target_info.color_target_descriptions = &col_desc;
        pinfo.target_info.num_color_targets = 1;
        pinfo.target_info.has_depth_stencil_target = true;
        pinfo.target_info.depth_stencil_format = st->depth_format;
        st->pipe_marble = SDL_CreateGPUGraphicsPipeline(st->device, &pinfo);
    }

    if (!rebuild_present_pipelines(st, st->ldr_format)) {
        goto cleanup;
    }

    memset(&sinfo, 0, sizeof(sinfo));
    sinfo.min_filter = SDL_GPU_FILTER_LINEAR;
    sinfo.mag_filter = SDL_GPU_FILTER_LINEAR;
    sinfo.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST;
    sinfo.address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    sinfo.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    sinfo.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    st->sampler_linear = SDL_CreateGPUSampler(st->device, &sinfo);

    sinfo.min_filter = SDL_GPU_FILTER_NEAREST;
    sinfo.mag_filter = SDL_GPU_FILTER_NEAREST;
    st->sampler_shadow = SDL_CreateGPUSampler(st->device, &sinfo);

    ok = st->pipe_shadow && st->pipe_course && st->pipe_course_retro &&
         st->pipe_marble && st->pipe_post && st->pipe_ui &&
         st->sampler_linear && st->sampler_shadow;

cleanup:
    if (sh_shadow_v) SDL_ReleaseGPUShader(st->device, sh_shadow_v);
    if (sh_shadow_f) SDL_ReleaseGPUShader(st->device, sh_shadow_f);
    if (sh_course_v) SDL_ReleaseGPUShader(st->device, sh_course_v);
    if (sh_course_f) SDL_ReleaseGPUShader(st->device, sh_course_f);
    if (sh_course_retro_f) SDL_ReleaseGPUShader(st->device, sh_course_retro_f);
    if (sh_marble_v) SDL_ReleaseGPUShader(st->device, sh_marble_v);
    if (sh_marble_f) SDL_ReleaseGPUShader(st->device, sh_marble_f);
    return ok;
}

static bool ensure_gpu_device(HdPreset preset, SDL_GPUTextureFormat ldr_format)
{
    SDL_GPUBufferCreateInfo ui_binfo;
    SDL_GPUTransferBufferCreateInfo ui_tinfo;
    bool prev_hdr_set = g_gpu.hdr_config_set;
    bool prev_hdr_en  = g_gpu.hdr_enabled;
    float prev_peak   = g_gpu.peak_nits;
    float prev_pw     = g_gpu.paper_white_nits;

    if (g_gpu.device != NULL) {
        uint32_t new_shadow = (preset == HD_PRESET_HIGH) ? 4096u :
                              (preset == HD_PRESET_LOW)  ? 1024u : 2048u;
        g_gpu.preset = preset;
        if (new_shadow != g_gpu.shadow_size) {
            SDL_GPUTextureCreateInfo tinfo;
            if (g_gpu.tex_shadow) {
                SDL_ReleaseGPUTexture(g_gpu.device, g_gpu.tex_shadow);
            }
            g_gpu.shadow_size = new_shadow;
            memset(&tinfo, 0, sizeof(tinfo));
            tinfo.type = SDL_GPU_TEXTURETYPE_2D;
            tinfo.format = g_gpu.depth_format;
            tinfo.usage = SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET |
                          SDL_GPU_TEXTUREUSAGE_SAMPLER;
            tinfo.width = g_gpu.shadow_size;
            tinfo.height = g_gpu.shadow_size;
            tinfo.layer_count_or_depth = 1;
            tinfo.num_levels = 1;
            g_gpu.tex_shadow = SDL_CreateGPUTexture(g_gpu.device, &tinfo);
        }
        return g_gpu.tex_shadow != NULL;
    }
    memset(&g_gpu, 0, sizeof(g_gpu));
    if (prev_hdr_set) {
        g_gpu.hdr_config_set = true;
        g_gpu.hdr_enabled = prev_hdr_en;
        g_gpu.peak_nits = prev_peak;
        g_gpu.paper_white_nits = prev_pw;
        g_gpu.composition_name = "OFFSCREEN_SDR";
    } else {
        init_hdr_defaults(&g_gpu);
    }
    g_gpu.preset = preset;
    g_gpu.ldr_format = ldr_format;

    g_gpu.device = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV, false, "vulkan");
    if (g_gpu.device == NULL) {
        fprintf(stderr, "SDL_CreateGPUDevice(vulkan) failed: %s\n", SDL_GetError());
        return false;
    }

    if (SDL_GPUTextureSupportsFormat(g_gpu.device,
                                     SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT,
                                     SDL_GPU_TEXTURETYPE_2D,
                                     SDL_GPU_TEXTUREUSAGE_COLOR_TARGET |
                                         SDL_GPU_TEXTUREUSAGE_SAMPLER)) {
        g_gpu.hdr_format = SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT;
    } else {
        g_gpu.hdr_format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    }

    if (SDL_GPUTextureSupportsFormat(g_gpu.device,
                                     SDL_GPU_TEXTUREFORMAT_D32_FLOAT,
                                     SDL_GPU_TEXTURETYPE_2D,
                                     SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET |
                                         SDL_GPU_TEXTUREUSAGE_SAMPLER)) {
        g_gpu.depth_format = SDL_GPU_TEXTUREFORMAT_D32_FLOAT;
    } else {
        g_gpu.depth_format = SDL_GPU_TEXTUREFORMAT_D24_UNORM;
    }

    /* High-precision directional shadow map (2048 default, 4096 high, 1024 low) */
    g_gpu.shadow_size = (preset == HD_PRESET_HIGH) ? 4096u :
                        (preset == HD_PRESET_LOW)  ? 1024u : 2048u;

    {
        SDL_GPUTextureCreateInfo tinfo;
        memset(&tinfo, 0, sizeof(tinfo));
        tinfo.type = SDL_GPU_TEXTURETYPE_2D;
        tinfo.format = g_gpu.depth_format;
        tinfo.usage = SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET |
                      SDL_GPU_TEXTUREUSAGE_SAMPLER;
        tinfo.width = g_gpu.shadow_size;
        tinfo.height = g_gpu.shadow_size;
        tinfo.layer_count_or_depth = 1;
        tinfo.num_levels = 1;
        g_gpu.tex_shadow = SDL_CreateGPUTexture(g_gpu.device, &tinfo);
    }

    memset(&ui_binfo, 0, sizeof(ui_binfo));
    ui_binfo.usage = SDL_GPU_BUFFERUSAGE_VERTEX;
    ui_binfo.size = MAX_UI_VERTS * (uint32_t)sizeof(UiVertex);
    g_gpu.vb_ui = SDL_CreateGPUBuffer(g_gpu.device, &ui_binfo);

    memset(&ui_tinfo, 0, sizeof(ui_tinfo));
    ui_tinfo.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
    ui_tinfo.size = MAX_UI_VERTS * (uint32_t)sizeof(UiVertex);
    g_gpu.tb_ui = SDL_CreateGPUTransferBuffer(g_gpu.device, &ui_tinfo);

    if (!g_gpu.tex_shadow || !g_gpu.vb_ui || !g_gpu.tb_ui ||
        !init_gpu_pipelines(&g_gpu) || !build_marble_meshes(&g_gpu)) {
        fprintf(stderr, "SDL_GPU pipeline initialization failed: %s\n", SDL_GetError());
        hd_gpu_shutdown();
        return false;
    }
    g_gpu.last_frame_ns = SDL_GetTicksNS();
    g_gpu.smooth_frame_ms = 0.0f;
    return true;
}

static bool ensure_render_targets(HdGpuState *st, int width, int height, bool need_ldr)
{
    uint32_t needed_bytes;
    int max_internal_h = (st->preset == HD_PRESET_LOW) ? 1080 : 2160;
    int internal_w = width;
    int internal_h = height;

    if (width <= 0 || height <= 0) return false;
    if (internal_h > max_internal_h) {
        internal_w = (int)((float)width * ((float)max_internal_h / (float)height) + 0.5f);
        internal_h = max_internal_h;
        if (internal_w < 640) internal_w = 640;
    }

    if (st->target_w == width && st->target_h == height &&
        st->internal_w == internal_w && st->internal_h == internal_h &&
        st->tex_hdr != NULL && st->tex_depth != NULL &&
        (!need_ldr || st->tex_ldr != NULL)) {
        return true;
    }
    if (st->tex_hdr)   { SDL_ReleaseGPUTexture(st->device, st->tex_hdr); st->tex_hdr = NULL; }
    if (st->tex_depth) { SDL_ReleaseGPUTexture(st->device, st->tex_depth); st->tex_depth = NULL; }
    if (st->tex_ldr)   { SDL_ReleaseGPUTexture(st->device, st->tex_ldr); st->tex_ldr = NULL; }

    {
        SDL_GPUTextureCreateInfo tinfo;
        memset(&tinfo, 0, sizeof(tinfo));
        tinfo.type = SDL_GPU_TEXTURETYPE_2D;
        tinfo.format = st->hdr_format;
        tinfo.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
        tinfo.width = (uint32_t)internal_w;
        tinfo.height = (uint32_t)internal_h;
        tinfo.layer_count_or_depth = 1;
        tinfo.num_levels = 1;
        st->tex_hdr = SDL_CreateGPUTexture(st->device, &tinfo);

        tinfo.format = st->depth_format;
        tinfo.usage = SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET;
        st->tex_depth = SDL_CreateGPUTexture(st->device, &tinfo);

        if (need_ldr) {
            tinfo.format = st->ldr_format;
            tinfo.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
            tinfo.width = (uint32_t)width;
            tinfo.height = (uint32_t)height;
            st->tex_ldr = SDL_CreateGPUTexture(st->device, &tinfo);
        }
    }
    needed_bytes = (uint32_t)width * (uint32_t)height * 4u;
    if (need_ldr && needed_bytes > st->readback_capacity) {
        SDL_GPUTransferBufferCreateInfo tbinfo;
        if (st->readback_tb != NULL) {
            SDL_ReleaseGPUTransferBuffer(st->device, st->readback_tb);
        }
        memset(&tbinfo, 0, sizeof(tbinfo));
        tbinfo.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD;
        tbinfo.size = needed_bytes;
        st->readback_tb = SDL_CreateGPUTransferBuffer(st->device, &tbinfo);
        st->readback_capacity = st->readback_tb ? needed_bytes : 0;
    }

    st->internal_w = internal_w;
    st->internal_h = internal_h;
    st->target_w = width;
    st->target_h = height;
    return st->tex_hdr != NULL && st->tex_depth != NULL &&
           (!need_ldr || (st->tex_ldr != NULL && st->readback_tb != NULL));
}

/* --- Anti-Aliased SDF Glassmorphic HUD & Smooth Vector Typography --- */

typedef struct UiBatch {
    UiVertex *verts;
    uint32_t count;
} UiBatch;

static void ui_emit_quad(UiBatch *b,
                         float x0, float y0, float u0, float v0,
                         float x1, float y1, float u1, float v1,
                         float x2, float y2, float u2, float v2,
                         float x3, float y3, float u3, float v3,
                         float r, float g, float bl, float a,
                         float px, float py, float pz, float pw)
{
    if (b->count + 6 > MAX_UI_VERTS) return;
    b->verts[b->count++] = (UiVertex){x0, y0, u0, v0, r, g, bl, a, px, py, pz, pw};
    b->verts[b->count++] = (UiVertex){x1, y1, u1, v1, r, g, bl, a, px, py, pz, pw};
    b->verts[b->count++] = (UiVertex){x2, y2, u2, v2, r, g, bl, a, px, py, pz, pw};
    b->verts[b->count++] = (UiVertex){x0, y0, u0, v0, r, g, bl, a, px, py, pz, pw};
    b->verts[b->count++] = (UiVertex){x2, y2, u2, v2, r, g, bl, a, px, py, pz, pw};
    b->verts[b->count++] = (UiVertex){x3, y3, u3, v3, r, g, bl, a, px, py, pz, pw};
}

static void ui_glass_panel(UiBatch *b, float x, float y, float w, float h, float radius,
                           float r, float g, float bl, float a)
{
    float hw = w * 0.5f;
    float hh = h * 0.5f;
    float pad = 2.5f;
    ui_emit_quad(b,
                 x - pad,     y - pad,     -hw - pad, -hh - pad,
                 x + w + pad, y - pad,      hw + pad, -hh - pad,
                 x + w + pad, y + h + pad,  hw + pad,  hh + pad,
                 x - pad,     y + h + pad, -hw - pad,  hh + pad,
                 r, g, bl, a, hw, hh, radius, 0.0f);
}

static void ui_pill_bar(UiBatch *b, float x, float y, float w, float h,
                        float r, float g, float bl, float a)
{
    float hw;
    float hh = h * 0.5f;
    float pad = 1.5f;
    if (w < 1.0f) return;
    hw = w * 0.5f;
    ui_emit_quad(b,
                 x - pad,     y - pad,     -hw - pad, -hh - pad,
                 x + w + pad, y - pad,      hw + pad, -hh - pad,
                 x + w + pad, y + h + pad,  hw + pad,  hh + pad,
                 x - pad,     y + h + pad, -hw - pad,  hh + pad,
                 r, g, bl, a, hw, hh, fminf(hw, hh), 2.0f);
}

static void ui_arc_gauge(UiBatch *b, float cx, float cy, float rad, float thick,
                         float progress, float r, float g, float bl, float a)
{
    float ext = rad + thick + 2.5f;
    ui_emit_quad(b,
                 cx - ext, cy - ext, -ext, -ext,
                 cx + ext, cy - ext,  ext, -ext,
                 cx + ext, cy + ext,  ext,  ext,
                 cx - ext, cy + ext, -ext,  ext,
                 r, g, bl, a, rad, thick, clamp_f(progress, 0.0f, 1.0f), 3.0f);
}

static void ui_stroke(UiBatch *b, float x0, float y0, float x1, float y1,
                      float radius, float r, float g, float bl, float a)
{
    float dx = x1 - x0;
    float dy = y1 - y0;
    float len = hypotf(dx, dy);
    float ux = (len > 0.001f) ? (dx / len) : 1.0f;
    float uy = (len > 0.001f) ? (dy / len) : 0.0f;
    float nx = -uy;
    float ny = ux;
    float pad = radius + 1.4f;

    float sx0 = x0 - ux * pad;
    float sy0 = y0 - uy * pad;
    float sx1 = x1 + ux * pad;
    float sy1 = y1 + uy * pad;

    ui_emit_quad(b,
                 sx0 - nx * pad, sy0 - ny * pad, -pad,       -pad,
                 sx1 - nx * pad, sy1 - ny * pad,  len + pad, -pad,
                 sx1 + nx * pad, sy1 + ny * pad,  len + pad,  pad,
                 sx0 + nx * pad, sy0 + ny * pad, -pad,        pad,
                 r, g, bl, a, len, radius, 0.0f, 1.0f);
}

static void ui_neon_stroke(UiBatch *b, float x0, float y0, float x1, float y1,
                           float radius, float halo_scale,
                           float r, float g, float bl, float a)
{
    float dx = x1 - x0;
    float dy = y1 - y0;
    float len = hypotf(dx, dy);
    float ux = (len > 0.001f) ? (dx / len) : 1.0f;
    float uy = (len > 0.001f) ? (dy / len) : 0.0f;
    float nx = -uy;
    float ny = ux;
    float halo_decay = fmaxf(radius * fmaxf(halo_scale, 1.0f), 1.25f);
    /*
     * Size the quad to cover ui.frag mode 4's analytical discard threshold:
     * 0.52 * exp(-d / halo_decay) <= 0.002  =>  d >= halo_decay * 5.5607.
     */
    float pad = radius + halo_decay * 5.60f + 1.0f;

    float sx0 = x0 - ux * pad;
    float sy0 = y0 - uy * pad;
    float sx1 = x1 + ux * pad;
    float sy1 = y1 + uy * pad;

    ui_emit_quad(b,
                 sx0 - nx * pad, sy0 - ny * pad, -pad,       -pad,
                 sx1 - nx * pad, sy1 - ny * pad,  len + pad, -pad,
                 sx1 + nx * pad, sy1 + ny * pad,  len + pad,  pad,
                 sx0 + nx * pad, sy0 + ny * pad, -pad,        pad,
                 r, g, bl, a, len, radius, halo_scale, 4.0f);
}

static void ui_echo_arc(UiBatch *b, float cx, float cy, float rad, float thick,
                        float signed_half_span, float r, float g, float bl, float a)
{
    float halo_decay = fmaxf(thick * 1.8f, 1.5f);
    /*
     * Size the quad to cover ui.frag mode 5's analytical discard threshold:
     * 0.50 * exp(-d_ring / halo_decay) <= 0.002  =>  d_ring >= halo_decay * 5.5215.
     */
    float ext = rad + thick + halo_decay * 5.56f + 1.0f;
    ui_emit_quad(b,
                 cx - ext, cy - ext, -ext, -ext,
                 cx + ext, cy - ext,  ext, -ext,
                 cx + ext, cy + ext,  ext,  ext,
                 cx - ext, cy + ext, -ext,  ext,
                 r, g, bl, a, rad, thick, signed_half_span, 5.0f);
}

/*
 * Custom Sculpted Vector Display Glyphs for Hero Splash Logo:
 * Normalized (0..100, 0..100) per-character coordinates with multi-segment
 * rounded contours and inline bevels for "MARBLE" and "MADNESS".
 */
typedef struct LogoSeg {
    float x0, y0, x1, y1;
} LogoSeg;

static int logo_glyph_segs(char c, bool madness_style, LogoSeg out[10])
{
    #define L(a,b,c,d) (LogoSeg){(float)(a),(float)(b),(float)(c),(float)(d)}
    switch (c) {
    case 'M':
        if (madness_style) {
            /* Wide flared arcade M with dramatic outer legs and deep center V */
            out[0] = L(-8, 100,  10,   0);
            out[1] = L(10,   0,  50,  68);
            out[2] = L(50,  68,  90,   0);
            out[3] = L(90,   0, 108, 100);
            return 4;
        } else {
            out[0] = L( 0, 100,   6,   0);
            out[1] = L( 6,   0,  50,  62);
            out[2] = L(50,  62,  94,   0);
            out[3] = L(94,   0, 100, 100);
            return 4;
        }
    case 'A':
        out[0] = L( 0, 100,  38,   0);
        out[1] = L(38,   0,  62,   0);
        out[2] = L(62,   0, 100, 100);
        out[3] = L(18,  62,  82,  62);
        return 4;
    case 'R':
        out[0] = L( 4, 100,   4,   0);
        out[1] = L( 4,   0,  76,   0);
        out[2] = L(76,   0,  96,  16);
        out[3] = L(96,  16,  96,  38);
        out[4] = L(96,  38,  76,  52);
        out[5] = L(76,  52,   4,  52);
        out[6] = L(54,  52,  98, 100);
        return 7;
    case 'B':
        out[0] = L( 4, 100,   4,   0);
        out[1] = L( 4,   0,  74,   0);
        out[2] = L(74,   0,  94,  15);
        out[3] = L(94,  15,  94,  35);
        out[4] = L(94,  35,  74,  48);
        out[5] = L( 4,  48,  78,  48);
        out[6] = L(78,  48,  98,  64);
        out[7] = L(98,  64,  98,  85);
        out[8] = L(98,  85,  76, 100);
        out[9] = L(76, 100,   4, 100);
        return 10;
    case 'L':
        out[0] = L( 6,   0,   6, 100);
        out[1] = L( 6, 100,  96, 100);
        return 2;
    case 'E':
        out[0] = L(94,   0,   6,   0);
        out[1] = L( 6,   0,   6, 100);
        out[2] = L( 6, 100,  96, 100);
        out[3] = L( 6,  49,  76,  49);
        return 4;
    case 'D':
        out[0] = L( 4, 100,   4,   0);
        out[1] = L( 4,   0,  68,   0);
        out[2] = L(68,   0,  96,  24);
        out[3] = L(96,  24,  96,  76);
        out[4] = L(96,  76,  68, 100);
        out[5] = L(68, 100,   4, 100);
        return 6;
    case 'N':
        out[0] = L( 4, 100,   4,   0);
        out[1] = L( 4,   0,  96, 100);
        out[2] = L(96, 100,  96,   0);
        return 3;
    case 'S':
        out[0] = L(94,  14,  76,   0);
        out[1] = L(76,   0,  22,   0);
        out[2] = L(22,   0,   4,  16);
        out[3] = L( 4,  16,   4,  36);
        out[4] = L( 4,  36,  22,  49);
        out[5] = L(22,  49,  78,  51);
        out[6] = L(78,  51,  96,  65);
        out[7] = L(96,  65,  96,  85);
        out[8] = L(96,  85,  76, 100);
        out[9] = L(76, 100,   6,  88);
        return 10;
    default:
        return 0;
    }
    #undef L
}

static void draw_logo_word(UiBatch *b, const char *word, bool madness_style,
                           float center_x, float top_y, float char_w, float char_h,
                           float spacing, float shear_x, float tube_r,
                           float r_top, float g_top, float b_top,
                           float r_bot, float g_bot, float b_bot,
                           float r_glow, float g_glow, float b_glow)
{
    size_t len = strlen(word);
    float total_w = (float)len * char_w + (float)(len > 0 ? len - 1 : 0) * spacing;
    float start_x = center_x - total_w * 0.5f;
    size_t i;
    int pass;

    /*
     * Pass 0: Deep 3D Extruded Bevel Shadow
     * Pass 1: Single-Pass SDF Neon Tube (Outer Plasma Halo + Gradient Body + Incandescent Core)
     */
    (void)r_glow; (void)g_glow; (void)b_glow;
    for (pass = 0; pass < 2; ++pass) {
        for (i = 0; i < len; ++i) {
            LogoSeg segs[10];
            int count = logo_glyph_segs(word[i], madness_style, segs);
            float gx = start_x + (float)i * (char_w + spacing);
            int k;
            for (k = 0; k < count; ++k) {
                float u0 = segs[k].x0 * 0.01f;
                float v0 = segs[k].y0 * 0.01f;
                float u1 = segs[k].x1 * 0.01f;
                float v1 = segs[k].y1 * 0.01f;
                float vm = clamp_f((v0 + v1) * 0.5f, 0.0f, 1.0f);
                float x0 = gx + u0 * char_w + (0.5f - v0) * char_h * (-shear_x);
                float y0 = top_y + v0 * char_h;
                float x1 = gx + u1 * char_w + (0.5f - v1) * char_h * (-shear_x);
                float y1 = top_y + v1 * char_h;

                if (pass == 0) {
                    /* 3D Extruded Drop Shadow */
                    float ox = tube_r * 0.68f;
                    float oy = tube_r * 0.88f;
                    ui_stroke(b, x0 + ox, y0 + oy, x1 + ox, y1 + oy,
                              tube_r * 1.18f,
                              0.015f, 0.010f, 0.035f, 0.86f);
                } else {
                    /* Single-Pass Neon Laser Tube + Chrome Filament */
                    float cr = r_top + (r_bot - r_top) * vm;
                    float cg = g_top + (g_bot - g_top) * vm;
                    float cb = b_top + (b_bot - b_top) * vm;
                    ui_neon_stroke(b, x0, y0, x1, y1,
                                   tube_r * 0.96f, 1.35f,
                                   cr, cg, cb, 0.98f);
                }
            }
        }
    }
}

/*
 * Smooth Anti-Aliased Vector Stroke Font:
 * Coordinates on a normalized 4x6 grid:
 *   0=(0,0)  1=(2,0)  2=(4,0)
 *   3=(0,3)  4=(2,3)  5=(4,3)
 *   6=(0,6)  7=(2,6)  8=(4,6)
 */
typedef struct GlyphStroke {
    uint8_t a, b;
} GlyphStroke;

static int glyph_strokes(char c, GlyphStroke out[8])
{
    #define S(p0, p1) (GlyphStroke){p0, p1}
    if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
    switch (c) {
    case '0': out[0]=S(0,2); out[1]=S(2,8); out[2]=S(8,6); out[3]=S(6,0); out[4]=S(2,6); return 5;
    case '1': out[0]=S(3,1); out[1]=S(1,7); out[2]=S(6,8); return 3;
    case '2': out[0]=S(0,2); out[1]=S(2,5); out[2]=S(5,3); out[3]=S(3,6); out[4]=S(6,8); return 5;
    case '3': out[0]=S(0,2); out[1]=S(2,8); out[2]=S(8,6); out[3]=S(4,5); return 4;
    case '4': out[0]=S(0,3); out[1]=S(3,5); out[2]=S(2,8); return 3;
    case '5': out[0]=S(2,0); out[1]=S(0,3); out[2]=S(3,5); out[3]=S(5,8); out[4]=S(8,6); return 5;
    case '6': out[0]=S(2,0); out[1]=S(0,6); out[2]=S(6,8); out[3]=S(8,5); out[4]=S(5,3); return 5;
    case '7': out[0]=S(0,2); out[1]=S(2,7); return 2;
    case '8': out[0]=S(0,2); out[1]=S(2,8); out[2]=S(8,6); out[3]=S(6,0); out[4]=S(3,5); return 5;
    case '9': out[0]=S(5,3); out[1]=S(3,0); out[2]=S(0,2); out[3]=S(2,8); out[4]=S(8,6); return 5;
    case 'A': out[0]=S(6,3); out[1]=S(3,1); out[2]=S(1,5); out[3]=S(5,8); out[4]=S(3,5); return 5;
    case 'B': out[0]=S(0,6); out[1]=S(0,2); out[2]=S(2,5); out[3]=S(3,5); out[4]=S(5,8); out[5]=S(8,6); return 6;
    case 'C': out[0]=S(2,0); out[1]=S(0,6); out[2]=S(6,8); return 3;
    case 'D': out[0]=S(0,6); out[1]=S(0,1); out[2]=S(1,5); out[3]=S(5,7); out[4]=S(7,6); return 5;
    case 'E': out[0]=S(2,0); out[1]=S(0,6); out[2]=S(6,8); out[3]=S(3,4); return 4;
    case 'F': out[0]=S(2,0); out[1]=S(0,6); out[2]=S(3,4); return 3;
    case 'G': out[0]=S(2,0); out[1]=S(0,6); out[2]=S(6,8); out[3]=S(8,5); out[4]=S(5,4); return 5;
    case 'H': out[0]=S(0,6); out[1]=S(2,8); out[2]=S(3,5); return 3;
    case 'I': out[0]=S(0,2); out[1]=S(1,7); out[2]=S(6,8); return 3;
    case 'J': out[0]=S(2,8); out[1]=S(8,6); out[2]=S(6,3); return 3;
    case 'K': out[0]=S(0,6); out[1]=S(2,3); out[2]=S(3,8); return 3;
    case 'L': out[0]=S(0,6); out[1]=S(6,8); return 2;
    case 'M': out[0]=S(6,0); out[1]=S(0,4); out[2]=S(4,2); out[3]=S(2,8); return 4;
    case 'N': out[0]=S(6,0); out[1]=S(0,8); out[2]=S(8,2); return 3;
    case 'O': out[0]=S(0,2); out[1]=S(2,8); out[2]=S(8,6); out[3]=S(6,0); return 4;
    case 'P': out[0]=S(6,0); out[1]=S(0,2); out[2]=S(2,5); out[3]=S(5,3); return 4;
    case 'Q': out[0]=S(0,2); out[1]=S(2,8); out[2]=S(8,6); out[3]=S(6,0); out[4]=S(4,8); return 5;
    case 'R': out[0]=S(6,0); out[1]=S(0,2); out[2]=S(2,5); out[3]=S(5,3); out[4]=S(4,8); return 5;
    case 'S': out[0]=S(2,0); out[1]=S(0,3); out[2]=S(3,5); out[3]=S(5,8); out[4]=S(8,6); return 5;
    case 'T': out[0]=S(0,2); out[1]=S(1,7); return 2;
    case 'U': out[0]=S(0,6); out[1]=S(6,8); out[2]=S(8,2); return 3;
    case 'V': out[0]=S(0,7); out[1]=S(7,2); return 2;
    case 'W': out[0]=S(0,6); out[1]=S(6,4); out[2]=S(4,8); out[3]=S(8,2); return 4;
    case 'X': out[0]=S(0,8); out[1]=S(2,6); return 2;
    case 'Y': out[0]=S(0,4); out[1]=S(2,4); out[2]=S(4,7); return 3;
    case 'Z': out[0]=S(0,2); out[1]=S(2,6); out[2]=S(6,8); return 3;
    case '-': out[0]=S(3,5); return 1;
    case '/': out[0]=S(6,2); return 1;
    case '%': out[0]=S(6,2); out[1]=S(0,0); out[2]=S(8,8); return 3;
    case '.': out[0]=S(7,7); return 1;
    case ',': out[0]=S(7,6); return 1;
    case ':': out[0]=S(1,1); out[1]=S(7,7); return 2;
    case '!': out[0]=S(1,4); out[1]=S(7,7); return 2;
    case '<': out[0]=S(2,3); out[1]=S(3,8); return 2;
    case '>': out[0]=S(0,5); out[1]=S(5,6); return 2;
    case '+': out[0]=S(1,7); out[1]=S(3,5); return 2;
    case '#': out[0]=S(0,6); out[1]=S(2,8); out[2]=S(0,2); out[3]=S(6,8); return 4;
    default: return 0;
    }
    #undef S
}

static void ui_text(UiBatch *b, float x, float y, float scale, const char *text,
                    float r, float g, float bl, float a)
{
    static const float GX[9] = {0.0f, 2.0f, 4.0f, 0.0f, 2.0f, 4.0f, 0.0f, 2.0f, 4.0f};
    static const float GY[9] = {0.0f, 0.0f, 0.0f, 3.0f, 3.0f, 3.0f, 6.0f, 6.0f, 6.0f};
    size_t i;
    float adv = scale * 6.0f;
    float rad = fmaxf(0.85f, scale * 0.58f);

    for (i = 0; text[i] != '\0'; ++i) {
        GlyphStroke strokes[8];
        int count = glyph_strokes(text[i], strokes);
        float cx = x + (float)i * adv;
        int k;
        for (k = 0; k < count; ++k) {
            float x0 = cx + GX[strokes[k].a] * scale;
            float y0 = y  + GY[strokes[k].a] * scale;
            float x1 = cx + GX[strokes[k].b] * scale;
            float y1 = y  + GY[strokes[k].b] * scale;
            /* Soft drop shadow + anti-aliased vector capsule stroke */
            ui_stroke(b, x0 + scale * 0.35f, y0 + scale * 0.45f,
                         x1 + scale * 0.35f, y1 + scale * 0.45f,
                         rad * 1.1f, 0.01f, 0.015f, 0.025f, a * 0.68f);
            ui_stroke(b, x0, y0, x1, y1, rad, r, g, bl, a);
        }
    }
}

static float ui_text_width(float scale, const char *text)
{
    size_t n = strlen(text);
    if (n == 0) return 0.0f;
    return (float)(n - 1) * (scale * 6.0f) + scale * 4.0f;
}

static void ui_text_centered(UiBatch *b, float center_x, float y, float scale,
                             const char *text, float r, float g, float bl, float a)
{
    float w = ui_text_width(scale, text);
    ui_text(b, center_x - w * 0.5f, y, scale, text, r, g, bl, a);
}

static float compute_ui_layout_scale(int width, int height, bool splash_active)
{
    float w = fmaxf(1.0f, (float)width);
    float h = fmaxf(1.0f, (float)height);
    if (splash_active) {
        /*
         * Splash marquee + 45-degree corner/glyph neon halo quads span
         * ~926*s + 24px horizontally and are calibrated for s~1.0 at 1080p
         * and s~2/3 at 720p. Bound by both width and height so 640x360, 4:3,
         * ultrawide, and narrow resize windows never clip.
         */
        float sx = fmaxf(1.0f, w - 26.0f) / 940.0f;
        float sy = fmaxf(1.0f, h - 26.0f) / 1080.0f;
        return clamp_f(fminf(sx, sy), 0.15f, 2.5f);
    } else {
        float sx = fmaxf(1.0f, w - 18.0f) / 1120.0f;
        float sy = h / 1080.0f;
        return clamp_f(fminf(sx, sy), 0.15f, 2.5f);
    }
}

static void draw_splash_screen_ui(UiBatch *b, const RenderView *view,
                                  int width, int height, float s, float splash_t)
{
    float cx = (float)width * 0.5f;
    (void)view;

    /* --- 1. Top Arcade Neon Marquee Frame & Sculpted Logo --- */
    float mq_w = 860.0f * s;
    float mq_h = 212.0f * s;
    float mq_x = cx - mq_w * 0.5f;
    float mq_y = 38.0f * s + 12.0f;
    int ring_i;

    /* Translucent dark-space glass marquee backing + double neon frame */
    ui_glass_panel(b, mq_x, mq_y, mq_w, mq_h, 22.0f * s,
                   0.96f, 0.16f, 0.38f, 0.88f);

    /* Outer crimson-magenta laser frame & cyan corner brackets (inspired by 1984 arcade title box) */
    {
        float pad = 8.0f * s;
        float x0 = mq_x + pad, y0 = mq_y + pad;
        float x1 = mq_x + mq_w - pad, y1 = mq_y + mq_h - pad;
        float cr = 24.0f * s;
        ui_neon_stroke(b, x0 + cr, y0, x1 - cr, y0, 2.2f * s, 1.6f, 1.00f, 0.18f, 0.36f, 0.92f);
        ui_neon_stroke(b, x0 + cr, y1, x1 - cr, y1, 2.2f * s, 1.6f, 1.00f, 0.18f, 0.36f, 0.92f);
        ui_neon_stroke(b, x0, y0 + cr, x0, y1 - cr, 2.2f * s, 1.6f, 1.00f, 0.18f, 0.36f, 0.92f);
        ui_neon_stroke(b, x1, y0 + cr, x1, y1 - cr, 2.2f * s, 1.6f, 1.00f, 0.18f, 0.36f, 0.92f);

        /* Electric cyan chamfer corner brackets */
        ui_neon_stroke(b, x0, y0 + cr, x0 + cr, y0, 2.6f * s, 1.8f, 0.18f, 0.92f, 1.00f, 0.98f);
        ui_neon_stroke(b, x1 - cr, y0, x1, y0 + cr, 2.6f * s, 1.8f, 0.18f, 0.92f, 1.00f, 0.98f);
        ui_neon_stroke(b, x0, y1 - cr, x0 + cr, y1, 2.6f * s, 1.8f, 0.18f, 0.92f, 1.00f, 0.98f);
        ui_neon_stroke(b, x1 - cr, y1, x1, y1 - cr, 2.6f * s, 1.8f, 0.18f, 0.92f, 1.00f, 0.98f);
    }

    /* Symmetric Sonic Echo Wave Arcs: (((( MARBLE )))) */
    {
        float marble_y = mq_y + 28.0f * s;
        float marble_h = 68.0f * s;
        float arc_cy = marble_y + marble_h * 0.50f;
        float base_arc_x = 186.0f * s;
        float arc_rad = 66.0f * s;
        for (ring_i = 0; ring_i < 4; ++ring_i) {
            /* Parallel curved echo waves stepping outward from M and E */
            float wave_phase = fmodf(splash_t * 2.2f - (float)ring_i * 0.22f + 10.0f, 1.0f);
            float pulse = 0.58f + 0.42f * sinf(wave_phase * TAU_F);
            float step_x = base_arc_x + (float)ring_i * 18.0f * s;
            float thick = (3.6f - (float)ring_i * 0.35f) * s;
            float span = 0.60f - (float)ring_i * 0.055f;
            float cr = 0.26f + 0.40f * pulse;
            float cg = 0.72f + 0.26f * pulse;
            float cb = 1.00f;
            float ca = (0.96f - (float)ring_i * 0.14f) * (0.80f + 0.20f * pulse);
            /* Left (((( arcs */
            ui_echo_arc(b, cx - step_x, arc_cy, arc_rad, thick, -span, cr, cg, cb, ca);
            /* Right )))) arcs */
            ui_echo_arc(b, cx + step_x, arc_cy, arc_rad, thick,  span, cr, cg, cb, ca);
        }

        /* Top Tier: "MARBLE" in Ice-Cyan / Electric-Sapphire Neon Chrome */
        draw_logo_word(b, "MARBLE", false,
                       cx, marble_y, 58.0f * s, marble_h, 19.0f * s, 0.0f, 5.6f * s,
                       0.78f, 0.96f, 1.00f,   /* Top: Ice-Cyan Chrome */
                       0.24f, 0.56f, 1.00f,   /* Bot: Electric Sapphire */
                       0.12f, 0.78f, 1.00f);  /* Glow: Neon Cyan-Blue */
    }

    /* Bottom Tier: "MADNESS" in Forward-Raked Solar-Gold / Fiery-Amber / Neon-Magenta */
    {
        float madness_y = mq_y + 114.0f * s;
        float madness_h = 74.0f * s;
        draw_logo_word(b, "MADNESS", true,
                       cx + 4.0f * s, madness_y, 64.0f * s, madness_h, 18.0f * s, -0.20f, 5.8f * s,
                       1.00f, 0.92f, 0.28f,   /* Top: Incandescent Solar Gold */
                       1.00f, 0.26f, 0.14f,   /* Bot: Fiery Arcade Crimson-Orange */
                       1.00f, 0.18f, 0.54f);  /* Glow: Hot Neon Magenta-Amber */
    }

    /* --- 2. Lower Blinking Arcade "PRESS START" Banner --- */
    {
        float start_w = 500.0f * s;
        float start_h = 62.0f * s;
        float start_x = cx - start_w * 0.5f;
        float start_y = (float)height - 134.0f * s;

        /* 1.85 Hz dual-tone arcade blink (inspired by 1984 yellow/orange PUSH START flash) */
        float blink_wave = sinf(splash_t * (TAU_F * 1.85f));
        bool blink_bright = (blink_wave >= -0.15f);
        float pulse = 0.5f + 0.5f * blink_wave;
        float chev_shift = (4.0f + 6.0f * pulse) * s;

        ui_glass_panel(b, start_x, start_y, start_w, start_h, 18.0f * s,
                       blink_bright ? 1.00f : 0.78f,
                       blink_bright ? 0.82f : 0.36f,
                       blink_bright ? 0.22f : 0.10f,
                       0.94f);

        /* Pulsing left >> and right << neon arcade chevrons */
        {
            float cy_p = start_y + start_h * 0.5f;
            float lx = cx - 186.0f * s - chev_shift;
            float rx = cx + 186.0f * s + chev_shift;
            float ch = 13.0f * s, cw = 11.0f * s;
            float cr = blink_bright ? 0.20f : 0.92f;
            float cg = blink_bright ? 0.96f : 0.42f;
            float cb = blink_bright ? 1.00f : 0.12f;
            ui_neon_stroke(b, lx - cw, cy_p - ch, lx, cy_p, 2.4f * s, 1.6f, cr, cg, cb, 0.96f);
            ui_neon_stroke(b, lx, cy_p, lx - cw, cy_p + ch, 2.4f * s, 1.6f, cr, cg, cb, 0.96f);
            ui_neon_stroke(b, lx - cw * 2.2f, cy_p - ch, lx - cw * 1.2f, cy_p, 2.2f * s, 1.5f, cr, cg, cb, 0.75f);
            ui_neon_stroke(b, lx - cw * 1.2f, cy_p, lx - cw * 2.2f, cy_p + ch, 2.2f * s, 1.5f, cr, cg, cb, 0.75f);

            ui_neon_stroke(b, rx + cw, cy_p - ch, rx, cy_p, 2.4f * s, 1.6f, cr, cg, cb, 0.96f);
            ui_neon_stroke(b, rx, cy_p, rx + cw, cy_p + ch, 2.4f * s, 1.6f, cr, cg, cb, 0.96f);
            ui_neon_stroke(b, rx + cw * 2.2f, cy_p - ch, rx + cw * 1.2f, cy_p, 2.2f * s, 1.5f, cr, cg, cb, 0.75f);
            ui_neon_stroke(b, rx + cw * 1.2f, cy_p, rx + cw * 2.2f, cy_p + ch, 2.2f * s, 1.5f, cr, cg, cb, 0.75f);
        }

        if (blink_bright) {
            ui_text_centered(b, cx, start_y + 19.0f * s, 3.6f * s,
                             "PRESS  START",
                             1.00f, 0.94f, 0.28f, 1.00f);
        } else {
            /* Warm deep-amber off-beat state (remains readable while blinking) */
            ui_text_centered(b, cx, start_y + 19.0f * s, 3.6f * s,
                             "PRESS  START",
                             0.94f, 0.42f, 0.10f, 0.56f);
        }
    }

    /* --- 3. Minimal Arcade Credit Line, Personal Best & Race Selector --- */
    {
        float foot_y = (float)height - 48.0f * s;
        if (view != NULL && (view->best_score > 0u || view->best_race_time > 0.0f)) {
            char best_buf[128];
            if (view->best_race_time > 0.0f && view->best_score > 0u) {
                snprintf(best_buf, sizeof(best_buf),
                         "BEST TIME %05.2fS   BEST SCORE %07u",
                         view->best_race_time, view->best_score);
            } else if (view->best_race_time > 0.0f) {
                snprintf(best_buf, sizeof(best_buf), "BEST TIME %05.2fS",
                         view->best_race_time);
            } else {
                snprintf(best_buf, sizeof(best_buf), "BEST SCORE %07u",
                         view->best_score);
            }
            ui_text_centered(b, cx, (float)height - 190.0f * s, 1.45f * s,
                             best_buf, 0.52f, 0.94f, 0.88f, 0.90f);
        }
        if (view != NULL && view->level != NULL && view->level->has_arcade_race) {
            char race_buf[96];
            snprintf(race_buf, sizeof(race_buf), "<  RACE %u: %s  >",
                     (unsigned)view->level->arcade_race + 1u,
                     view->level->name);
            ui_text_centered(b, cx, (float)height - 162.0f * s, 1.75f * s,
                             race_buf, 1.00f, 0.86f, 0.34f, 0.96f);
        }
        ui_text_centered(b, cx, foot_y, 2.0f * s,
                         "FREE  PLAY",
                         0.38f, 0.86f, 1.00f, 0.96f);
    }
}

static float compute_course_stage_progress(const RenderView *view)
{
    if (view == NULL || view->level == NULL) return 0.0f;
    if (view->mode == GAME_FINISHED) return 1.0f;
    if (view->level->course != NULL &&
        view->level->course->route != NULL &&
        view->level->course->route_count >= 2) {
        const NativeCourseAsset *course = view->level->course;
        float mx = view->marble_position.x;
        float my = view->marble_position.y;
        float mz = view->marble_position.z - view->marble_radius;
        float total_arc = 0.0f;
        float best_arc = 0.0f;
        float best_d2 = 1e30f;
        size_t k;

        for (k = 0; k + 1 < course->route_count; ++k) {
            const NativeCourseRouteNode *n0 = &course->route[k];
            const NativeCourseRouteNode *n1 = &course->route[k + 1];
            float x0 = native_course_q_to_float(n0->x_q);
            float y0 = native_course_q_to_float(n0->y_q);
            float z0 = native_course_q_to_float(n0->z_q);
            float x1 = native_course_q_to_float(n1->x_q);
            float y1 = native_course_q_to_float(n1->y_q);
            float z1 = native_course_q_to_float(n1->z_q);
            float vx = x1 - x0;
            float vy = y1 - y0;
            float seg_len = hypotf(vx, vy);
            float seg_w = fminf(seg_len, 2.5f);
            float denom = vx * vx + vy * vy;
            float t = denom > 1e-6f
                          ? clamp_f(((mx - x0) * vx + (my - y0) * vy) / denom,
                                    0.0f, 1.0f)
                          : 0.0f;
            float px = x0 + t * vx;
            float py = y0 + t * vy;
            float pz = z0 + t * (z1 - z0);
            float dx = mx - px;
            float dy = my - py;
            float dz = mz - pz;
            float d2 = dx * dx + dy * dy + 0.18f * dz * dz;
            if (d2 < best_d2) {
                best_d2 = d2;
                best_arc = total_arc + t * seg_w;
            }
            total_arc += seg_w;
        }
        return total_arc > 1e-4f ? clamp_f(best_arc / total_arc, 0.0f, 1.0f)
                                 : 0.0f;
    }
    if (view->level->surface_count > 1) {
        return clamp_f((float)view->current_surface /
                           (float)(view->level->surface_count - 1),
                       0.0f, 1.0f);
    }
    return 0.0f;
}

static uint32_t build_hud_vertices(HdGpuState *st, const RenderView *view,
                                   int width, int height,
                                   bool splash_active, float splash_t)
{
    UiBatch b;
    char buf[128];
    float s = compute_ui_layout_scale(width, height, splash_active);
    float margin = 24.0f * s;
    float panel_h = 72.0f * s;
    float left_w = 368.0f * s;
    float center_w = 276.0f * s;
    float right_w = 384.0f * s;
    float center_x = (float)width * 0.5f - center_w * 0.5f;
    float right_x = (float)width - margin - right_w;
    float speed = hypotf(view->marble_velocity.x, view->marble_velocity.y);
    float progress = 0.0f;
    float time_ratio = clamp_f(view->time_remaining / fmaxf(1.0f, view->level->time_limit), 0.0f, 1.0f);

    b.verts = SDL_MapGPUTransferBuffer(st->device, st->tb_ui, true);
    b.count = 0;
    if (b.verts == NULL) return 0;

    if (splash_active) {
        draw_splash_screen_ui(&b, view, width, height, s, splash_t);
        SDL_UnmapGPUTransferBuffer(st->device, st->tb_ui);
        return b.count;
    }

    progress = compute_course_stage_progress(view);

    bool retro = (g_visual_style == HD_STYLE_RETRO_1984);
    float panel_rad = retro ? 3.0f * s : 16.0f * s;
    float center_rad = retro ? 3.0f * s : 18.0f * s;
    float modal_rad = retro ? 4.0f * s : 20.0f * s;

    /* Left Glassmorphic Capsule: Course Name & Progress Pill */
    ui_glass_panel(&b, margin, margin, left_w, panel_h, panel_rad,
                   retro ? 0.96f : 0.88f, retro ? 0.78f : 0.70f,
                   retro ? 0.20f : 0.34f, 0.95f);
    ui_text(&b, margin + 22.0f * s, margin + 15.0f * s, 2.4f * s, view->level->name,
            retro ? 0.98f : 0.98f, retro ? 0.96f : 0.95f,
            retro ? 0.84f : 0.88f, 1.0f);
    snprintf(buf, sizeof(buf), "STAGE %3d%%", (int)(progress * 100.0f + 0.5f));
    ui_text(&b, margin + 22.0f * s, margin + 44.0f * s, 1.65f * s, buf,
            0.78f, 0.82f, 0.88f, 0.92f);
    ui_pill_bar(&b, margin + 156.0f * s, margin + 46.0f * s, 188.0f * s, 9.0f * s,
                0.14f, 0.17f, 0.22f, 0.92f);
    ui_pill_bar(&b, margin + 156.0f * s, margin + 46.0f * s, fmaxf(10.0f * s, 188.0f * s * progress), 9.0f * s,
                retro ? 0.98f : 0.95f, retro ? 0.80f : 0.72f,
                retro ? 0.18f : 0.26f, 1.0f);

    /* Center Glassmorphic Capsule: Circular Chronometer Gauge + Digital Readout */
    ui_glass_panel(&b, center_x, margin, center_w, panel_h, center_rad,
                   time_ratio < 0.22f ? 0.96f : (retro ? 0.96f : 0.90f),
                   time_ratio < 0.22f ? 0.32f : (retro ? 0.78f : 0.72f),
                   time_ratio < 0.22f ? 0.32f : (retro ? 0.20f : 0.30f), 0.96f);
    ui_arc_gauge(&b, center_x + 38.0f * s, margin + 36.0f * s, 20.0f * s, 3.6f * s, time_ratio,
                 time_ratio < 0.22f ? 0.98f : 0.95f,
                 time_ratio < 0.22f ? 0.32f : 0.76f,
                 0.28f, 1.0f);
    ui_text(&b, center_x + 72.0f * s, margin + 14.0f * s, 1.55f * s, "CHRONO",
            0.76f, 0.80f, 0.86f, 0.88f);
    snprintf(buf, sizeof(buf), "%05.1f", view->time_remaining);
    ui_text(&b, center_x + 72.0f * s, margin + 33.0f * s, 3.4f * s, buf,
            0.99f, time_ratio < 0.22f ? 0.42f : 0.90f, time_ratio < 0.22f ? 0.42f : 0.52f, 1.0f);

    /* Right Glassmorphic Capsule: Tachometer Arc, Score, Speed & Falls */
    ui_glass_panel(&b, right_x, margin, right_w, panel_h, panel_rad,
                   retro ? 0.28f : 0.32f, retro ? 0.88f : 0.78f,
                   retro ? 0.94f : 0.96f, 0.95f);
    ui_arc_gauge(&b, right_x + 36.0f * s, margin + 36.0f * s, 20.0f * s, 3.6f * s,
                 clamp_f(speed / 12.0f, 0.04f, 1.0f), 0.28f, 0.86f, 1.0f, 1.0f);
    snprintf(buf, sizeof(buf), "SCORE %07u", view->score);
    ui_text(&b, right_x + 68.0f * s, margin + 15.0f * s, 2.05f * s, buf,
            0.94f, 0.97f, 1.0f, 1.0f);
    if (SDL_getenv("MARBLE_HUD_DEBUG") != NULL) {
        snprintf(buf, sizeof(buf), "SPD %4.1f  FALLS %u  %.1f MS",
                 speed, view->falls, st->smooth_frame_ms);
    } else {
        snprintf(buf, sizeof(buf), "SPD %4.1f  FALLS %u", speed, view->falls);
    }
    ui_text(&b, right_x + 68.0f * s, margin + 44.0f * s, 1.65f * s, buf,
            0.68f, 0.86f, 0.96f, 0.92f);

    if (view->mode == GAME_PLAYING && view->paused) {
        float mw = 610.0f * s, mh = 118.0f * s;
        float mx = (float)width * 0.5f - mw * 0.5f;
        float my = (float)height * 0.44f;
        ui_glass_panel(&b, mx, my, mw, mh, modal_rad, 0.34f, 0.82f, 0.98f, 0.97f);
        ui_text_centered(&b, (float)width * 0.5f, my + 24.0f * s, 3.0f * s,
                         "GAME  PAUSED", 0.98f, 0.94f, 0.62f, 1.0f);
        ui_text_centered(&b, (float)width * 0.5f, my + 74.0f * s, 1.55f * s,
                         "P/Y RESUME  R/X RESTART  C CAM  V RETRO  B TITLE",
                         0.84f, 0.92f, 0.98f, 0.95f);
    } else if (view->mode == GAME_PLAYING && view->countdown_time > 0.0f) {
        bool has_carry = view->time_carried > 0.05f;
        float mw = has_carry ? 360.0f * s : 320.0f * s;
        float mh = has_carry ? 92.0f * s : 68.0f * s;
        float mx = (float)width * 0.5f - mw * 0.5f;
        float my = margin + panel_h + 18.0f * s;
        int sec = (int)ceilf(view->countdown_time);
        ui_glass_panel(&b, mx, my, mw, mh, 18.0f * s, 0.94f, 0.74f, 0.32f, 0.96f);
        snprintf(buf, sizeof(buf), "GET READY   %d", sec);
        ui_text_centered(&b, (float)width * 0.5f, my + (has_carry ? 18.0f : 22.0f) * s,
                         2.8f * s, buf, 0.99f, 0.90f, 0.46f, 1.0f);
        if (has_carry) {
            snprintf(buf, sizeof(buf), "BONUS CARRIED  +%04.1fS", view->time_carried);
            ui_text_centered(&b, (float)width * 0.5f, my + 56.0f * s, 1.75f * s,
                             buf, 0.42f, 0.98f, 0.82f, 1.0f);
        }
    } else if (view->mode == GAME_PLAYING && view->race_start_cue_time > 0.0f) {
        float mw = 240.0f * s, mh = 64.0f * s;
        float mx = (float)width * 0.5f - mw * 0.5f;
        float my = margin + panel_h + 18.0f * s;
        ui_glass_panel(&b, mx, my, mw, mh, 18.0f * s, 0.36f, 0.94f, 0.66f, 0.96f);
        ui_text(&b, mx + 66.0f * s, my + 20.0f * s, 2.8f * s, "ROLL!",
                0.76f, 1.0f, 0.86f, 1.0f);
    } else if (view->mode == GAME_FINISHED || view->mode == GAME_TIME_UP) {
        float mw = 650.0f * s, mh = 124.0f * s;
        float mx = (float)width * 0.5f - mw * 0.5f;
        float my = (float)height * 0.75f;
        char sub[128];
        ui_glass_panel(&b, mx, my, mw, mh, 20.0f * s, 0.92f, 0.74f, 0.34f, 0.96f);
        if (view->mode == GAME_FINISHED && view->has_next_race) {
            int carry_s = (int)(fmaxf(0.0f, view->time_remaining) + 0.5f);
            snprintf(buf, sizeof(buf), "RACE CLEAR  %05.2fS   CARRY +%02dS",
                     view->finish_time, carry_s);
            if (view->new_record) {
                snprintf(sub, sizeof(sub),
                         "NEW RECORD!  SCORE %07u  -  PRESS START", view->score);
            } else {
                snprintf(sub, sizeof(sub),
                         "SCORE %07u  -  PRESS START FOR NEXT RACE", view->score);
            }
        } else if (view->mode == GAME_FINISHED && view->level != NULL &&
                   view->level->has_arcade_race &&
                   view->level->arcade_race == 5u) {
            snprintf(buf, sizeof(buf), "ALL 6 RACES COMPLETE!   CHAMPION!");
            if (view->new_record) {
                snprintf(sub, sizeof(sub),
                         "NEW RECORD!  FINAL SCORE %07u  -  PRESS START",
                         view->score);
            } else {
                snprintf(sub, sizeof(sub), "FINAL SCORE %07u  -  PRESS START",
                         view->score);
            }
        } else if (view->mode == GAME_FINISHED) {
            snprintf(buf, sizeof(buf), "COURSE COMPLETE   %05.2f SEC",
                     view->finish_time);
            snprintf(sub, sizeof(sub), "PRESS START OR ENTER TO RACE AGAIN");
        } else {
            int pct = (int)(progress * 100.0f + 0.5f);
            snprintf(buf, sizeof(buf), "TIME EXPIRED   STAGE %d%%   SCORE %07u",
                     pct, view->score);
            snprintf(sub, sizeof(sub),
                     "START RETRY   DPAD / LB RB RACE   B TITLE");
        }
        ui_text_centered(&b, (float)width * 0.5f, my + 26.0f * s, 2.35f * s,
                         buf, 0.98f, 0.90f, 0.54f, 1.0f);
        ui_text_centered(&b, (float)width * 0.5f, my + 76.0f * s, 1.70f * s,
                         sub, 0.86f, 0.92f, 0.96f, 0.94f);
    }

    if ((view->hud_toast != NULL && view->hud_toast_alpha > 0.02f) ||
        view->audio_muted) {
        const char *pill =
            (view->hud_toast != NULL && view->hud_toast_alpha > 0.02f)
                ? view->hud_toast
                : "MUTED (M)";
        float pa =
            (view->hud_toast != NULL && view->hud_toast_alpha > 0.02f)
                ? view->hud_toast_alpha
                : 0.78f;
        float pw = 216.0f * s;
        float ph = 34.0f * s;
        float px = (float)width - margin - pw;
        float py = (float)height - margin - ph;
        ui_glass_panel(&b, px, py, pw, ph, 12.0f * s, 0.34f, 0.84f, 0.98f,
                       0.92f * pa);
        ui_text_centered(&b, px + pw * 0.5f, py + 11.0f * s, 1.45f * s, pill,
                         0.88f, 0.96f, 1.0f, pa);
    }

    SDL_UnmapGPUTransferBuffer(st->device, st->tb_ui);
    return b.count;
}

bool hd_gpu_parse_splash_preview_time(const char *text, float *out_seconds)
{
    char *endptr = NULL;
    float value;

    if (text == NULL || out_seconds == NULL || text[0] == '\0') {
        return false;
    }
    if (isspace((unsigned char)text[0]) || text[0] == '-' || text[0] == '+') {
        return false;
    }
    errno = 0;
    value = strtof(text, &endptr);
    if (endptr == text || endptr == NULL || *endptr != '\0' ||
        errno == ERANGE || !isfinite(value) || signbit(value) != 0 ||
        value < 0.0f || value > 3600.0f) {
        return false;
    }
    *out_seconds = value;
    return true;
}

bool hd_gpu_parse_pose_preview(const char *text,
                               float *out_x_cells,
                               float *out_y_cells,
                               float *out_z_world,
                               bool *out_has_z)
{
    char *endptr = NULL;
    const char *p;
    float x_val, y_val, z_val = 0.0f;
    bool has_z = false;

    if (text == NULL || out_x_cells == NULL || out_y_cells == NULL ||
        out_z_world == NULL || out_has_z == NULL || text[0] == '\0') {
        return false;
    }
    if (isspace((unsigned char)text[0]) || text[0] == '-' || text[0] == '+') {
        return false;
    }
    errno = 0;
    x_val = strtof(text, &endptr);
    if (endptr == text || endptr == NULL || *endptr != ',' ||
        errno == ERANGE || !isfinite(x_val) || signbit(x_val) != 0 ||
        x_val < 0.0f || x_val > 512.0f) {
        return false;
    }
    p = endptr + 1;
    if (p[0] == '\0' || isspace((unsigned char)p[0]) || p[0] == '-' || p[0] == '+') {
        return false;
    }
    errno = 0;
    y_val = strtof(p, &endptr);
    if (endptr == p || endptr == NULL ||
        (*endptr != '\0' && *endptr != ',') ||
        errno == ERANGE || !isfinite(y_val) || signbit(y_val) != 0 ||
        y_val < 0.0f || y_val > 512.0f) {
        return false;
    }
    if (*endptr == ',') {
        p = endptr + 1;
        if (p[0] == '\0' || isspace((unsigned char)p[0])) {
            return false;
        }
        errno = 0;
        z_val = strtof(p, &endptr);
        if (endptr == p || endptr == NULL || *endptr != '\0' ||
            errno == ERANGE || !isfinite(z_val) ||
            z_val < -64.0f || z_val > 64.0f) {
            return false;
        }
        has_z = true;
    }
    *out_x_cells = x_val;
    *out_y_cells = y_val;
    *out_z_world = z_val;
    *out_has_z = has_z;
    return true;
}

static bool hd_gpu_parse_shatter_preview(const char *text, float *out_u)
{
    char *endptr = NULL;
    float value;

    if (text == NULL || out_u == NULL || text[0] == '\0') {
        return false;
    }
    if (isspace((unsigned char)text[0]) || text[0] == '-' || text[0] == '+') {
        return false;
    }
    errno = 0;
    value = strtof(text, &endptr);
    if (endptr == text || endptr == NULL || *endptr != '\0' ||
        errno == ERANGE || !isfinite(value) || signbit(value) != 0) {
        return false;
    }
    *out_u = clamp_f(value, 0.0f, 0.99f);
    return true;
}

float hd_gpu_marble_depth_bias_meters(float marble_radius)
{
    if (!isfinite(marble_radius) || marble_radius <= 0.0f) {
        return 0.0f;
    }
    return fminf(0.40f * marble_radius, 0.062f);
}

static bool ray_triangle_hit_t(Vec3 ro, Vec3 rd, Vec3 v0, Vec3 v1, Vec3 v2,
                               float *out_t)
{
    Vec3 e1 = {v1.x - v0.x, v1.y - v0.y, v1.z - v0.z};
    Vec3 e2 = {v2.x - v0.x, v2.y - v0.y, v2.z - v0.z};
    Vec3 h = {
        rd.y * e2.z - rd.z * e2.y,
        rd.z * e2.x - rd.x * e2.z,
        rd.x * e2.y - rd.y * e2.x,
    };
    float a = e1.x * h.x + e1.y * h.y + e1.z * h.z;
    float f, u, v, t;
    Vec3 s, q;

    if (fabsf(a) < 1e-7f) return false;
    f = 1.0f / a;
    s = (Vec3){ro.x - v0.x, ro.y - v0.y, ro.z - v0.z};
    u = f * (s.x * h.x + s.y * h.y + s.z * h.z);
    if (u < -1e-5f || u > 1.0f + 1e-5f) return false;
    q = (Vec3){
        s.y * e1.z - s.z * e1.y,
        s.z * e1.x - s.x * e1.z,
        s.x * e1.y - s.y * e1.x,
    };
    v = f * (rd.x * q.x + rd.y * q.y + rd.z * q.z);
    if (v < -1e-5f || u + v > 1.0f + 1e-5f) return false;
    t = f * (e2.x * q.x + e2.y * q.y + e2.z * q.z);
    if (t <= 1e-4f) return false;
    *out_t = t;
    return true;
}

bool hd_gpu_probe_marble_depth_occlusion(const RenderView *view,
                                         HdCameraProfile profile,
                                         Vec3 marble_center,
                                         float marble_radius,
                                         HdGpuMarbleDepthProbe *probe)
{
    const NativeLevel *level;
    const NativeCourseAsset *course;
    const NativeCourseCornerOverlay *overlay = NULL;
    MeshBuilder mb;
    float cam_scale, depth_bias;
    Vec3 eye_off, ro, fwd, up_ref, right, up;
    float f_len, r_len;
    int iy, ix;

    if (probe == NULL) return false;
    memset(probe, 0, sizeof(*probe));
    if (view == NULL || view->level == NULL ||
        (view->level->course == NULL && view->level->surface_count == 0u) ||
        !isfinite(marble_center.x) || !isfinite(marble_center.y) ||
        !isfinite(marble_center.z) || !isfinite(marble_radius) ||
        marble_radius <= 0.01f) {
        return false;
    }

    level = view->level;
    course = level->course;
    if (course != NULL) {
        overlay = render_view_course_overlay(view, course, false);
    }

    mb.verts = malloc(MAX_COURSE_VERTS * sizeof(CourseVertex));
    mb.indices = malloc(MAX_COURSE_INDICES * sizeof(uint32_t));
    mb.vcount = 0;
    mb.icount = 0;
    mb.probe = NULL;
    if (mb.verts == NULL || mb.indices == NULL) {
        free(mb.verts);
        free(mb.indices);
        return false;
    }
    if (course != NULL) {
        mb_build_native_course_asset(&mb, level, course, overlay);
    } else {
        mb_build_legacy_level_surfaces(&mb, level);
    }
    apply_course_mesh_render_z_scale(&mb);
    marble_center = hd_gpu_render_sphere_center(marble_center, marble_radius);

    cam_scale = hd_gpu_camera_distance_scale(profile, marble_radius, 0.0f);
    eye_off = hd_gpu_camera_eye_offset(profile, cam_scale);
    ro = (Vec3){
        marble_center.x + eye_off.x,
        marble_center.y + eye_off.y,
        (marble_center.z - marble_radius) + eye_off.z,
    };
    fwd = (Vec3){-eye_off.x, -eye_off.y, -eye_off.z};
    f_len = sqrtf(fwd.x * fwd.x + fwd.y * fwd.y + fwd.z * fwd.z);
    if (f_len <= 1e-5f) {
        free(mb.verts);
        free(mb.indices);
        return false;
    }
    fwd.x /= f_len;
    fwd.y /= f_len;
    fwd.z /= f_len;
    up_ref = (Vec3){0.0f, 0.0f, 1.0f};
    right = (Vec3){
        fwd.y * up_ref.z - fwd.z * up_ref.y,
        fwd.z * up_ref.x - fwd.x * up_ref.z,
        fwd.x * up_ref.y - fwd.y * up_ref.x,
    };
    r_len = sqrtf(right.x * right.x + right.y * right.y + right.z * right.z);
    right.x /= r_len;
    right.y /= r_len;
    right.z /= r_len;
    up = (Vec3){
        right.y * fwd.z - right.z * fwd.y,
        right.z * fwd.x - right.x * fwd.z,
        right.x * fwd.y - right.y * fwd.x,
    };

    depth_bias = hd_gpu_marble_depth_bias_meters(marble_radius);
    probe->depth_bias_meters = depth_bias;

    for (iy = -10; iy <= 10; ++iy) {
        for (ix = -10; ix <= 10; ++ix) {
            float u = (float)ix / 10.0f;
            float v = (float)iy / 10.0f;
            Vec3 aim, rd, oc;
            float rd_len, b, c, h, t_sphere, min_t_tri;
            uint32_t ti;

            if (u * u + v * v > 0.96f * 0.96f) continue;
            aim = (Vec3){
                marble_center.x + (right.x * u + up.x * v) * marble_radius,
                marble_center.y + (right.y * u + up.y * v) * marble_radius,
                marble_center.z + (right.z * u + up.z * v) * marble_radius,
            };
            rd = (Vec3){aim.x - ro.x, aim.y - ro.y, aim.z - ro.z};
            rd_len = sqrtf(rd.x * rd.x + rd.y * rd.y + rd.z * rd.z);
            rd.x /= rd_len;
            rd.y /= rd_len;
            rd.z /= rd_len;

            oc = (Vec3){
                ro.x - marble_center.x,
                ro.y - marble_center.y,
                ro.z - marble_center.z,
            };
            b = oc.x * rd.x + oc.y * rd.y + oc.z * rd.z;
            c = (oc.x * oc.x + oc.y * oc.y + oc.z * oc.z) -
                marble_radius * marble_radius;
            h = b * b - c;
            if (h < 0.0f) continue;
            t_sphere = -b - sqrtf(h);
            if (t_sphere <= 0.0f) continue;

            ++probe->sample_ray_count;
            min_t_tri = 1e9f;
            for (ti = 0; ti + 2u < mb.icount; ti += 3u) {
                const CourseVertex *cv0 = &mb.verts[mb.indices[ti]];
                const CourseVertex *cv1 = &mb.verts[mb.indices[ti + 1u]];
                const CourseVertex *cv2 = &mb.verts[mb.indices[ti + 2u]];
                float t_hit;
                /* Exclude only enclosing skybox triangles (mat 7). */
                if (fabsf(cv0->mat - 7.0f) < 0.1f) continue;
                if (ray_triangle_hit_t(ro, rd,
                                       (Vec3){cv0->x, cv0->y, cv0->z},
                                       (Vec3){cv1->x, cv1->y, cv1->z},
                                       (Vec3){cv2->x, cv2->y, cv2->z},
                                       &t_hit) &&
                    t_hit < min_t_tri) {
                    min_t_tri = t_hit;
                }
            }
            if (min_t_tri < t_sphere - 1e-4f) {
                float dt = t_sphere - min_t_tri;
                float eff_bias = fminf(depth_bias, t_sphere * 0.5f);
                ++probe->unbiased_occluded_rays;
                if (dt > probe->max_occlusion_depth_meters) {
                    probe->max_occlusion_depth_meters = dt;
                }
                if (min_t_tri < (t_sphere - eff_bias) - 1e-4f) {
                    ++probe->biased_occluded_rays;
                }
            }
        }
    }

    free(mb.verts);
    free(mb.indices);
    return probe->sample_ray_count > 0u;
}

static size_t visible_authoritative_hazard_slots(const RenderView *view,
                                                 bool look_target_mode,
                                                 bool splash_active)
{
    size_t visible_hazards;
    if (look_target_mode || splash_active || view == NULL ||
        view->level == NULL || view->hazards == NULL) {
        return 0u;
    }
    visible_hazards = view->hazard_count;
    if (visible_hazards > NATIVE_GAME_MAX_HAZARDS) {
        visible_hazards = NATIVE_GAME_MAX_HAZARDS;
    }
    if (view->level->hazards != NULL &&
        visible_hazards > view->level->hazard_count) {
        visible_hazards = view->level->hazard_count;
    }
    return visible_hazards;
}

static uint32_t count_rendered_authoritative_hazards(const RenderView *view,
                                                     bool look_target_mode,
                                                     bool splash_active)
{
    size_t slots = visible_authoritative_hazard_slots(view, look_target_mode,
                                                      splash_active);
    size_t i;
    uint32_t active = 0u;
    for (i = 0; i < slots; ++i) {
        if (view->hazards[i].active) {
            ++active;
        }
    }
    return active;
}

typedef struct SplashScenePose {
    Vec3 marble_pos;
    float marble_radius;
    Quaternion marble_quat;
    float ground_z;
    float speed;
    Vec3 trail_pos[4];
    float trail_strength[4];
    bool has_steelie;
    Vec3 steelie_pos;
    float steelie_rad;
    float camera_distance_scale;
    Vec3 camera_target;
    Vec3 camera_eye_offset;
    Vec3 camera_eye;
} SplashScenePose;

static bool camera_rendered_floor(const RenderView *view, float x, float y,
                                  float *height, NativeFaceRef *face,
                                  bool *dynamic_overlay)
{
    const NativeLevel *level;
    const NativeCourseAsset *course;
    const NativeCourseCornerOverlay *overlay = NULL;
    NativeCourseTopSample sample;

    if (view == NULL || view->level == NULL || height == NULL ||
        !isfinite(x) || !isfinite(y)) {
        return false;
    }
    level = view->level;
    course = level->course;
    if (course == NULL) {
        if (!native_level_height(level, x, y, height, NULL)) return false;
        if (face != NULL) *face = native_course_invalid_face_ref();
        if (dynamic_overlay != NULL) *dynamic_overlay = false;
        return isfinite(*height);
    }
    if (view->course_overlays_valid) {
        overlay = render_view_course_overlay(view, course, false);
        if (overlay == NULL) return false;
    }
    if (!native_course_find_visible_top_with_overlay(
            course, overlay, x, y, &sample) || !isfinite(sample.height)) {
        return false;
    }
    *height = (float)sample.height;
    if (face != NULL) *face = sample.ref;
    if (dynamic_overlay != NULL) *dynamic_overlay = overlay != NULL;
    return true;
}

bool hd_gpu_probe_camera_floor(const RenderView *view, float x, float y,
                               bool held_height_valid, float held_height,
                               HdGpuCameraFloorProbe *probe)
{
    HdGpuCameraFloorProbe resolved = {0};

    if (probe == NULL || view == NULL || view->level == NULL ||
        !isfinite(x) || !isfinite(y)) {
        return false;
    }
    resolved.face = native_course_invalid_face_ref();
    if (camera_rendered_floor(view, x, y, &resolved.height,
                              &resolved.face,
                              &resolved.dynamic_overlay)) {
        resolved.source = HD_GPU_CAMERA_FLOOR_RENDERED;
        *probe = resolved;
        return true;
    }
    if (held_height_valid && isfinite(held_height)) {
        resolved.height = held_height;
        resolved.source = HD_GPU_CAMERA_FLOOR_HELD;
        *probe = resolved;
        return true;
    }
    if (camera_rendered_floor(view, view->level->spawn.x,
                              view->level->spawn.y, &resolved.height,
                              &resolved.face,
                              &resolved.dynamic_overlay)) {
        resolved.source = HD_GPU_CAMERA_FLOOR_ANCHOR;
        *probe = resolved;
        return true;
    }
    if (isfinite(view->level->spawn.z)) {
        resolved.height = view->level->spawn.z;
        resolved.source = HD_GPU_CAMERA_FLOOR_ANCHOR;
        *probe = resolved;
        return true;
    }
    return false;
}

bool hd_gpu_camera_floor_hold_allowed(const NativeLevel *held_level,
                                      const RenderView *view,
                                      bool held_height_valid,
                                      bool presentation_override)
{
    return held_height_valid && view != NULL && view->level != NULL &&
           held_level == view->level && !presentation_override &&
           isfinite(view->elapsed) && view->elapsed >= 0.05f &&
           isfinite(view->respawn_cue_time) &&
           view->respawn_cue_time <= 0.40f;
}

static bool compute_splash_scene_pose(const RenderView *view,
                                      HdCameraProfile profile,
                                      float splash_t,
                                      SplashScenePose *out)
{
    bool is_real_course;
    float level_radius;
    float base_x = 19.3f, base_y = 5.45f, base_z = 10.0f;
    float test_z = 0.0f;
    float w;
    float mx, my, mz, vx, vy;
    float roll_ang, ca, sa, vlen;
    float qx, qy, qz, qw, qlen;
    float pullback, cam_scale;
    Vec3 target, eye_offset;
    int tr_k;

    if (view == NULL || view->level == NULL || out == NULL ||
        !isfinite(splash_t) || splash_t < 0.0f) {
        return false;
    }
    if (profile < HD_CAMERA_ARCADE || profile > HD_CAMERA_LEGACY) {
        profile = HD_CAMERA_ARCADE;
    }
    memset(out, 0, sizeof(*out));
    is_real_course = (view->level->course != NULL);
    level_radius = (isfinite(view->marble_radius) && view->marble_radius > 0.01f)
                       ? view->marble_radius
                       : 0.72f;
    w = splash_t * 1.15f;

    if (is_real_course) {
        HdGpuCameraFloorProbe floor;
        float r_scale = level_radius / 0.72f;
        base_x = view->level->spawn.x + 0.22f;
        base_y = view->level->spawn.y + 0.22f;
        base_z = view->level->spawn.z;
        if (hd_gpu_probe_camera_floor(view, base_x, base_y, false, 0.0f,
                                      &floor)) {
            base_z = floor.height;
        }
        mx = base_x + 0.95f * r_scale * cosf(w);
        my = base_y + 0.55f * r_scale * sinf(2.0f * w);
        mz = base_z;
        if (hd_gpu_probe_camera_floor(view, mx, my, false, 0.0f,
                                      &floor)) {
            mz = floor.height;
        }
        vx = -0.95f * r_scale * 1.15f * sinf(w);
        vy =  0.55f * r_scale * 2.30f * cosf(2.0f * w);
    } else if (view->level == native_practice_level()) {
        mx = 19.0f + 0.08f * cosf(w);
        my = 5.4f  + 0.08f * sinf(w);
        mz = 10.0f;
        native_level_height(view->level, mx, my, &mz, NULL);
        base_z = mz;
        vx = 0.85f;
        vy = 0.80f;
    } else {
        if (view->level->surface_count >= 3) {
            const CourseSurface *s2 = &view->level->surfaces[2];
            base_x = (s2->x0 + s2->x1) * 0.5f;
            base_y = (s2->y0 + s2->y1) * 0.5f;
            base_z = s2->z;
        } else {
            base_x = view->level->spawn.x;
            base_y = view->level->spawn.y;
            base_z = view->level->spawn.z;
        }
        if (native_level_height(view->level, base_x, base_y, &test_z, NULL)) {
            base_z = test_z;
        }
        mx = base_x + 1.35f * cosf(w);
        my = base_y + 0.52f * sinf(2.0f * w);
        mz = base_z;
        if (!native_level_height(view->level, mx, my, &mz, NULL)) {
            mz = base_z;
        }
        vx = -1.35f * 1.15f * sinf(w);
        vy =  0.52f * 2.30f * cosf(2.0f * w);
    }

    out->marble_radius = level_radius;
    out->marble_pos = (Vec3){mx, my, mz + level_radius};
    out->ground_z = mz;
    out->speed = hypotf(vx, vy) * 2.4f;

    vlen = fmaxf(0.001f, hypotf(vx, vy));
    roll_ang = splash_t * 3.1f;
    ca = cosf(roll_ang * 0.5f);
    sa = sinf(roll_ang * 0.5f);
    qx = (-vy / vlen) * sa;
    qy = ( vx / vlen) * sa;
    qz = 0.25f * sinf(w * 0.5f);
    qw = ca;
    qlen = sqrtf(qx * qx + qy * qy + qz * qz + qw * qw);
    if (qlen > 1e-6f && isfinite(qlen)) {
        qx /= qlen;
        qy /= qlen;
        qz /= qlen;
        qw /= qlen;
    } else {
        qx = 0.0f;
        qy = 0.0f;
        qz = 0.0f;
        qw = 1.0f;
    }
    out->marble_quat = (Quaternion){qx, qy, qz, qw};

    for (tr_k = 0; tr_k < 4; ++tr_k) {
        float tx, ty, tz = base_z;
        if (is_real_course) {
            float r_scale = level_radius / 0.72f;
            float tk = w - (float)(tr_k + 1) * 0.18f;
            tx = base_x + 0.95f * r_scale * cosf(tk);
            ty = base_y + 0.55f * r_scale * sinf(2.0f * tk);
        } else if (view->level == native_practice_level()) {
            static const float ptrail[4][2] = {
                {18.5f, 4.9f}, {17.6f, 4.1f}, {16.6f, 3.5f}, {15.4f, 3.2f}
            };
            tx = ptrail[tr_k][0];
            ty = ptrail[tr_k][1];
        } else {
            float tk = w - (float)(tr_k + 1) * 0.16f;
            tx = base_x + 1.35f * cosf(tk);
            ty = base_y + 0.52f * sinf(2.0f * tk);
        }
        if (is_real_course) {
            HdGpuCameraFloorProbe floor;
            if (hd_gpu_probe_camera_floor(view, tx, ty, false, 0.0f,
                                          &floor)) {
                tz = floor.height;
            }
        } else if (!native_level_height(view->level, tx, ty, &tz, NULL)) {
            tz = base_z;
        }
        out->trail_pos[tr_k] = (Vec3){tx, ty, tz};
        out->trail_strength[tr_k] = 0.92f * powf(0.76f, (float)tr_k);
    }

    if (!is_real_course) {
        float sx = base_x + 3.15f + 0.55f * sinf(w * 0.95f);
        float sy = base_y + 0.75f + 0.42f * cosf(w * 0.95f);
        float sz = base_z;
        if (!native_level_height(view->level, sx, sy, &sz, NULL)) {
            sz = base_z;
        }
        out->has_steelie = true;
        out->steelie_rad = 0.72f;
        out->steelie_pos = (Vec3){sx, sy, sz + out->steelie_rad};
    }

    /*
     * Use hd_gpu_camera_distance_scale() + hd_gpu_camera_eye_offset() for
     * every splash level so --camera arcade/wide/legacy produces the exact
     * selected profile on both default Practice and arcade-preview levels.
     */
    pullback = 0.94f + 0.03f * sinf(splash_t * 0.45f);
    cam_scale = hd_gpu_camera_distance_scale(profile, level_radius, 0.0f) *
                pullback;
    eye_offset = hd_gpu_camera_eye_offset(profile, cam_scale);
    if (is_real_course) {
        target = (Vec3){
            view->level->spawn.x + 0.58f + 0.06f * sinf(splash_t * 0.38f),
            view->level->spawn.y + 0.58f + 0.05f * cosf(splash_t * 0.31f),
            out->ground_z - 0.08f,
        };
    } else if (view->level == native_practice_level()) {
        target = (Vec3){
            19.5f + 0.42f * sinf(splash_t * 0.38f),
            6.5f  + 0.32f * cosf(splash_t * 0.31f),
            10.0f,
        };
    } else {
        target = (Vec3){
            out->marble_pos.x + 0.40f * sinf(splash_t * 0.38f),
            out->marble_pos.y + 0.35f * cosf(splash_t * 0.31f),
            out->ground_z,
        };
    }
    out->camera_distance_scale = cam_scale;
    out->camera_target = target;
    out->camera_eye_offset = eye_offset;
    out->camera_eye = (Vec3){
        target.x + eye_offset.x,
        target.y + eye_offset.y,
        target.z + eye_offset.z,
    };
    return true;
}

static void render_shatter_sweep_up(HdGpuState *st,
                                    const RenderView *view,
                                    SDL_GPUCommandBuffer *cmd,
                                    SDL_GPURenderPass *pass,
                                    MarbleVertUBO *mv_ubo,
                                    MarbleFragUBO *mf_ubo,
                                    Vec3 shatter_pos,
                                    float marble_radius,
                                    float u_sh)
{
    const float sr_x = -MARBLE_SCREEN_AXIS;
    const float sr_y = MARBLE_SCREEN_AXIS;
    const float sd_x = MARBLE_SCREEN_AXIS;
    const float sd_y = MARBLE_SCREEN_AXIS;
    float floor_h = shatter_pos.z - marble_radius;
    float render_floor_z;
    float u_crack = clamp_f(u_sh / 0.18f, 0.0f, 1.0f);
    float settle = u_crack * u_crack * (3.0f - 2.0f * u_crack);
    float w_sw = clamp_f((u_sh - 0.16f) / 0.72f, 0.0f, 1.0f);
    float sweep_push_r = (-1.15f + 2.55f * w_sw) * marble_radius;
    float pan_fill = 0.0f;
    int sh_i;

    native_level_height(view->level, shatter_pos.x, shatter_pos.y, &floor_h, NULL);
    render_floor_z = hd_gpu_render_z(floor_h);

    /* 1. Broken blue glass fragments: crack onto tile then sweep into dustpan */
    for (sh_i = 0; sh_i < 10; ++sh_i) {
        float ang = (float)sh_i * (TAU_F / 10.0f) + 0.31f * (float)(sh_i & 1);
        float r_init = cosf(ang) * marble_radius * 0.34f;
        float d_init = sinf(ang) * marble_radius * 0.34f;
        float r_rest = (-0.88f + 1.56f * ((float)(sh_i % 5) / 4.0f) +
                        ((sh_i & 1) ? 0.10f : -0.10f)) * marble_radius;
        float d_rest = (-0.50f + 0.24f * (float)(sh_i / 2)) * marble_radius;
        float r_pos = r_init + (r_rest - r_init) * settle;
        float d_pos = d_init + (d_rest - d_init) * settle;
        float sweep_t = 0.0f;
        float s_rad;
        float sx, sy, sz, sh_floor, render_sz;
        float tumble, ct, st_a;
        Vec3 ax;
        float alen;

        if (u_sh > 0.16f && r_pos < sweep_push_r) {
            sweep_t = clamp_f((sweep_push_r - r_pos) / (1.8f * marble_radius),
                              0.0f, 1.0f);
            r_pos = fminf(1.45f * marble_radius, sweep_push_r);
            d_pos *= (1.0f - 0.65f * sweep_t);
        }
        s_rad = marble_radius * (0.31f - 0.03f * settle);
        if (r_pos > 1.08f * marble_radius) {
            float fade_in_pan = clamp_f((r_pos - 1.08f * marble_radius) /
                                        (0.32f * marble_radius), 0.0f, 1.0f);
            s_rad *= (1.0f - fade_in_pan);
            pan_fill += 0.10f * fade_in_pan;
        }
        if (u_sh > 0.84f) {
            s_rad *= clamp_f((0.92f - u_sh) / 0.08f, 0.0f, 1.0f);
        }
        if (s_rad <= 0.004f) continue;

        sx = shatter_pos.x + sr_x * r_pos + sd_x * d_pos;
        sy = shatter_pos.y + sr_y * r_pos + sd_y * d_pos;
        sh_floor = floor_h;
        native_level_height(view->level, sx, sy, &sh_floor, NULL);
        sz = shatter_pos.z + (sh_floor + s_rad * 0.42f - shatter_pos.z) * settle +
             sinf(u_crack * PI_F) * (0.36f + 0.12f * (float)(sh_i % 3)) * marble_radius;
        render_sz = hd_gpu_render_sphere_center_z(sz, s_rad * 0.5f);

        tumble = u_crack * (4.5f + 1.1f * (float)sh_i) +
                 sweep_t * (5.2f + (float)sh_i) + (float)sh_i * 1.1f;
        ct = cosf(tumble * 0.5f);
        st_a = sinf(tumble * 0.5f);
        ax = (Vec3){cosf(ang + 1.2f), sinf(ang + 1.2f), 0.55f};
        alen = sqrtf(ax.x * ax.x + ax.y * ax.y + ax.z * ax.z);
        ax.x /= alen;
        ax.y /= alen;
        ax.z /= alen;

        mv_ubo->marble_pos_radius[0] = sx;
        mv_ubo->marble_pos_radius[1] = sy;
        mv_ubo->marble_pos_radius[2] = render_sz;
        mv_ubo->marble_pos_radius[3] = s_rad;
        SDL_PushGPUVertexUniformData(cmd, 0, mv_ubo, sizeof(*mv_ubo));

        mf_ubo->marble_pos_radius[0] = sx;
        mf_ubo->marble_pos_radius[1] = sy;
        mf_ubo->marble_pos_radius[2] = render_sz;
        mf_ubo->marble_pos_radius[3] = -(2.0f + s_rad);
        mf_ubo->marble_quat[0] = ax.x * st_a;
        mf_ubo->marble_quat[1] = ax.y * st_a;
        mf_ubo->marble_quat[2] = ax.z * st_a;
        mf_ubo->marble_quat[3] = ct;
        SDL_PushGPUFragmentUniformData(cmd, 0, mf_ubo, sizeof(*mf_ubo));
        SDL_DrawGPUIndexedPrimitives(pass, st->marble_box_index_count, 1, 0, 0, 0);
    }

    /* 2. Dustpan receiving swept crystal pile (u_sh in [0.10, 0.96]) */
    if (u_sh >= 0.10f && u_sh <= 0.96f) {
        float pan_scale = clamp_f(marble_radius * 1.75f, 0.08f, 1.85f);
        float enter_p = clamp_f((0.18f - u_sh) / 0.08f, 0.0f, 1.0f);
        float exit_p = clamp_f((u_sh - 0.84f) / 0.12f, 0.0f, 1.0f);
        float pan_lift = marble_radius * (1.45f * enter_p * enter_p +
                                          1.90f * exit_p * exit_p);
        float pan_x = shatter_pos.x + sr_x * (1.62f * marble_radius);
        float pan_y = shatter_pos.y + sr_y * (1.62f * marble_radius);
        float pan_z = render_floor_z + pan_lift + pan_scale * 0.25f;

        mv_ubo->marble_pos_radius[0] = pan_x;
        mv_ubo->marble_pos_radius[1] = pan_y;
        mv_ubo->marble_pos_radius[2] = pan_z;
        mv_ubo->marble_pos_radius[3] = pan_scale * 1.15f;
        SDL_PushGPUVertexUniformData(cmd, 0, mv_ubo, sizeof(*mv_ubo));

        mf_ubo->marble_pos_radius[0] = pan_x;
        mf_ubo->marble_pos_radius[1] = pan_y;
        mf_ubo->marble_pos_radius[2] = pan_z;
        mf_ubo->marble_pos_radius[3] = -(14.0f + pan_scale);
        mf_ubo->marble_quat[0] = sr_x;
        mf_ubo->marble_quat[1] = sr_y;
        mf_ubo->marble_quat[2] = exit_p;
        mf_ubo->marble_quat[3] = fmaxf(pan_fill, w_sw);
        SDL_PushGPUFragmentUniformData(cmd, 0, mf_ubo, sizeof(*mf_ubo));
        SDL_DrawGPUIndexedPrimitives(pass, st->marble_box_index_count, 1, 0, 0, 0);
    }

    /* 3. Whisk broom sweeping 3 brisk NES strokes across the shard pile */
    if (u_sh >= 0.12f && u_sh <= 0.96f) {
        float broom_scale = clamp_f(marble_radius * 2.55f, 0.10f, 1.85f);
        float b_sw = clamp_f((u_sh - 0.14f) / 0.72f, 0.0f, 1.0f);
        float stroke_f = b_sw * 3.0f;
        float stroke_idx = floorf(fminf(stroke_f, 2.999f));
        float stroke_p = stroke_f - stroke_idx;
        float start_r = (-1.40f + 0.36f * stroke_idx) * marble_radius;
        float end_r = (0.68f + 0.10f * stroke_idx) * marble_radius;
        float next_start_r = (-1.40f + 0.36f * fminf(stroke_idx + 1.0f, 2.0f)) *
                             marble_radius;
        float enter_b = clamp_f((0.18f - u_sh) / 0.06f, 0.0f, 1.0f);
        float exit_b = clamp_f((u_sh - 0.86f) / 0.10f, 0.0f, 1.0f);
        float broom_r;
        float stroke_lift;
        float bristle_flex;
        float broom_x, broom_y, broom_z;

        if (stroke_p <= 0.68f) {
            float push_t = stroke_p / 0.68f;
            float smooth_push = push_t * push_t * (3.0f - 2.0f * push_t);
            broom_r = start_r + (end_r - start_r) * smooth_push;
            stroke_lift = 0.0f;
            bristle_flex = sinf(push_t * PI_F) * 0.95f;
        } else {
            float ret_t = (stroke_p - 0.68f) / 0.32f;
            float smooth_ret = ret_t * ret_t * (3.0f - 2.0f * ret_t);
            broom_r = end_r + (next_start_r - end_r) * smooth_ret;
            stroke_lift = sinf(ret_t * PI_F) * 0.44f * marble_radius;
            bristle_flex = -0.35f * sinf(ret_t * PI_F);
        }
        stroke_lift += marble_radius * (1.55f * enter_b * enter_b +
                                        2.10f * exit_b * exit_b);
        broom_x = shatter_pos.x + sr_x * broom_r;
        broom_y = shatter_pos.y + sr_y * broom_r;
        broom_z = render_floor_z + stroke_lift + broom_scale * 0.58f;

        mv_ubo->marble_pos_radius[0] = broom_x;
        mv_ubo->marble_pos_radius[1] = broom_y;
        mv_ubo->marble_pos_radius[2] = broom_z;
        mv_ubo->marble_pos_radius[3] = broom_scale * 0.88f;
        SDL_PushGPUVertexUniformData(cmd, 0, mv_ubo, sizeof(*mv_ubo));

        mf_ubo->marble_pos_radius[0] = broom_x;
        mf_ubo->marble_pos_radius[1] = broom_y;
        mf_ubo->marble_pos_radius[2] = broom_z;
        mf_ubo->marble_pos_radius[3] = -(12.0f + broom_scale);
        mf_ubo->marble_quat[0] = sr_x;
        mf_ubo->marble_quat[1] = sr_y;
        mf_ubo->marble_quat[2] = -0.30f + 0.22f * bristle_flex;
        mf_ubo->marble_quat[3] = bristle_flex;
        SDL_PushGPUFragmentUniformData(cmd, 0, mf_ubo, sizeof(*mf_ubo));
        SDL_DrawGPUIndexedPrimitives(pass, st->marble_box_index_count, 1, 0, 0, 0);
    }
}

/* --- Core Multi-Pass Linear HDR Frame Execution --- */

static bool execute_gpu_frame(HdGpuState *st, const RenderView *view,
                              SDL_GPUCommandBuffer *window_cmd,
                              SDL_GPUTexture *final_target,
                              int width, int height, bool download_to_tb,
                              bool wait_for_fence)
{
    uint64_t now_ns;
    float frame_ms;
    Vec3 marble_pos = lerp_vec3(view->previous_marble_position,
                                view->marble_position,
                                view->interpolation_alpha);
    Quaternion marble_quat = nlerp_quat(view->previous_marble_orientation,
                                        view->marble_orientation,
                                        view->interpolation_alpha);
    float speed = hypotf(view->marble_velocity.x, view->marble_velocity.y);
    float ground_z = marble_pos.z - view->marble_radius;
    float marble_radius = view->marble_radius;
    bool look_target_mode = (SDL_getenv("MARBLE_LOOK_TARGET") != NULL);
    const char *finish_preview = SDL_getenv("MARBLE_FINISH_PREVIEW");
    const char *hazard_preview = SDL_getenv("MARBLE_HAZARD_PREVIEW");
    const char *splash_preview = SDL_getenv("MARBLE_SPLASH_PREVIEW");
    const char *pose_preview = SDL_getenv("MARBLE_POSE_PREVIEW");
    const char *shatter_preview = SDL_getenv("MARBLE_SHATTER_PREVIEW");
    bool dizzy_preview_mode = (SDL_getenv("MARBLE_DIZZY_PREVIEW") != NULL);
    float dizzy_visual_time = dizzy_preview_mode ? 0.8f : view->dizzy_time;
    float preview_shatter_u = 0.0f;
    bool shatter_preview_mode = hd_gpu_parse_shatter_preview(
        shatter_preview, &preview_shatter_u);
    bool hazard_preview_mode = false;
    float pose_x_cells = 0.0f, pose_y_cells = 0.0f, pose_z_world = 0.0f;
    bool pose_has_z = false;
    bool pose_preview_mode = hd_gpu_parse_pose_preview(
        pose_preview, &pose_x_cells, &pose_y_cells, &pose_z_world, &pose_has_z);
    float preview_splash_t = 0.0f;
    bool has_valid_splash_preview =
        hd_gpu_parse_splash_preview_time(splash_preview, &preview_splash_t);
    bool splash_active =
        ((view->mode == GAME_TITLE) && !pose_preview_mode) ||
        has_valid_splash_preview;
    float splash_t = 0.0f;
    SplashScenePose splash_pose;
    bool splash_has_steelie = false;
    Vec3 splash_steelie_pos = {0.0f, 0.0f, 0.0f};
    float splash_steelie_rad = 0.72f;
    Vec3 hazard_preview_center = {0.0f, 0.0f, 0.0f};
    Vec3 hazard_preview_dir = {0.0f, 1.0f, 0.0f};
    float hazard_preview_radius = 1.0f;
    Vec3 finish_center = {0.0f, 0.0f, 0.0f};
    float finish_rad = 1.15f, finish_dir_x = 0.0f, finish_dir_y = 1.0f;
    float approach_glow = 0.0f;
    float finish_burst_time = 0.0f;
    Vec3 target, eye, light_dir;
    float view_mat[16], proj_mat[16], view_proj[16];
    float light_view[16], light_proj[16], light_vp[16];
    uint32_t ui_vert_count;
    SDL_GPUCommandBuffer *cmd;
    size_t i;

    if (!rebuild_course_mesh(st, view)) {
        if (window_cmd != NULL) SDL_SubmitGPUCommandBuffer(window_cmd);
        return false;
    }

    /*
     * Legacy levels may expose mutable surface arrays.  Preserve the old
     * per-frame behavior there; the expensive immutable course-cell walk is
     * the path this cache eliminates.
     */
    if (st->cached_course == NULL ||
        !finish_pose_level_inputs_match(st, view->level)) {
        st->cached_finish_pose = compute_finish_gate_pose(
            view->level, st->cached_course, NULL);
        if (view->level != NULL) {
            st->cached_finish_level_goal = view->level->goal;
            st->cached_finish_level_goal_radius = view->level->goal_radius;
        }
    }
    finish_center = st->cached_finish_pose.center;
    finish_rad = st->cached_finish_pose.radius;
    finish_dir_x = st->cached_finish_pose.dir_x;
    finish_dir_y = st->cached_finish_pose.dir_y;

    /* Developer capture hook: frame the first live authoritative hazard. */
    if (hazard_preview != NULL && hazard_preview[0] != '\0' &&
        view->hazards != NULL && view->level != NULL) {
        size_t preview_count = view->hazard_count;
        if (view->level->hazards != NULL &&
            preview_count > view->level->hazard_count) {
            preview_count = view->level->hazard_count;
        }
        if (preview_count > NATIVE_GAME_MAX_HAZARDS) {
            preview_count = NATIVE_GAME_MAX_HAZARDS;
        }
        for (i = 0; i < preview_count; ++i) {
            if (view->hazards[i].active) {
                const NativeHazardState *hazard = &view->hazards[i];
                NativeHazardSpec spec = view_hazard_spec(view, i);
                hazard_preview_center = lerp_vec3(hazard->previous_position,
                                                  hazard->position,
                                                  view->interpolation_alpha);
                hazard_preview_radius = hazard->effective_radius > 0.01f
                                            ? hazard->effective_radius
                                            : spec.radius;
                hazard_preview_dir = hazard_visual_direction(view, i,
                                                             hazard_preview_center);
                if (hazard->type == HAZARD_ACID_OOZE) {
                    float deck_z = hazard_deck_height(view, i, hazard_preview_center);
                    hazard_preview_center.z = deck_z + hazard_preview_radius * 0.24f;
                }
                hazard_preview_mode = true;
                break;
            }
        }
    }

    now_ns = SDL_GetTicksNS();
    frame_ms = (float)(now_ns - st->last_frame_ns) / 1000000.0f;
    st->last_frame_ns = now_ns;
    if (frame_ms > 0.05f && frame_ms < 250.0f) {
        if (st->smooth_frame_ms <= 0.0f) {
            st->smooth_frame_ms = frame_ms;
        } else {
            st->smooth_frame_ms = st->smooth_frame_ms * 0.90f + frame_ms * 0.10f;
        }
        st->anim_clock += frame_ms * 0.001f;
    } else if (st->smooth_frame_ms <= 0.0f) {
        st->smooth_frame_ms = 1.0f;
        st->anim_clock += 0.016f;
    } else {
        st->anim_clock += 0.016f;
    }

    if (has_valid_splash_preview) {
        splash_t = preview_splash_t;
    } else {
        splash_t = st->anim_clock;
    }
    memset(&splash_pose, 0, sizeof(splash_pose));

    {
        bool presentation_override =
            look_target_mode || splash_active || hazard_preview_mode ||
            pose_preview_mode ||
            (finish_preview != NULL && finish_preview[0] != '\0');
        if (!hd_gpu_camera_floor_hold_allowed(
                st->cam_floor_level, view, st->cam_floor_valid,
                presentation_override)) {
            st->cam_floor_level = NULL;
            st->cam_floor_valid = false;
        }
    }

    if (look_target_mode) {
        float mz = 10.0f;
        native_level_height(view->level, 19.0f, 5.4f, &mz, NULL);
        marble_radius = 0.72f;
        marble_pos = (Vec3){19.0f, 5.4f, mz + marble_radius};
        marble_quat = (Quaternion){0.0f, 0.0f, 0.0f, 1.0f};
        ground_z = 10.0f;
    } else if (splash_active &&
               compute_splash_scene_pose(view, g_camera_profile, splash_t,
                                         &splash_pose)) {
        int tr_k;
        marble_pos = splash_pose.marble_pos;
        marble_radius = splash_pose.marble_radius;
        marble_quat = splash_pose.marble_quat;
        ground_z = splash_pose.ground_z;
        speed = splash_pose.speed;
        for (tr_k = 0; tr_k < 4; ++tr_k) {
            st->trail_pos[tr_k] = splash_pose.trail_pos[tr_k];
            st->trail_strength[tr_k] = splash_pose.trail_strength[tr_k];
            st->shock_radius[tr_k] = 0.0f;
        }
        splash_has_steelie = splash_pose.has_steelie;
        splash_steelie_pos = splash_pose.steelie_pos;
        splash_steelie_rad = splash_pose.steelie_rad;
    } else if (hazard_preview_mode) {
        ground_z = hazard_preview_center.z - hazard_preview_radius;
    } else if (pose_preview_mode) {
        float px = pose_x_cells * 0.25f;
        float py = pose_y_cells * 0.25f;
        float pz = 0.0f;
        if (pose_has_z) {
            pz = pose_z_world;
        } else if (view->level->course != NULL) {
            HdGpuCameraFloorProbe floor;
            if (hd_gpu_probe_camera_floor(view, px, py, false, 0.0f,
                                          &floor)) {
                pz = floor.height;
            } else {
                pz = view->level->spawn.z;
            }
        } else if (!native_level_height(view->level, px, py, &pz, NULL)) {
            pz = marble_pos.z - marble_radius;
        }
        ground_z = pz;
        marble_pos = (Vec3){px, py, ground_z + marble_radius};
        marble_quat = (Quaternion){0.0f, 0.0f, 0.0f, 1.0f};
        speed = 0.0f;
        st->cam_smooth_x = px;
        st->cam_smooth_y = py;
        st->cam_smooth_z = ground_z;
        st->cam_initialized = true;
    } else if (finish_preview != NULL && finish_preview[0] != '\0') {
        bool is_burst = (strcmp(finish_preview, "burst") == 0 || strcmp(finish_preview, "1") == 0);
        float offset_f = is_burst ? (-finish_rad * 0.45f) : (-finish_rad * 2.15f);
        marble_pos = (Vec3){
            finish_center.x + finish_dir_x * offset_f,
            finish_center.y + finish_dir_y * offset_f,
            finish_center.z + marble_radius,
        };
        ground_z = finish_center.z;
        st->cam_smooth_x = finish_center.x - finish_dir_x * 0.6f;
        st->cam_smooth_y = finish_center.y - finish_dir_y * 0.6f;
        st->cam_smooth_z = finish_center.z;
        st->cam_initialized = true;
    } else if (view->level->course != NULL) {
        HdGpuCameraFloorProbe floor;
        if (hd_gpu_probe_camera_floor(
                view, view->camera_x, view->camera_y,
                st->cam_floor_valid, st->cam_smooth_z, &floor)) {
            ground_z = floor.height;
        } else {
            ground_z = view->level->spawn.z;
        }
        st->cam_floor_level = view->level;
        st->cam_floor_valid = isfinite(ground_z);
    } else if (!native_level_height(view->level, view->camera_x,
                                    view->camera_y, &ground_z, NULL)) {
        ground_z = marble_pos.z - marble_radius;
    }

    /* Compute Finish Zone proximity light build-up (0..1) and crossing burst time */
    {
        float dist_goal = hypotf(marble_pos.x - finish_center.x, marble_pos.y - finish_center.y);
        float dz_goal   = fabsf((marble_pos.z - marble_radius) - finish_center.z);
        if (dz_goal < 7.5f) {
            float t_prox = clamp_f((16.0f - dist_goal) / fmaxf(1.0f, 16.0f - finish_rad), 0.0f, 1.0f);
            approach_glow = t_prox * t_prox * (3.0f - 2.0f * t_prox);
        }
        if (view->mode == GAME_FINISHED) {
            float dt_fin = (frame_ms > 0.5f && frame_ms < 100.0f) ? (frame_ms * 0.001f) : 0.016f;
            st->finish_effect_time += dt_fin;
            if (st->finish_effect_time < 0.05f) st->finish_effect_time = 0.05f;
            finish_burst_time = st->finish_effect_time;
            approach_glow = 1.0f;
        } else if (finish_preview != NULL &&
                   (strcmp(finish_preview, "burst") == 0 || strcmp(finish_preview, "1") == 0)) {
            finish_burst_time = 0.28f;
            approach_glow = 1.0f;
        } else {
            st->finish_effect_time = 0.0f;
        }
    }

    /* Update kinetic marble trail & impact shockwave rings */
    if (!splash_active) {
        if (view->elapsed < 0.05f || view->respawn_cue_time > 0.40f) {
            for (i = 0; i < 4; ++i) {
                st->trail_pos[i] = (Vec3){
                    marble_pos.x,
                    marble_pos.y,
                    marble_pos.z - marble_radius,
                };
                st->trail_strength[i] = 0.0f;
                st->shock_radius[i] = 0.0f;
            }
            st->last_trail_time = view->elapsed;
        } else {
            float dt_trail = fmaxf(0.0f, view->elapsed - st->last_trail_time);
            if (dt_trail > 0.025f || hypotf(marble_pos.x - st->trail_pos[0].x, marble_pos.y - st->trail_pos[0].y) > 0.35f) {
                for (i = 3; i > 0; --i) {
                    st->trail_pos[i] = st->trail_pos[i - 1];
                    st->trail_strength[i] = st->trail_strength[i - 1] * 0.78f;
                }
                st->trail_pos[0] = (Vec3){marble_pos.x, marble_pos.y, marble_pos.z - marble_radius};
                st->trail_strength[0] = clamp_f(speed / 7.5f, 0.15f, 1.0f);
                st->last_trail_time = view->elapsed;
            }
            for (i = 0; i < 4; ++i) {
                if (st->shock_radius[i] > 0.0f) {
                    st->shock_radius[i] += 0.12f;
                    if (st->shock_radius[i] > 6.0f) st->shock_radius[i] = 0.0f;
                }
            }
        }
    }

    for (i = 0; i < view->event_count; ++i) {
        if (view->events[i].type == GAME_EVENT_IMPACT ||
            view->events[i].type == GAME_EVENT_BUMPER_HIT) {
            st->cam_shake = fminf(0.18f, st->cam_shake + view->events[i].strength * 0.008f);
            if (view->events[i].strength > 3.5f) {
                unsigned slot = st->next_shock_slot++ & 3u;
                st->shock_pos[slot] = view->events[i].position;
                st->shock_radius[slot] = 0.25f;
            }
        } else if (view->events[i].type == GAME_EVENT_DIZZY) {
            st->dizzy_hit_time = 0.12f;
        }
    }
    if (dizzy_preview_mode) st->dizzy_hit_time = 0.06f;
    st->dizzy_hit_time = fmaxf(0.0f, st->dizzy_hit_time -
                                      clamp_f(frame_ms * 0.001f, 0.0f, 0.05f));
    st->cam_shake *= 0.86f;

    if (look_target_mode) {
        target = (Vec3){19.5f, 6.5f, 10.0f};
        eye = (Vec3){
            target.x + 31.0f,
            target.y + 31.0f,
            target.z + 36.5f,
        };
    } else if (splash_active) {
        target = splash_pose.camera_target;
        eye = splash_pose.camera_eye;
    } else if (hazard_preview_mode) {
        float framing = fmaxf(0.42f, hazard_preview_radius);
        target = hazard_preview_center;
        eye = (Vec3){
            target.x + hazard_preview_dir.x * framing * 15.0f,
            target.y + hazard_preview_dir.y * framing * 15.0f,
            target.z + framing * 9.0f,
        };
    } else {
        float look_x = marble_pos.x;
        float look_y = marble_pos.y;
        float look_z = ground_z;
        float camera_scale = hd_gpu_camera_distance_scale(
            g_camera_profile, marble_radius, speed);
        Vec3 eye_offset = hd_gpu_camera_eye_offset(
            g_camera_profile, camera_scale);
        float follow_alpha = hd_gpu_camera_follow_alpha(
            frame_ms * 0.001f, 8.0f);
        float height_alpha = hd_gpu_camera_follow_alpha(
            frame_ms * 0.001f, 6.0f);
        float course_right_min;
        float course_right_max;
        float visible_width =
            2.0f * 57.0526f * camera_scale *
            tanf(9.0f * PI_F / 180.0f) *
            ((float)width / fmaxf(1.0f, (float)height));
        bool lock_right = level_screen_right_bounds(
                              view->level, &course_right_min,
                              &course_right_max) &&
                          (course_right_max - course_right_min) <=
                              visible_width * 0.90f;
        if (!st->cam_initialized || view->elapsed < 0.05f ||
            view->respawn_cue_time > 0.40f) {
            float right = marble_screen_right(look_x, look_y);
            float forward = marble_screen_down(look_x, look_y);
            if (lock_right) {
                right = (course_right_min + course_right_max) * 0.5f;
            }
            st->cam_smooth_x = marble_world_x(right, forward);
            st->cam_smooth_y = marble_world_y(right, forward);
            st->cam_smooth_z = look_z;
            st->cam_initialized = true;
        } else {
            float delta_x = look_x - st->cam_smooth_x;
            float delta_y = look_y - st->cam_smooth_y;
            float right = marble_screen_right(delta_x, delta_y);
            float forward = marble_screen_down(delta_x, delta_y);
            float right_shift;
            float forward_shift;
            float right_dead_zone = 1.90f * camera_scale;
            float forward_dead_zone = 1.25f * camera_scale;
            if (lock_right) {
                float current_right =
                    marble_screen_right(st->cam_smooth_x,
                                        st->cam_smooth_y);
                right_shift =
                    (course_right_min + course_right_max) * 0.5f -
                    current_right;
            } else {
                right_shift = right > right_dead_zone
                                  ? right - right_dead_zone
                              : right < -right_dead_zone
                                  ? right + right_dead_zone
                                  : 0.0f;
            }
            forward_shift = forward > forward_dead_zone
                                ? forward - forward_dead_zone
                            : forward < -forward_dead_zone
                                ? forward + forward_dead_zone
                                : 0.0f;
            st->cam_smooth_x +=
                marble_world_x(right_shift, forward_shift) * follow_alpha;
            st->cam_smooth_y +=
                marble_world_y(right_shift, forward_shift) * follow_alpha;
            st->cam_smooth_z += (look_z - st->cam_smooth_z) * height_alpha;
        }
        target = (Vec3){
            st->cam_smooth_x + sinf(view->elapsed * 38.0f) * st->cam_shake,
            st->cam_smooth_y + cosf(view->elapsed * 43.0f) * st->cam_shake,
            st->cam_smooth_z,
        };
        eye = (Vec3){
            target.x + eye_offset.x,
            target.y + eye_offset.y,
            target.z + eye_offset.z,
        };
    }
    /*
     * Single shared presentation-space vertical projection boundary:
     * Map target.z to hd_gpu_render_z(target.z) while keeping the camera
     * eye-to-target vector (eye - target) unscaled so 30-degree pitch and
     * camera distance are preserved.
     */
    {
        Vec3 cam_offset = {
            eye.x - target.x,
            eye.y - target.y,
            eye.z - target.z,
        };
        target = hd_gpu_render_point(target);
        eye = (Vec3){
            target.x + cam_offset.x,
            target.y + cam_offset.y,
            target.z + cam_offset.z,
        };
    }
    mat4_look_at(view_mat, eye, target, (Vec3){0.0f, 0.0f, 1.0f});
    mat4_perspective_vk(proj_mat, 18.0f * (PI_F / 180.0f),
                        (float)width / fmaxf(1.0f, (float)height), 4.0f, 1500.0f);
    mat4_mul(view_proj, proj_mat, view_mat);

    /* Directional sun orthographic shadow matrix (matching space.py lines 177-178) */
    light_dir = (Vec3){-0.3141f, 0.6483f, 0.6934f};
    {
        Vec3 light_eye = {
            target.x + light_dir.x * 42.0f,
            target.y + light_dir.y * 42.0f,
            target.z + light_dir.z * 42.0f,
        };
        mat4_look_at(light_view, light_eye, target, (Vec3){0.0f, 0.0f, 1.0f});
        mat4_ortho_vk(light_proj, -22.0f, 22.0f, -22.0f, 22.0f, 2.0f, 105.0f);
        mat4_mul(light_vp, light_proj, light_view);
    }

    ui_vert_count = (look_target_mode || hazard_preview_mode ||
                     pose_preview_mode)
                        ? 0u
                        : build_hud_vertices(st, view, width, height,
                                             splash_active, splash_t);

    cmd = (window_cmd != NULL) ? window_cmd : SDL_AcquireGPUCommandBuffer(st->device);
    if (cmd == NULL) return false;

    if (ui_vert_count > 0) {
        SDL_GPUCopyPass *copy = SDL_BeginGPUCopyPass(cmd);
        SDL_GPUTransferBufferLocation src = {st->tb_ui, 0};
        SDL_GPUBufferRegion dst = {st->vb_ui, 0, ui_vert_count * (uint32_t)sizeof(UiVertex)};
        SDL_UploadToGPUBuffer(copy, &src, &dst, true);
        SDL_EndGPUCopyPass(copy);
    }

    /* --- PASS 1: Directional Shadow Map --- */
    {
        SDL_GPUDepthStencilTargetInfo dti;
        SDL_GPURenderPass *pass;
        SDL_GPUBufferBinding vbind = {st->vb_course, 0};
        SDL_GPUBufferBinding ibind = {st->ib_course, 0};
        ShadowVertUBO sv_ubo;

        memset(&dti, 0, sizeof(dti));
        dti.texture = st->tex_shadow;
        dti.clear_depth = 1.0f;
        dti.load_op = SDL_GPU_LOADOP_CLEAR;
        dti.store_op = SDL_GPU_STOREOP_STORE;
        dti.cycle = true;

        pass = SDL_BeginGPURenderPass(cmd, NULL, 0, &dti);
        SDL_BindGPUGraphicsPipeline(pass, st->pipe_shadow);
        memcpy(sv_ubo.light_vp, light_vp, sizeof(light_vp));
        SDL_PushGPUVertexUniformData(cmd, 0, &sv_ubo, sizeof(sv_ubo));
        SDL_BindGPUVertexBuffers(pass, 0, &vbind, 1);
        SDL_BindGPUIndexBuffer(pass, &ibind, SDL_GPU_INDEXELEMENTSIZE_32BIT);
        SDL_DrawGPUIndexedPrimitives(pass, st->shadow_index_count, 1, 0, 0, 0);
        SDL_EndGPURenderPass(pass);
    }

    /* --- PASS 2: Linear HDR PBR Course + Analytic Ray-Sphere Hero Marble & Black Steelie --- */
    {
        SDL_GPUColorTargetInfo cti;
        SDL_GPUDepthStencilTargetInfo dti;
        SDL_GPURenderPass *pass;
        SDL_GPUBufferBinding vbind = {st->vb_course, 0};
        SDL_GPUBufferBinding ibind = {st->ib_course, 0};
        SDL_GPUTextureSamplerBinding shadow_bind = {st->tex_shadow, st->sampler_shadow};
        CourseVertUBO cv_ubo;
        SceneFragUBO sf_ubo;
        MarbleVertUBO mv_ubo;
        MarbleFragUBO mf_ubo;
        bool has_steelie = splash_active ? splash_has_steelie : view->steelie_active;
        Vec3 steelie_pos = splash_active
                               ? splash_steelie_pos
                               : lerp_vec3(view->previous_steelie_position,
                                           view->steelie_position,
                                           view->interpolation_alpha);
        float steelie_rad = splash_active ? splash_steelie_rad : view->steelie_radius;
        Vec3 render_marble_pos =
            hd_gpu_render_sphere_center(marble_pos, marble_radius);
        Vec3 render_steelie_pos =
            hd_gpu_render_sphere_center(steelie_pos, steelie_rad);
        Vec3 render_finish_center = hd_gpu_render_point(finish_center);
        bool shatter_visual_active =
            !look_target_mode && !splash_active &&
            (view->shatter_time > 0.0f || shatter_preview_mode);
        float shatter_visual_u = shatter_preview_mode
                                     ? preview_shatter_u
                                     : clamp_f((0.65f - view->shatter_time) / 0.65f,
                                               0.0f, 1.0f);
        Vec3 shatter_visual_pos =
            shatter_preview_mode ? marble_pos : view->shatter_position;
        float capture_gulp_scale = 1.0f;
        if (!splash_active && view->player_captured &&
            view->hazard_capture_duration > 0.0001f) {
            float cap_p = clamp_f(1.0f - view->hazard_capture_time /
                                             view->hazard_capture_duration,
                                  0.0f, 1.0f);
            capture_gulp_scale = clamp_f(1.0f - cap_p * 1.65f, 0.0f, 1.0f);
        }

        memset(&cti, 0, sizeof(cti));
        cti.texture = st->tex_hdr;
        cti.clear_color = (SDL_FColor){0.008f, 0.012f, 0.028f, 1.0f};
        cti.load_op = SDL_GPU_LOADOP_CLEAR;
        cti.store_op = SDL_GPU_STOREOP_STORE;
        cti.cycle = true;

        memset(&dti, 0, sizeof(dti));
        dti.texture = st->tex_depth;
        dti.clear_depth = 1.0f;
        dti.load_op = SDL_GPU_LOADOP_CLEAR;
        dti.store_op = SDL_GPU_STOREOP_DONT_CARE;
        dti.cycle = true;

        pass = SDL_BeginGPURenderPass(cmd, &cti, 1, &dti);

        /* 2A: Space Skybox, Rainbow Road / Tron Course, WipEout Hulls & Bumpers */
        SDL_BindGPUGraphicsPipeline(
            pass,
            (g_visual_style == HD_STYLE_RETRO_1984) ? st->pipe_course_retro
                                                    : st->pipe_course);
        memcpy(cv_ubo.view_proj, view_proj, sizeof(view_proj));
        memcpy(cv_ubo.light_vp, light_vp, sizeof(light_vp));
        SDL_PushGPUVertexUniformData(cmd, 0, &cv_ubo, sizeof(cv_ubo));

        memset(&sf_ubo, 0, sizeof(sf_ubo));
        sf_ubo.camera_pos_time[0] = eye.x;
        sf_ubo.camera_pos_time[1] = eye.y;
        sf_ubo.camera_pos_time[2] = eye.z;
        sf_ubo.camera_pos_time[3] = splash_active ? splash_t : view->elapsed;
        sf_ubo.marble_pos_radius[0] = render_marble_pos.x;
        sf_ubo.marble_pos_radius[1] = render_marble_pos.y;
        sf_ubo.marble_pos_radius[2] = render_marble_pos.z;
        sf_ubo.marble_pos_radius[3] =
            (!splash_active &&
             (view->marble_hidden || shatter_visual_active ||
              capture_gulp_scale <= 0.02f))
                ? 0.0f
                : marble_radius * capture_gulp_scale;
        sf_ubo.light_dir_speed[0] = light_dir.x;
        sf_ubo.light_dir_speed[1] = light_dir.y;
        sf_ubo.light_dir_speed[2] = light_dir.z;
        sf_ubo.light_dir_speed[3] = speed;
        if (has_steelie) {
            sf_ubo.goal_pos_radius[0] = render_steelie_pos.x;
            sf_ubo.goal_pos_radius[1] = render_steelie_pos.y;
            sf_ubo.goal_pos_radius[2] = render_steelie_pos.z;
            sf_ubo.goal_pos_radius[3] = steelie_rad;
        } else {
            sf_ubo.goal_pos_radius[0] = view->level->goal.x;
            sf_ubo.goal_pos_radius[1] = view->level->goal.y;
            sf_ubo.goal_pos_radius[2] = hd_gpu_render_z(view->level->goal.z);
            sf_ubo.goal_pos_radius[3] = 0.0f;
        }

        if (view->level->bumper_count > 0) {
            for (i = 0; i < 4 && i < view->level->bumper_count; ++i) {
                const Bumper *bm = &view->level->bumpers[i];
                float bz = 0.0f;
                native_level_height(view->level, bm->x, bm->y, &bz, NULL);
                sf_ubo.bumper_pos_rad[i][0] = bm->x;
                sf_ubo.bumper_pos_rad[i][1] = bm->y;
                sf_ubo.bumper_pos_rad[i][2] = hd_gpu_render_z(bz);
                sf_ubo.bumper_pos_rad[i][3] = bm->radius;
                sf_ubo.bumper_col_int[i][0] = powf((float)bm->color.r / 255.0f, 2.2f);
                sf_ubo.bumper_col_int[i][1] = powf((float)bm->color.g / 255.0f, 2.2f);
                sf_ubo.bumper_col_int[i][2] = powf((float)bm->color.b / 255.0f, 2.2f);
                sf_ubo.bumper_col_int[i][3] = 1.0f;
            }
        } else if (view->level->course != NULL) {
            size_t slot = 0;
            for (i = 0; i < view->level->course->anchor_count && slot < 4; ++i) {
                const NativeCourseAnchor *an = &view->level->course->anchors[i];
                if ((an->flags & NATIVE_COURSE_ANCHOR_INACTIVE) == 0 &&
                    an->kind == NATIVE_COURSE_ANCHOR_BUMPER) {
                    sf_ubo.bumper_pos_rad[slot][0] = native_course_q_to_float(an->x_q);
                    sf_ubo.bumper_pos_rad[slot][1] = native_course_q_to_float(an->y_q);
                    sf_ubo.bumper_pos_rad[slot][2] = hd_gpu_render_z(
                        native_course_q_to_float(an->z_q));
                    sf_ubo.bumper_pos_rad[slot][3] = an->parameters[0] > 0
                                                         ? native_course_q_to_float(an->parameters[0])
                                                         : 0.65f;
                    sf_ubo.bumper_col_int[slot][0] = 1.0f;
                    sf_ubo.bumper_col_int[slot][1] = 0.09f;
                    sf_ubo.bumper_col_int[slot][2] = 0.20f;
                    sf_ubo.bumper_col_int[slot][3] = 1.0f;
                    ++slot;
                }
            }
        }
        for (i = 0; i < 4; ++i) {
            sf_ubo.trail_pos_age[i][0] = st->trail_pos[i].x;
            sf_ubo.trail_pos_age[i][1] = st->trail_pos[i].y;
            sf_ubo.trail_pos_age[i][2] = hd_gpu_render_z(st->trail_pos[i].z);
            sf_ubo.trail_pos_age[i][3] = st->trail_strength[i];
            sf_ubo.shockwave_pos_rad[i][0] = st->shock_pos[i].x;
            sf_ubo.shockwave_pos_rad[i][1] = st->shock_pos[i].y;
            sf_ubo.shockwave_pos_rad[i][2] = hd_gpu_render_z(st->shock_pos[i].z);
            sf_ubo.shockwave_pos_rad[i][3] = st->shock_radius[i];
        }
        {
            size_t visible_hazards = visible_authoritative_hazard_slots(
                view, look_target_mode, splash_active);
            sf_ubo.hazard_scene[0] = (float)visible_hazards;
            if (view->level != NULL && view->level->has_arcade_race) {
                sf_ubo.hazard_scene[1] = (float)view->level->arcade_race;
                sf_ubo.hazard_scene[2] = 1.0f;
            }
            sf_ubo.hazard_scene[3] =
                (g_visual_style == HD_STYLE_RETRO_1984) ? 1.0f : 0.0f;
            for (i = 0; i < visible_hazards; ++i) {
                const NativeHazardState *hazard = &view->hazards[i];
                NativeHazardSpec spec = view_hazard_spec(view, i);
                Vec3 h_pos;
                Vec3 h_dir;
                float h_radius;
                float deck_z;
                float render_deck_z;
                float render_hz;

                if (!hazard->active) continue;
                h_pos = lerp_vec3(hazard->previous_position, hazard->position,
                                  view->interpolation_alpha);
                h_dir = hazard_visual_direction(view, i, h_pos);
                h_radius = hazard->effective_radius > 0.01f
                               ? hazard->effective_radius
                               : spec.radius;
                deck_z = hazard_deck_height(view, i, h_pos);
                render_deck_z = hd_gpu_render_z(deck_z);
                render_hz = (hazard->type == HAZARD_ACID_OOZE)
                                ? (render_deck_z + h_radius * 0.24f)
                                : hd_gpu_render_sphere_center_z(h_pos.z,
                                                                h_radius);
                sf_ubo.hazard_pos_rad[i][0] = h_pos.x;
                sf_ubo.hazard_pos_rad[i][1] = h_pos.y;
                sf_ubo.hazard_pos_rad[i][2] = render_hz;
                sf_ubo.hazard_pos_rad[i][3] = h_radius;
                sf_ubo.hazard_meta[i][0] = (float)hazard->type;
                sf_ubo.hazard_meta[i][1] = (float)hazard->phase;
                sf_ubo.hazard_meta[i][2] = hazard_phase_progress(view, i);
                sf_ubo.hazard_meta[i][3] = hazard_phase_pulse(view, i);
                sf_ubo.hazard_aux[i][0] = h_dir.x;
                sf_ubo.hazard_aux[i][1] = h_dir.y;
                sf_ubo.hazard_aux[i][2] = render_deck_z;
                sf_ubo.hazard_aux[i][3] = spec.radius;
            }
        }
        sf_ubo.finish_pos_rad[0] = render_finish_center.x;
        sf_ubo.finish_pos_rad[1] = render_finish_center.y;
        sf_ubo.finish_pos_rad[2] = render_finish_center.z;
        sf_ubo.finish_pos_rad[3] = finish_rad;
        sf_ubo.finish_state[0]   = approach_glow;
        sf_ubo.finish_state[1]   = finish_burst_time;
        sf_ubo.finish_state[2]   = finish_dir_x;
        sf_ubo.finish_state[3]   = finish_dir_y;
        if (view->mode == GAME_FINISHED) {
            sf_ubo.camera_pos_time[3] = view->elapsed + finish_burst_time;
        }

        SDL_PushGPUFragmentUniformData(cmd, 0, &sf_ubo, sizeof(sf_ubo));
        SDL_BindGPUFragmentSamplers(pass, 0, &shadow_bind, 1);

        SDL_BindGPUVertexBuffers(pass, 0, &vbind, 1);
        SDL_BindGPUIndexBuffer(pass, &ibind, SDL_GPU_INDEXELEMENTSIZE_32BIT);
        SDL_DrawGPUIndexedPrimitives(pass, st->course_index_count, 1, 0, 0, 0);

        /* 2B: Analytic Ray-Sphere Hero Blue Glass Marble, Dizzy Stars, Shatter Shards & Steelie */
        SDL_BindGPUGraphicsPipeline(pass, st->pipe_marble);
        vbind.buffer = st->vb_marble_box;
        ibind.buffer = st->ib_marble_box;
        SDL_BindGPUVertexBuffers(pass, 0, &vbind, 1);
        SDL_BindGPUIndexBuffer(pass, &ibind, SDL_GPU_INDEXELEMENTSIZE_16BIT);

        memcpy(mv_ubo.view_proj, view_proj, sizeof(view_proj));
        memcpy(mf_ubo.view_proj, view_proj, sizeof(view_proj));
        memcpy(mf_ubo.camera_pos_time, sf_ubo.camera_pos_time, sizeof(mf_ubo.camera_pos_time));
        memcpy(mf_ubo.light_dir_speed, sf_ubo.light_dir_speed, sizeof(mf_ubo.light_dir_speed));
        mv_ubo.shape_scale[0] = mv_ubo.shape_scale[1] = mv_ubo.shape_scale[2] = 1.0f;
        mv_ubo.shape_scale[3] = 0.0f;
        memcpy(mf_ubo.shape_scale, mv_ubo.shape_scale, sizeof(mf_ubo.shape_scale));
        mf_ubo.shape_scale[3] =
            (g_visual_style == HD_STYLE_RETRO_1984) ? 1.0f : 0.0f;

        if (shatter_visual_active) {
            render_shatter_sweep_up(st, view, cmd, pass, &mv_ubo, &mf_ubo,
                                    shatter_visual_pos, marble_radius,
                                    shatter_visual_u);
        } else if (!view->marble_hidden && capture_gulp_scale > 0.02f) {
            /* The arcade stun holds the marble still; never add presentation jitter. */
            float squash_phase = st->dizzy_hit_time > 0.0f
                                     ? sinf((st->dizzy_hit_time / 0.12f) * PI_F)
                                     : 0.0f;
            float squash_z = 1.0f - 0.18f * squash_phase;
            float squash_xy = 1.0f + 0.08f * squash_phase;
            float gulp_r = sf_ubo.marble_pos_radius[3];
            mv_ubo.marble_pos_radius[0] = sf_ubo.marble_pos_radius[0];
            mv_ubo.marble_pos_radius[1] = sf_ubo.marble_pos_radius[1];
            mv_ubo.marble_pos_radius[2] =
                sf_ubo.marble_pos_radius[2] -
                marble_radius * (1.0f - squash_z) -
                marble_radius * 0.30f * (1.0f - capture_gulp_scale);
            mv_ubo.marble_pos_radius[3] = gulp_r;
            mv_ubo.shape_scale[0] = squash_xy;
            mv_ubo.shape_scale[1] = squash_xy;
            mv_ubo.shape_scale[2] = squash_z;
            SDL_PushGPUVertexUniformData(cmd, 0, &mv_ubo, sizeof(mv_ubo));

            memcpy(mf_ubo.marble_pos_radius, mv_ubo.marble_pos_radius, sizeof(mf_ubo.marble_pos_radius));
            memcpy(mf_ubo.shape_scale, mv_ubo.shape_scale, sizeof(mf_ubo.shape_scale));
            mf_ubo.shape_scale[3] =
                (g_visual_style == HD_STYLE_RETRO_1984) ? 1.0f : 0.0f;
            mf_ubo.marble_quat[0] = marble_quat.x;
            mf_ubo.marble_quat[1] = marble_quat.y;
            mf_ubo.marble_quat[2] = marble_quat.z;
            mf_ubo.marble_quat[3] = marble_quat.w;
            SDL_PushGPUFragmentUniformData(cmd, 0, &mf_ubo, sizeof(mf_ubo));
            SDL_DrawGPUIndexedPrimitives(pass, st->marble_box_index_count, 1, 0, 0, 0);

            mv_ubo.shape_scale[0] = mv_ubo.shape_scale[1] = mv_ubo.shape_scale[2] = 1.0f;
            memcpy(mf_ubo.shape_scale, mv_ubo.shape_scale, sizeof(mf_ubo.shape_scale));
            mf_ubo.shape_scale[3] =
                (g_visual_style == HD_STYLE_RETRO_1984) ? 1.0f : 0.0f;

            /* Arcade-matched stun: short yellow/red streaks and tight pin sparks. */
            if (!look_target_mode && dizzy_visual_time > 0.0f) {
                static const float stun_colors[2][3] = {
                    {1.00f, 0.78f, 0.08f},
                    {1.00f, 0.10f, 0.035f},
                };
                float dz_fade = clamp_f(dizzy_visual_time / 0.12f, 0.0f, 1.0f);
                int st_i;
                for (st_i = 0; st_i < 8; ++st_i) {
                    bool is_spark = st_i >= 5;
                    float theta = view->elapsed * (is_spark ? -10.5f : 7.8f) +
                                  (float)st_i * (TAU_F / 8.0f);
                    float orbit_r = marble_radius * (0.94f +
                                      0.10f * sinf(theta * 1.7f));
                    float sprite_r = marble_radius *
                                     (is_spark ? 0.095f : 0.25f) * dz_fade;
                    float sx = render_marble_pos.x + cosf(theta) * orbit_r;
                    float sy = render_marble_pos.y + sinf(theta) * orbit_r;
                    float sz = render_marble_pos.z + marble_radius * 0.42f +
                               sinf(theta * 1.6f) * marble_radius * 0.22f;

                    mv_ubo.marble_pos_radius[0] = sx;
                    mv_ubo.marble_pos_radius[1] = sy;
                    mv_ubo.marble_pos_radius[2] = sz;
                    mv_ubo.marble_pos_radius[3] = sprite_r;
                    SDL_PushGPUVertexUniformData(cmd, 0, &mv_ubo, sizeof(mv_ubo));

                    mf_ubo.marble_pos_radius[0] = sx;
                    mf_ubo.marble_pos_radius[1] = sy;
                    mf_ubo.marble_pos_radius[2] = sz;
                    mf_ubo.marble_pos_radius[3] = -sprite_r;
                    mf_ubo.marble_quat[0] = (is_spark ? -1.0f : 1.0f) *
                                            (0.01f + fabsf(fmodf(theta, TAU_F)));
                    mf_ubo.marble_quat[1] = stun_colors[st_i & 1][0];
                    mf_ubo.marble_quat[2] = stun_colors[st_i & 1][1];
                    mf_ubo.marble_quat[3] = stun_colors[st_i & 1][2];
                    SDL_PushGPUFragmentUniformData(cmd, 0, &mf_ubo, sizeof(mf_ubo));
                    SDL_DrawGPUIndexedPrimitives(pass, st->marble_box_index_count, 1, 0, 0, 0);
                }
            }

            /* Finish Crossing Payoff Burst: 8 Rising & Orbiting 3D Tron Celebration Stars */
            if (!look_target_mode && finish_burst_time > 0.001f) {
                static const float celeb_colors[8][3] = {
                    {1.00f, 0.84f, 0.14f}, /* Arcade Gold */
                    {0.14f, 0.96f, 1.00f}, /* Electric Cyan */
                    {1.00f, 0.26f, 0.72f}, /* Neon Magenta */
                    {0.22f, 1.00f, 0.64f}, /* Emerald Mint */
                    {1.00f, 0.90f, 0.24f}, /* Solar Gold */
                    {0.28f, 0.82f, 1.00f}, /* Sky Cyan */
                    {1.00f, 0.45f, 0.18f}, /* WipEout Amber */
                    {0.45f, 1.00f, 0.85f}, /* Seafoam Neon */
                };
                int c_i;
                for (c_i = 0; c_i < 8; ++c_i) {
                    float phase = fmodf(finish_burst_time * 0.85f + (float)c_i * 0.125f, 1.0f);
                    float theta = finish_burst_time * 4.2f + (float)c_i * (TAU_F / 8.0f);
                    float orbit_r = finish_rad * (0.65f + 0.95f * phase);
                    float star_r  = marble_radius * 0.32f * sinf(phase * PI_F);
                    if (star_r > 0.03f && star_r < 0.42f) {
                        float sx = render_finish_center.x + cosf(theta) * orbit_r;
                        float sy = render_finish_center.y + sinf(theta) * orbit_r;
                        float sz = render_finish_center.z + 0.35f + phase * 2.55f;

                        mv_ubo.marble_pos_radius[0] = sx;
                        mv_ubo.marble_pos_radius[1] = sy;
                        mv_ubo.marble_pos_radius[2] = sz;
                        mv_ubo.marble_pos_radius[3] = star_r;
                        SDL_PushGPUVertexUniformData(cmd, 0, &mv_ubo, sizeof(mv_ubo));

                        mf_ubo.marble_pos_radius[0] = sx;
                        mf_ubo.marble_pos_radius[1] = sy;
                        mf_ubo.marble_pos_radius[2] = sz;
                        mf_ubo.marble_pos_radius[3] = -(1.5f + star_r);
                        mf_ubo.marble_quat[0] = finish_burst_time * 6.0f + (float)c_i * 0.9f;
                        mf_ubo.marble_quat[1] = celeb_colors[c_i][0];
                        mf_ubo.marble_quat[2] = celeb_colors[c_i][1];
                        mf_ubo.marble_quat[3] = celeb_colors[c_i][2];
                        SDL_PushGPUFragmentUniformData(cmd, 0, &mf_ubo, sizeof(mf_ubo));
                        SDL_DrawGPUIndexedPrimitives(pass, st->marble_box_index_count, 1, 0, 0, 0);
                    }
                }
            }
        }

        /*
         * Authoritative hazard actors.  Presentation is derived entirely from
         * RenderView state; no renderer-side actor simulation survives a
         * restart, time-up, or level change.
         */
        {
            size_t visible_hazards = visible_authoritative_hazard_slots(
                view, look_target_mode, splash_active);
            for (i = 0; i < visible_hazards; ++i) {
                const NativeHazardState *hazard = &view->hazards[i];
                NativeHazardSpec spec = view_hazard_spec(view, i);
                Vec3 h_pos;
                Vec3 h_dir;
                float h_radius;
                float render_hz;
                float visual_bound;
                float encoded_radius;

                if (!hazard->active) continue;
                h_pos = lerp_vec3(hazard->previous_position, hazard->position,
                                  view->interpolation_alpha);
                h_dir = hazard_visual_direction(view, i, h_pos);
                h_radius = hazard->effective_radius > 0.01f
                               ? hazard->effective_radius
                               : spec.radius;
                if (hazard->type == HAZARD_ACID_OOZE) {
                    float deck_z = hazard_deck_height(view, i, h_pos);
                    render_hz = hd_gpu_render_z(deck_z) + h_radius * 0.24f;
                    visual_bound = h_radius * 1.08f;
                    encoded_radius = -(6.0f + h_radius);
                } else if (hazard->type == HAZARD_POPUP_BUMPER) {
                    render_hz = hd_gpu_render_sphere_center_z(h_pos.z, h_radius);
                    visual_bound = h_radius * 1.12f;
                    encoded_radius = -(8.0f + h_radius);
                } else {
                    render_hz = hd_gpu_render_sphere_center_z(h_pos.z, h_radius);
                    visual_bound = h_radius * 1.95f;
                    encoded_radius = -(4.0f + h_radius);
                }

                mv_ubo.marble_pos_radius[0] = h_pos.x;
                mv_ubo.marble_pos_radius[1] = h_pos.y;
                mv_ubo.marble_pos_radius[2] = render_hz;
                mv_ubo.marble_pos_radius[3] = visual_bound;
                SDL_PushGPUVertexUniformData(cmd, 0, &mv_ubo, sizeof(mv_ubo));

                mf_ubo.marble_pos_radius[0] = h_pos.x;
                mf_ubo.marble_pos_radius[1] = h_pos.y;
                mf_ubo.marble_pos_radius[2] = render_hz;
                mf_ubo.marble_pos_radius[3] = encoded_radius;
                mf_ubo.marble_quat[0] = h_dir.x;
                mf_ubo.marble_quat[1] = h_dir.y;
                mf_ubo.marble_quat[2] = hazard_phase_progress(view, i);
                mf_ubo.marble_quat[3] = (float)hazard->phase;
                SDL_PushGPUFragmentUniformData(cmd, 0, &mf_ubo, sizeof(mf_ubo));
                SDL_DrawGPUIndexedPrimitives(pass, st->marble_box_index_count,
                                             1, 0, 0, 0);
            }
        }

        /* Draw Black Chrome Steelie where the simulation has it. */
        if (has_steelie) {
            mv_ubo.marble_pos_radius[0] = render_steelie_pos.x;
            mv_ubo.marble_pos_radius[1] = render_steelie_pos.y;
            mv_ubo.marble_pos_radius[2] = render_steelie_pos.z;
            mv_ubo.marble_pos_radius[3] = steelie_rad;
            SDL_PushGPUVertexUniformData(cmd, 0, &mv_ubo, sizeof(mv_ubo));

            mf_ubo.marble_pos_radius[0] = render_steelie_pos.x;
            mf_ubo.marble_pos_radius[1] = render_steelie_pos.y;
            mf_ubo.marble_pos_radius[2] = render_steelie_pos.z;
            mf_ubo.marble_pos_radius[3] = -(10.0f + steelie_rad);
            SDL_PushGPUFragmentUniformData(cmd, 0, &mf_ubo, sizeof(mf_ubo));
            SDL_DrawGPUIndexedPrimitives(pass, st->marble_box_index_count, 1, 0, 0, 0);
        }
        if (!splash_active && view->steelie2_active && view->steelie2_radius > 0.0f) {
            Vec3 steelie2_pos = lerp_vec3(view->previous_steelie2_position,
                                          view->steelie2_position,
                                          view->interpolation_alpha);
            Vec3 render_steelie2_pos = hd_gpu_render_sphere_center(
                steelie2_pos, view->steelie2_radius);
            mv_ubo.marble_pos_radius[0] = render_steelie2_pos.x;
            mv_ubo.marble_pos_radius[1] = render_steelie2_pos.y;
            mv_ubo.marble_pos_radius[2] = render_steelie2_pos.z;
            mv_ubo.marble_pos_radius[3] = view->steelie2_radius;
            SDL_PushGPUVertexUniformData(cmd, 0, &mv_ubo, sizeof(mv_ubo));

            mf_ubo.marble_pos_radius[0] = render_steelie2_pos.x;
            mf_ubo.marble_pos_radius[1] = render_steelie2_pos.y;
            mf_ubo.marble_pos_radius[2] = render_steelie2_pos.z;
            mf_ubo.marble_pos_radius[3] = -(10.0f + view->steelie2_radius);
            SDL_PushGPUFragmentUniformData(cmd, 0, &mf_ubo, sizeof(mf_ubo));
            SDL_DrawGPUIndexedPrimitives(pass, st->marble_box_index_count, 1, 0, 0, 0);
        }

        /* Draw static 3D warp/tube portals (Beginner & Intermediate) and Silly's catapult launch pad. */
        if (!look_target_mode && !splash_active &&
            view->level != NULL && view->level->has_arcade_race &&
            (view->level->arcade_race == 1u ||
             view->level->arcade_race == 2u ||
             view->level->arcade_race == 4u)) {
            typedef struct WarpPortalVisual {
                float x, y, z, r;
                float dir_x, dir_y, is_exit;
            } WarpPortalVisual;
            static const WarpPortalVisual beginner_portals[] = {
                {16.250f, 19.600f, -6.2500f, 0.25f,  0.0f, -1.0f, 0.0f},
                {16.375f, 15.625f, -5.0625f, 0.26f,  1.0f,  0.0f, 1.0f},
                {20.375f, 21.515f, -6.5000f, 0.25f,  0.0f,  1.0f, 0.0f},
                {21.625f, 21.515f, -6.5000f, 0.25f,  0.0f,  1.0f, 0.0f},
                {20.875f, 23.125f, -8.0000f, 0.26f,  0.0f,  1.0f, 1.0f},
            };
            static const WarpPortalVisual intermediate_portals[] = {
                {18.775f, 18.375f, -2.0000f, 0.26f,  1.0f,  0.0f, 0.0f},
                {18.775f, 20.000f, -2.0000f, 0.26f,  1.0f,  0.0f, 0.0f},
                {20.625f, 19.375f, -7.3750f, 0.27f,  0.0f,  1.0f, 1.0f},
            };
            static const WarpPortalVisual silly_portals[] = {
                {22.000f, 22.250f, -4.3750f, 0.36f, -0.70710678f, -0.70710678f, 2.0f},
            };
            const WarpPortalVisual *portals =
                view->level->arcade_race == 1u
                    ? beginner_portals
                    : (view->level->arcade_race == 2u ? intermediate_portals
                                                      : silly_portals);
            size_t portal_count =
                view->level->arcade_race == 1u
                    ? sizeof(beginner_portals) / sizeof(beginner_portals[0])
                    : (view->level->arcade_race == 2u
                           ? sizeof(intermediate_portals) /
                                 sizeof(intermediate_portals[0])
                           : sizeof(silly_portals) / sizeof(silly_portals[0]));
            size_t p_i;

            mv_ubo.shape_scale[0] = 1.0f;
            mv_ubo.shape_scale[1] = 1.0f;
            mv_ubo.shape_scale[2] = 1.0f;
            mv_ubo.shape_scale[3] = 0.0f;
            memcpy(mf_ubo.shape_scale, mv_ubo.shape_scale,
                   sizeof(mf_ubo.shape_scale));
            mf_ubo.shape_scale[3] =
                (g_visual_style == HD_STYLE_RETRO_1984) ? 1.0f : 0.0f;
            for (p_i = 0; p_i < portal_count; ++p_i) {
                const WarpPortalVisual *wp = &portals[p_i];
                float rz = hd_gpu_render_z(wp->z);
                float bound_r = wp->r * 1.45f;

                mv_ubo.marble_pos_radius[0] = wp->x;
                mv_ubo.marble_pos_radius[1] = wp->y;
                mv_ubo.marble_pos_radius[2] = rz;
                mv_ubo.marble_pos_radius[3] = bound_r;
                SDL_PushGPUVertexUniformData(cmd, 0, &mv_ubo, sizeof(mv_ubo));

                mf_ubo.marble_pos_radius[0] = wp->x;
                mf_ubo.marble_pos_radius[1] = wp->y;
                mf_ubo.marble_pos_radius[2] = rz;
                mf_ubo.marble_pos_radius[3] = -(16.0f + wp->r);
                mf_ubo.marble_quat[0] = wp->dir_x;
                mf_ubo.marble_quat[1] = wp->dir_y;
                mf_ubo.marble_quat[2] = wp->is_exit;
                mf_ubo.marble_quat[3] = 1.0f;
                SDL_PushGPUFragmentUniformData(cmd, 0, &mf_ubo, sizeof(mf_ubo));
                SDL_DrawGPUIndexedPrimitives(pass, st->marble_box_index_count,
                                             1, 0, 0, 0);
            }
        }

        SDL_EndGPURenderPass(pass);
    }

    /* --- PASS 3: HDR10 ST2084 PQ / SDR ACES Tonemap, Highlight Bloom & SDF HUD --- */
    {
        SDL_GPUColorTargetInfo cti;
        SDL_GPURenderPass *pass;
        SDL_GPUTextureSamplerBinding hdr_bind = {st->tex_hdr, st->sampler_linear};
        PostFragUBO pf_ubo;
        float hdr_mode = (!download_to_tb && st->hdr_active) ? 1.0f : 0.0f;

        memset(&cti, 0, sizeof(cti));
        cti.texture = final_target;
        cti.load_op = SDL_GPU_LOADOP_DONT_CARE;
        cti.store_op = SDL_GPU_STOREOP_STORE;

        pass = SDL_BeginGPURenderPass(cmd, &cti, 1, NULL);
        SDL_BindGPUGraphicsPipeline(pass, st->pipe_post);
        pf_ubo.resolution_exposure_bloom[0] = (float)st->internal_w;
        pf_ubo.resolution_exposure_bloom[1] = (float)st->internal_h;
        pf_ubo.resolution_exposure_bloom[2] =
            (g_visual_style == HD_STYLE_RETRO_1984) ? 1.00f : 1.08f;
        pf_ubo.resolution_exposure_bloom[3] =
            (g_visual_style == HD_STYLE_RETRO_1984)
                ? 0.0f
                : ((st->preset == HD_PRESET_LOW) ? 0.14f : 0.32f);
        pf_ubo.hdr_params[0] = hdr_mode;
        pf_ubo.hdr_params[1] = st->paper_white_nits;
        pf_ubo.hdr_params[2] = st->peak_nits;
        pf_ubo.hdr_params[3] = splash_active ? splash_t : view->elapsed;
        SDL_PushGPUFragmentUniformData(cmd, 0, &pf_ubo, sizeof(pf_ubo));
        SDL_BindGPUFragmentSamplers(pass, 0, &hdr_bind, 1);
        SDL_DrawGPUPrimitives(pass, 3, 1, 0, 0);

        if (ui_vert_count > 0) {
            SDL_GPUBufferBinding ui_vbind = {st->vb_ui, 0};
            UiVertUBO uv_ubo = {{
                (float)width, (float)height, hdr_mode, st->paper_white_nits
            }};
            SDL_BindGPUGraphicsPipeline(pass, st->pipe_ui);
            SDL_PushGPUVertexUniformData(cmd, 0, &uv_ubo, sizeof(uv_ubo));
            SDL_BindGPUVertexBuffers(pass, 0, &ui_vbind, 1);
            SDL_DrawGPUPrimitives(pass, ui_vert_count, 1, 0, 0);
        }
        SDL_EndGPURenderPass(pass);
    }

    if (download_to_tb) {
        SDL_GPUCopyPass *copy = SDL_BeginGPUCopyPass(cmd);
        SDL_GPUTextureRegion src;
        SDL_GPUTextureTransferInfo dst;
        SDL_GPUFence *fence;

        memset(&src, 0, sizeof(src));
        src.texture = final_target;
        src.w = (uint32_t)width;
        src.h = (uint32_t)height;
        src.d = 1;
        memset(&dst, 0, sizeof(dst));
        dst.transfer_buffer = st->readback_tb;
        dst.offset = 0;
        dst.pixels_per_row = (uint32_t)width;
        dst.rows_per_layer = (uint32_t)height;
        SDL_DownloadFromGPUTexture(copy, &src, &dst);
        SDL_EndGPUCopyPass(copy);

        fence = SDL_SubmitGPUCommandBufferAndAcquireFence(cmd);
        if (fence == NULL) return false;
        SDL_WaitForGPUFences(st->device, true, &fence, 1);
        SDL_ReleaseGPUFence(st->device, fence);
    } else if (wait_for_fence) {
        SDL_GPUFence *fence = SDL_SubmitGPUCommandBufferAndAcquireFence(cmd);
        if (fence == NULL) return false;
        SDL_WaitForGPUFences(st->device, true, &fence, 1);
        SDL_ReleaseGPUFence(st->device, fence);
    } else {
        SDL_SubmitGPUCommandBuffer(cmd);
    }
    return true;
}

/* --- Public Entrypoints --- */

void hd_gpu_set_camera_profile(HdCameraProfile profile)
{
    if (profile < HD_CAMERA_ARCADE || profile > HD_CAMERA_LEGACY) {
        profile = HD_CAMERA_ARCADE;
    }
    g_camera_profile = profile;
}

void hd_gpu_set_visual_style(HdVisualStyle style)
{
    if (style != HD_STYLE_RETRO_1984) {
        style = HD_STYLE_NEON_HD;
    }
    g_visual_style = style;
}

HdVisualStyle hd_gpu_get_visual_style(void)
{
    return g_visual_style;
}

float hd_gpu_camera_distance_scale(HdCameraProfile profile,
                                   float marble_radius, float speed)
{
    float scale = 1.0f;
    float speed_pullback;
    if (!isfinite(marble_radius) || marble_radius <= 0.0f) {
        marble_radius = 0.72f;
    }
    if (!isfinite(speed) || speed < 0.0f) speed = 0.0f;

    if (profile != HD_CAMERA_LEGACY) {
        /*
         * 0.535 is the empirical reference radius that maps the current
         * 18-degree lens to the arcade's measured 5.8%-of-screen marble at
         * radius 0.155. Legacy 0.72-radius races therefore remain unchanged.
         */
        scale = clamp_f(marble_radius / 0.535f, 0.20f, 1.0f);
        if (profile == HD_CAMERA_WIDE) scale *= 1.30f;
    }
    speed_pullback = 1.0f + clamp_f(speed * 0.008f, 0.0f, 0.06f);
    return scale * speed_pullback;
}

Vec3 hd_gpu_camera_eye_offset(HdCameraProfile profile, float scale)
{
    /*
     * Keep the 57.046-world-unit reference range (and therefore marble size)
     * while matching the arcade projection sx=-8x+8y, sy=4x+4y-z: a ground
     * axis therefore has screen slope 0.5 at a 30-degree eye elevation.
     * Wide keeps this direction; legacy preserves its historical look target.
     */
    const Vec3 legacy = {31.0f, 31.0f, 36.5f};
    const Vec3 arcade = {34.933419f, 34.933419f, 28.523017f};
    Vec3 offset;
    if (!isfinite(scale) || scale <= 0.0f) scale = 1.0f;
    if (profile < HD_CAMERA_ARCADE || profile > HD_CAMERA_LEGACY) {
        profile = HD_CAMERA_ARCADE;
    }
    offset = profile == HD_CAMERA_LEGACY ? legacy : arcade;
    return (Vec3){offset.x * scale, offset.y * scale, offset.z * scale};
}

float hd_gpu_camera_follow_alpha(float frame_seconds, float response)
{
    if (!isfinite(frame_seconds) || frame_seconds <= 0.0f ||
        !isfinite(response) || response <= 0.0f) {
        return 0.0f;
    }
    /* Preserve elapsed time at low frame rates; bound only pathological stalls. */
    frame_seconds = fminf(frame_seconds, 0.25f);
    return -expm1f(-response * frame_seconds);
}

bool hd_gpu_probe_splash_scene(const RenderView *view,
                               HdCameraProfile profile,
                               float splash_time,
                               int width,
                               int height,
                               HdGpuSplashProbe *probe)
{
    SplashScenePose pose;
    UiBatch b;
    float s;
    uint64_t hash = UINT64_C(14695981039346656037);
    uint32_t i;

    if (probe == NULL) return false;
    memset(probe, 0, sizeof(*probe));
    if (view == NULL || view->level == NULL || width <= 0 || height <= 0) {
        return false;
    }
    if (!compute_splash_scene_pose(view, profile, splash_time, &pose)) {
        return false;
    }

    b.verts = malloc(MAX_UI_VERTS * sizeof(UiVertex));
    b.count = 0;
    if (b.verts == NULL) return false;

    s = compute_ui_layout_scale(width, height, true);
    draw_splash_screen_ui(&b, view, width, height, s, splash_time);

    probe->marble_position =
        hd_gpu_render_sphere_center(pose.marble_pos, pose.marble_radius);
    probe->marble_radius = pose.marble_radius;
    probe->marble_orientation = pose.marble_quat;
    probe->camera_target = hd_gpu_render_point(pose.camera_target);
    probe->camera_eye_offset = pose.camera_eye_offset;
    probe->camera_eye = (Vec3){
        probe->camera_target.x + probe->camera_eye_offset.x,
        probe->camera_target.y + probe->camera_eye_offset.y,
        probe->camera_target.z + probe->camera_eye_offset.z,
    };
    probe->camera_distance_scale = pose.camera_distance_scale;
    probe->steelie_active = pose.has_steelie;
    probe->steelie_position = pose.has_steelie
                                  ? hd_gpu_render_sphere_center(
                                        pose.steelie_pos, pose.steelie_rad)
                                  : pose.steelie_pos;
    probe->steelie_radius = pose.steelie_rad;
    probe->active_hazard_count = count_rendered_authoritative_hazards(
        view, false, view->mode == GAME_TITLE);
    probe->ui_vertex_count = b.count;
    probe->ui_vertex_capacity = MAX_UI_VERTS;
    probe->ui_min_x = 1e9f;
    probe->ui_min_y = 1e9f;
    probe->ui_max_x = -1e9f;
    probe->ui_max_y = -1e9f;
    probe->neon_quads_cover_discard = true;
    probe->echo_quads_cover_discard = true;

    hash = mesh_probe_hash_u32(hash, b.count);
    for (i = 0; i < b.count; ++i) {
        const UiVertex *v = &b.verts[i];
        if (v->x < probe->ui_min_x) probe->ui_min_x = v->x;
        if (v->y < probe->ui_min_y) probe->ui_min_y = v->y;
        if (v->x > probe->ui_max_x) probe->ui_max_x = v->x;
        if (v->y > probe->ui_max_y) probe->ui_max_y = v->y;

        if ((i % 6u) == 0u) {
            int mode = (int)floorf(v->pw + 0.5f);
            if (mode == 4) {
                float radius = v->py;
                float halo_scale = fmaxf(v->pz, 1.0f);
                float halo_decay = fmaxf(radius * halo_scale, 1.25f);
                float pad = fabsf(v->v);
                float edge_halo = 0.52f * expf(-fmaxf(0.0f, pad - radius) /
                                               halo_decay);
                if (edge_halo > 0.002f) {
                    probe->neon_quads_cover_discard = false;
                }
            } else if (mode == 5) {
                float rad = v->px;
                float thick = v->py;
                float halo_decay = fmaxf(thick * 1.8f, 1.5f);
                float ext = fabsf(v->u);
                float edge_halo = 0.50f * expf(-fmaxf(0.0f, ext - rad - thick) /
                                               halo_decay);
                if (edge_halo > 0.002f) {
                    probe->echo_quads_cover_discard = false;
                }
            }
        }

        hash = mesh_probe_hash_float(hash, v->x);
        hash = mesh_probe_hash_float(hash, v->y);
        hash = mesh_probe_hash_float(hash, v->u);
        hash = mesh_probe_hash_float(hash, v->v);
        hash = mesh_probe_hash_float(hash, v->r);
        hash = mesh_probe_hash_float(hash, v->g);
        hash = mesh_probe_hash_float(hash, v->b);
        hash = mesh_probe_hash_float(hash, v->a);
        hash = mesh_probe_hash_float(hash, v->px);
        hash = mesh_probe_hash_float(hash, v->py);
        hash = mesh_probe_hash_float(hash, v->pz);
        hash = mesh_probe_hash_float(hash, v->pw);
    }
    probe->ui_content_hash = hash;
    free(b.verts);
    return true;
}

void hd_gpu_set_hdr_config(bool enable_hdr, float peak_nits, float paper_white_nits)
{
    init_hdr_defaults(&g_gpu);
    g_gpu.hdr_enabled = enable_hdr;
    if (peak_nits >= 200.0f && peak_nits <= 10000.0f) {
        g_gpu.peak_nits = peak_nits;
    }
    if (paper_white_nits >= 80.0f && paper_white_nits <= 1000.0f) {
        g_gpu.paper_white_nits = paper_white_nits;
    }
}

const char *hd_gpu_get_swapchain_composition_name(void)
{
    init_hdr_defaults(&g_gpu);
    return g_gpu.composition_name ? g_gpu.composition_name : "OFFSCREEN_SDR";
}

bool hd_gpu_init_window(SDL_Window *window, HdPreset preset)
{
    if (!ensure_gpu_device(preset, SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM)) {
        return false;
    }
    if (g_gpu.claimed_window != window) {
        SDL_GPUTextureFormat swap_fmt;
        SDL_DisplayID disp_id;
        const SDL_DisplayMode *disp_mode;

        if (!SDL_ClaimWindowForGPUDevice(g_gpu.device, window)) {
            fprintf(stderr, "SDL_ClaimWindowForGPUDevice failed: %s\n", SDL_GetError());
            return false;
        }
        g_gpu.claimed_window = window;

        g_gpu.hdr_active = false;
        g_gpu.composition_name = "SDR";
        if (g_gpu.hdr_enabled &&
            SDL_WindowSupportsGPUSwapchainComposition(
                g_gpu.device, window, SDL_GPU_SWAPCHAINCOMPOSITION_HDR10_ST2084)) {
            if (SDL_SetGPUSwapchainParameters(
                    g_gpu.device, window,
                    SDL_GPU_SWAPCHAINCOMPOSITION_HDR10_ST2084,
                    SDL_GPU_PRESENTMODE_VSYNC)) {
                g_gpu.hdr_active = true;
                g_gpu.composition_name = "HDR10_ST2084";
            }
        }
        if (!g_gpu.hdr_active) {
            SDL_SetGPUSwapchainParameters(
                g_gpu.device, window,
                SDL_GPU_SWAPCHAINCOMPOSITION_SDR,
                SDL_GPU_PRESENTMODE_VSYNC);
        }

        swap_fmt = SDL_GetGPUSwapchainTextureFormat(g_gpu.device, window);
        if (!rebuild_present_pipelines(&g_gpu, swap_fmt)) {
            return false;
        }

        disp_id = SDL_GetDisplayForWindow(window);
        disp_mode = disp_id ? SDL_GetCurrentDisplayMode(disp_id) : NULL;
        (void)disp_mode;
        /* 120 Hz native presentation unlocked on default/high; 60 Hz fallback on low preset only */
        g_gpu.pace_60hz = (g_gpu.preset == HD_PRESET_LOW);
        g_gpu.next_present_ns = SDL_GetTicksNS();
    }
    return true;
}

bool hd_gpu_render_window(SDL_Window *window, const RenderView *view)
{
    SDL_GPUCommandBuffer *cmd;
    SDL_GPUTexture *swapchain = NULL;
    Uint32 sw = 0, sh = 0;
    bool ok;
    if (!hd_gpu_init_window(window, g_gpu.preset)) {
        return false;
    }
    cmd = SDL_AcquireGPUCommandBuffer(g_gpu.device);
    if (cmd == NULL) return false;
    if (!SDL_WaitAndAcquireGPUSwapchainTexture(cmd, window, &swapchain, &sw, &sh)) {
        SDL_CancelGPUCommandBuffer(cmd);
        return false;
    }
    if (swapchain == NULL || sw == 0 || sh == 0) {
        SDL_SubmitGPUCommandBuffer(cmd);
        return true;
    }
    if (!ensure_render_targets(&g_gpu, (int)sw, (int)sh, false)) {
        SDL_SubmitGPUCommandBuffer(cmd);
        return false;
    }
    ok = execute_gpu_frame(&g_gpu, view, cmd, swapchain, (int)sw, (int)sh, false, false);
    if (ok && g_gpu.pace_60hz) {
        const uint64_t frame_period_ns = 16666667ULL;
        uint64_t now = SDL_GetTicksNS();
        if (g_gpu.next_present_ns == 0 || now > g_gpu.next_present_ns + frame_period_ns) {
            g_gpu.next_present_ns = now + frame_period_ns;
        } else {
            if (g_gpu.next_present_ns > now) {
                SDL_DelayNS(g_gpu.next_present_ns - now);
            }
            g_gpu.next_present_ns += frame_period_ns;
        }
    }
    return ok;
}

bool hd_gpu_render_to_sdl_renderer(SDL_Renderer *renderer, const RenderView *view)
{
    int w = 0, h = 0;
    const void *pixels;
    if (!SDL_GetRenderOutputSize(renderer, &w, &h) || w <= 0 || h <= 0) {
        return false;
    }
    if (!ensure_gpu_device(HD_PRESET_DEFAULT, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM) ||
        !rebuild_present_pipelines(&g_gpu, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM) ||
        !ensure_render_targets(&g_gpu, w, h, true)) {
        return false;
    }
    if (!execute_gpu_frame(&g_gpu, view, NULL, g_gpu.tex_ldr, w, h, true, false)) {
        return false;
    }
    if (g_gpu.bridge_renderer != renderer || g_gpu.bridge_w != w ||
        g_gpu.bridge_h != h || g_gpu.bridge_tex == NULL) {
        if (g_gpu.bridge_tex != NULL) {
            SDL_DestroyTexture(g_gpu.bridge_tex);
        }
        g_gpu.bridge_tex = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ABGR8888,
                                             SDL_TEXTUREACCESS_STREAMING, w, h);
        g_gpu.bridge_renderer = renderer;
        g_gpu.bridge_w = w;
        g_gpu.bridge_h = h;
    }
    if (g_gpu.bridge_tex == NULL) return false;

    pixels = SDL_MapGPUTransferBuffer(g_gpu.device, g_gpu.readback_tb, false);
    if (pixels == NULL) return false;
    SDL_UpdateTexture(g_gpu.bridge_tex, NULL, pixels, w * 4);
    SDL_UnmapGPUTransferBuffer(g_gpu.device, g_gpu.readback_tb);

    return SDL_RenderTexture(renderer, g_gpu.bridge_tex, NULL, NULL) &&
           SDL_RenderPresent(renderer);
}

static void *hd_gpu_render_offscreen_map(const RenderView *view, int width,
                                        int height, HdPreset preset)
{
    if (view == NULL || width <= 0 || height <= 0) return NULL;
    if (!ensure_gpu_device(preset, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM) ||
        !rebuild_present_pipelines(&g_gpu, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM) ||
        !ensure_render_targets(&g_gpu, width, height, true)) {
        return NULL;
    }
    if (!execute_gpu_frame(&g_gpu, view, NULL, g_gpu.tex_ldr, width, height,
                           true, false)) {
        return NULL;
    }
    return SDL_MapGPUTransferBuffer(g_gpu.device, g_gpu.readback_tb, false);
}

bool hd_gpu_render_rgba_frame(const RenderView *view, int width, int height,
                              HdPreset preset, uint8_t *rgba_out)
{
    void *pixels;
    if (rgba_out == NULL) return false;
    pixels = hd_gpu_render_offscreen_map(view, width, height, preset);
    if (pixels == NULL) return false;
    memcpy(rgba_out, pixels, (size_t)width * (size_t)height * 4u);
    SDL_UnmapGPUTransferBuffer(g_gpu.device, g_gpu.readback_tb);
    return true;
}

bool hd_gpu_save_preview_bmp(const RenderView *view, int width, int height,
                             HdPreset preset, const char *bmp_path)
{
    void *pixels;
    SDL_Surface *surf;
    bool ok;
    pixels = hd_gpu_render_offscreen_map(view, width, height, preset);
    if (pixels == NULL) return false;
    surf = SDL_CreateSurfaceFrom(width, height, SDL_PIXELFORMAT_ABGR8888,
                                 pixels, width * 4);
    if (surf == NULL) {
        SDL_UnmapGPUTransferBuffer(g_gpu.device, g_gpu.readback_tb);
        return false;
    }
    ok = SDL_SaveBMP(surf, bmp_path);
    SDL_DestroySurface(surf);
    SDL_UnmapGPUTransferBuffer(g_gpu.device, g_gpu.readback_tb);
    return ok;
}

static int cmp_double(const void *a, const void *b)
{
    double da = *(const double *)a;
    double db = *(const double *)b;
    return (da > db) - (da < db);
}

bool hd_gpu_run_benchmark(const NativeLevel *level, int width, int height,
                          HdPreset preset, unsigned frames)
{
    NativeGame game;
    double *times_ms;
    unsigned i;
    double sum_ms = 0.0;
    double avg_ms, p99_ms, worst_ms;
    SDL_PropertiesID props;
    const char *dev_name;
    const char *drv_name;
    const char *drv_ver;
    const char *drv_info;
    const char *preset_str = (preset == HD_PRESET_HIGH) ? "high" :
                             (preset == HD_PRESET_LOW)  ? "low"  : "default";

    if (frames == 0) frames = 300;
    if (!ensure_gpu_device(preset, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM) ||
        !rebuild_present_pipelines(&g_gpu, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM) ||
        !ensure_render_targets(&g_gpu, width, height, true)) {
        fprintf(stderr, "benchmark failed: cannot initialize SDL_GPU device/targets\n");
        return false;
    }

    times_ms = malloc(frames * sizeof(double));
    if (times_ms == NULL) return false;

    native_game_init(&game, level);
    native_game_start(&game);
    for (i = 0; i < 360; ++i) {
        native_game_update(&game, 1.0f / 120.0f, 0);
    }

    for (i = 0; i < 8; ++i) {
        RenderView view = native_game_render_view(&game, 1.0f);
        if (!execute_gpu_frame(&g_gpu, &view, NULL, g_gpu.tex_ldr, width, height, false, true)) {
            free(times_ms);
            return false;
        }
    }

    for (i = 0; i < frames; ++i) {
        uint64_t t0, t1;
        RenderView view;
        uint32_t inp = (i < 120) ? INPUT_RIGHT :
                       (i < 240) ? INPUT_DOWN :
                       (i < 360) ? (INPUT_DOWN | INPUT_LEFT) : INPUT_LEFT;
        native_game_update(&game, 1.0f / 120.0f, inp);
        native_game_update(&game, 1.0f / 120.0f, inp);
        view = native_game_render_view(&game, 1.0f);

        t0 = SDL_GetTicksNS();
        if (!execute_gpu_frame(&g_gpu, &view, NULL, g_gpu.tex_ldr, width, height, false, true)) {
            free(times_ms);
            return false;
        }
        t1 = SDL_GetTicksNS();
        times_ms[i] = (double)(t1 - t0) / 1000000.0;
        sum_ms += times_ms[i];
    }

    qsort(times_ms, frames, sizeof(double), cmp_double);
    avg_ms = sum_ms / (double)frames;
    p99_ms = times_ms[(frames * 99) / 100];
    worst_ms = times_ms[frames - 1];

    props = SDL_GetGPUDeviceProperties(g_gpu.device);
    dev_name = SDL_GetStringProperty(props, SDL_PROP_GPU_DEVICE_NAME_STRING, "unknown");
    drv_name = SDL_GetStringProperty(props, SDL_PROP_GPU_DEVICE_DRIVER_NAME_STRING, "unknown");
    drv_ver  = SDL_GetStringProperty(props, SDL_PROP_GPU_DEVICE_DRIVER_VERSION_STRING, "unknown");
    drv_info = SDL_GetStringProperty(props, SDL_PROP_GPU_DEVICE_DRIVER_INFO_STRING, "");

    printf("bench: gpu=\"%s\" driver=\"%s %s %s\" composition=%s internal=%dx%d output=%dx%d "
           "preset=%s paper_white_nits=%.0f peak_nits=%.0f frames=%u avg_ms=%.3f p99_ms=%.3f "
           "(1pct_low_fps=%.1f) worst_ms=%.3f\n",
           dev_name, drv_name, drv_ver, drv_info,
           hd_gpu_get_swapchain_composition_name(),
           g_gpu.internal_w, g_gpu.internal_h, width, height, preset_str,
           g_gpu.paper_white_nits, g_gpu.peak_nits,
           frames, avg_ms, p99_ms, 1000.0 / fmax(0.001, p99_ms), worst_ms);

    free(times_ms);
    return true;
}

void hd_gpu_shutdown(void)
{
    if (g_gpu.bridge_tex) SDL_DestroyTexture(g_gpu.bridge_tex);
    if (g_gpu.device != NULL) {
        SDL_WaitForGPUIdle(g_gpu.device);
        if (g_gpu.vb_course)        SDL_ReleaseGPUBuffer(g_gpu.device, g_gpu.vb_course);
        if (g_gpu.ib_course)        SDL_ReleaseGPUBuffer(g_gpu.device, g_gpu.ib_course);
        if (g_gpu.vb_marble_box)    SDL_ReleaseGPUBuffer(g_gpu.device, g_gpu.vb_marble_box);
        if (g_gpu.ib_marble_box)    SDL_ReleaseGPUBuffer(g_gpu.device, g_gpu.ib_marble_box);
        if (g_gpu.vb_ui)            SDL_ReleaseGPUBuffer(g_gpu.device, g_gpu.vb_ui);
        if (g_gpu.tb_ui)            SDL_ReleaseGPUTransferBuffer(g_gpu.device, g_gpu.tb_ui);
        if (g_gpu.readback_tb)      SDL_ReleaseGPUTransferBuffer(g_gpu.device, g_gpu.readback_tb);
        if (g_gpu.tex_shadow)       SDL_ReleaseGPUTexture(g_gpu.device, g_gpu.tex_shadow);
        if (g_gpu.tex_hdr)          SDL_ReleaseGPUTexture(g_gpu.device, g_gpu.tex_hdr);
        if (g_gpu.tex_depth)        SDL_ReleaseGPUTexture(g_gpu.device, g_gpu.tex_depth);
        if (g_gpu.tex_ldr)          SDL_ReleaseGPUTexture(g_gpu.device, g_gpu.tex_ldr);
        if (g_gpu.sampler_linear)   SDL_ReleaseGPUSampler(g_gpu.device, g_gpu.sampler_linear);
        if (g_gpu.sampler_shadow)   SDL_ReleaseGPUSampler(g_gpu.device, g_gpu.sampler_shadow);
        if (g_gpu.pipe_shadow)      SDL_ReleaseGPUGraphicsPipeline(g_gpu.device, g_gpu.pipe_shadow);
        if (g_gpu.pipe_course)      SDL_ReleaseGPUGraphicsPipeline(g_gpu.device, g_gpu.pipe_course);
        if (g_gpu.pipe_course_retro) SDL_ReleaseGPUGraphicsPipeline(g_gpu.device, g_gpu.pipe_course_retro);
        if (g_gpu.pipe_marble)      SDL_ReleaseGPUGraphicsPipeline(g_gpu.device, g_gpu.pipe_marble);
        if (g_gpu.pipe_post)        SDL_ReleaseGPUGraphicsPipeline(g_gpu.device, g_gpu.pipe_post);
        if (g_gpu.pipe_ui)          SDL_ReleaseGPUGraphicsPipeline(g_gpu.device, g_gpu.pipe_ui);
        if (g_gpu.claimed_window)   SDL_ReleaseWindowFromGPUDevice(g_gpu.device, g_gpu.claimed_window);
        SDL_DestroyGPUDevice(g_gpu.device);
    }
    memset(&g_gpu, 0, sizeof(g_gpu));
}
