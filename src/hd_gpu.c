#include "hd_gpu.h"
#include "shaders_embedded.h"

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
} SceneFragUBO;

typedef struct MarbleVertUBO {
    float view_proj[16];
    float marble_pos_radius[4];
} MarbleVertUBO;

typedef struct MarbleFragUBO {
    float view_proj[16];
    float camera_pos_time[4];
    float marble_pos_radius[4];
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
    MAX_COURSE_VERTS = 262144,
    MAX_COURSE_INDICES = 524288,
    MAX_UI_VERTS = 65536,
};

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

    Vec3 trail_pos[4];
    float trail_strength[4];
    float last_trail_time;

    Vec3 shock_pos[4];
    float shock_radius[4];
    unsigned next_shock_slot;

    uint64_t last_frame_ns;
    float smooth_frame_ms;
} HdGpuState;

static HdGpuState g_gpu;

/* --- Math & Matrix Utilities (Column-Major for GLSL) --- */

static float clamp_f(float v, float lo, float hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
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
    m[0] = -sx; m[4] = -sy; m[8]  = -sz; m[12] =  (sx * eye.x + sy * eye.y + sz * eye.z);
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
} MeshBuilder;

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
static void mb_add_bumper_mesh(MeshBuilder *mb, const NativeLevel *level,
                               const Bumper *bumper)
{
    enum { SLICES = 28, RINGS = 9 };
    float ground = 0.0f;
    float r, g, b;
    int ring, s;
    float rad = bumper->radius;

    if (!native_level_height(level, bumper->x, bumper->y, &ground, NULL)) {
        return;
    }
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

static bool rebuild_course_mesh(HdGpuState *st, const NativeLevel *level)
{
    MeshBuilder mb;
    size_t i;

    if (st->cached_level == level && st->vb_course != NULL && st->ib_course != NULL) {
        return true;
    }
    if (st->vb_course != NULL) {
        SDL_ReleaseGPUBuffer(st->device, st->vb_course);
        st->vb_course = NULL;
    }
    if (st->ib_course != NULL) {
        SDL_ReleaseGPUBuffer(st->device, st->ib_course);
        st->ib_course = NULL;
    }

    mb.verts = malloc(MAX_COURSE_VERTS * sizeof(CourseVertex));
    mb.indices = malloc(MAX_COURSE_INDICES * sizeof(uint32_t));
    mb.vcount = 0;
    mb.icount = 0;
    if (mb.verts == NULL || mb.indices == NULL) {
        free(mb.verts);
        free(mb.indices);
        return false;
    }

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
                mb_add_quad(&mb, p00, p10, p11, p01, n, x, y, x1, y1, r, g, b, mat);
            }
        }

        /* Sheer Dark Metallic Hull Walls + 5 Protruding Horizontal Glowing Tron Bands */
        mb_add_hull_wall_and_bands(&mb, level, i, s, s->x1, s->y0, s->x1, s->y1,  1.0f,  0.0f, r, g, b);
        mb_add_hull_wall_and_bands(&mb, level, i, s, s->x0, s->y1, s->x1, s->y1,  0.0f,  1.0f, r, g, b);
        mb_add_hull_wall_and_bands(&mb, level, i, s, s->x0, s->y0, s->x0, s->y1, -1.0f,  0.0f, r, g, b);
        mb_add_hull_wall_and_bands(&mb, level, i, s, s->x0, s->y0, s->x1, s->y0,  0.0f, -1.0f, r, g, b);

        /* Bright Neon Perimeter Rails on Open Edges */
        mb_add_tron_edge_rail(&mb, level, i, s, s->x0, s->y0, s->x1, s->y0,  0.0f, -1.0f, r, g, b);
        mb_add_tron_edge_rail(&mb, level, i, s, s->x0, s->y1, s->x1, s->y1,  0.0f,  1.0f, r, g, b);
        mb_add_tron_edge_rail(&mb, level, i, s, s->x0, s->y0, s->x0, s->y1, -1.0f,  0.0f, r, g, b);
        mb_add_tron_edge_rail(&mb, level, i, s, s->x1, s->y0, s->x1, s->y1,  1.0f,  0.0f, r, g, b);

        /* WipEout V-Shaped Amber Speed-Pad Chevrons on Ramps */
        mb_add_wipeout_chevrons(&mb, level, i);

        /* Tapered Floating WipEout Underside Hull + Thruster Core */
        mb_add_tapered_hull(&mb, s, r, g, b);
    }

    for (i = 0; i < level->bumper_count; ++i) {
        mb_add_bumper_mesh(&mb, level, &level->bumpers[i]);
    }
    mb_add_tron_trail_ribbon(&mb, level);

    /* Record shadow caster index count before appending the enclosing Space Skybox */
    st->shadow_index_count = mb.icount;
    mb_add_space_skybox(&mb);

    st->vb_course = upload_gpu_buffer(st->device, SDL_GPU_BUFFERUSAGE_VERTEX,
                                      mb.verts, mb.vcount * (uint32_t)sizeof(CourseVertex));
    st->ib_course = upload_gpu_buffer(st->device, SDL_GPU_BUFFERUSAGE_INDEX,
                                      mb.indices, mb.icount * (uint32_t)sizeof(uint32_t));
    st->course_index_count = mb.icount;
    st->cached_level = level;

    free(mb.verts);
    free(mb.indices);
    return st->vb_course != NULL && st->ib_course != NULL;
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
    SDL_GPUShader *sh_course_v = NULL, *sh_course_f = NULL;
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
    sh_marble_v = load_spirv_shader(st->device, "marble.vert", SDL_GPU_SHADERSTAGE_VERTEX, 0, 1);
    sh_marble_f = load_spirv_shader(st->device, "marble.frag", SDL_GPU_SHADERSTAGE_FRAGMENT, 0, 1);

    if (!sh_shadow_v || !sh_shadow_f || !sh_course_v || !sh_course_f ||
        !sh_marble_v || !sh_marble_f) {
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

    ok = st->pipe_shadow && st->pipe_course && st->pipe_marble &&
         st->pipe_post && st->pipe_ui && st->sampler_linear && st->sampler_shadow;

cleanup:
    if (sh_shadow_v) SDL_ReleaseGPUShader(st->device, sh_shadow_v);
    if (sh_shadow_f) SDL_ReleaseGPUShader(st->device, sh_shadow_f);
    if (sh_course_v) SDL_ReleaseGPUShader(st->device, sh_course_v);
    if (sh_course_f) SDL_ReleaseGPUShader(st->device, sh_course_f);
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
    case ':': out[0]=S(1,1); out[1]=S(7,7); return 2;
    case '!': out[0]=S(1,4); out[1]=S(7,7); return 2;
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

static uint32_t build_hud_vertices(HdGpuState *st, const RenderView *view,
                                   int width, int height)
{
    UiBatch b;
    char buf[128];
    float s = clamp_f((float)height / 1080.0f, 0.65f, 2.5f);
    float margin = 24.0f * s;
    float panel_h = 72.0f * s;
    float left_w = 368.0f * s;
    float center_w = 276.0f * s;
    float right_w = 356.0f * s;
    float center_x = (float)width * 0.5f - center_w * 0.5f;
    float right_x = (float)width - margin - right_w;
    float speed = hypotf(view->marble_velocity.x, view->marble_velocity.y);
    float progress = 0.0f;
    float time_ratio = clamp_f(view->time_remaining / fmaxf(1.0f, view->level->time_limit), 0.0f, 1.0f);

    b.verts = SDL_MapGPUTransferBuffer(st->device, st->tb_ui, true);
    b.count = 0;
    if (b.verts == NULL) return 0;

    if (view->level->surface_count > 1) {
        progress = clamp_f((float)view->current_surface /
                               (float)(view->level->surface_count - 1),
                           0.0f, 1.0f);
    }

    /* Left Glassmorphic Capsule: Course Name & Progress Pill */
    ui_glass_panel(&b, margin, margin, left_w, panel_h, 16.0f * s, 0.88f, 0.70f, 0.34f, 0.95f);
    ui_text(&b, margin + 22.0f * s, margin + 15.0f * s, 2.4f * s, view->level->name,
            0.98f, 0.95f, 0.88f, 1.0f);
    snprintf(buf, sizeof(buf), "STAGE %3d%%", (int)(progress * 100.0f + 0.5f));
    ui_text(&b, margin + 22.0f * s, margin + 44.0f * s, 1.65f * s, buf,
            0.78f, 0.82f, 0.88f, 0.92f);
    ui_pill_bar(&b, margin + 156.0f * s, margin + 46.0f * s, 188.0f * s, 9.0f * s,
                0.14f, 0.17f, 0.22f, 0.92f);
    ui_pill_bar(&b, margin + 156.0f * s, margin + 46.0f * s, fmaxf(10.0f * s, 188.0f * s * progress), 9.0f * s,
                0.95f, 0.72f, 0.26f, 1.0f);

    /* Center Glassmorphic Capsule: Circular Chronometer Gauge + Digital Readout */
    ui_glass_panel(&b, center_x, margin, center_w, panel_h, 18.0f * s,
                   time_ratio < 0.22f ? 0.96f : 0.90f,
                   time_ratio < 0.22f ? 0.32f : 0.72f,
                   time_ratio < 0.22f ? 0.32f : 0.30f, 0.96f);
    ui_arc_gauge(&b, center_x + 38.0f * s, margin + 36.0f * s, 20.0f * s, 3.6f * s, time_ratio,
                 time_ratio < 0.22f ? 0.98f : 0.95f,
                 time_ratio < 0.22f ? 0.32f : 0.76f,
                 0.28f, 1.0f);
    ui_text(&b, center_x + 72.0f * s, margin + 14.0f * s, 1.55f * s, "CHRONO",
            0.76f, 0.80f, 0.86f, 0.88f);
    snprintf(buf, sizeof(buf), "%05.1f", view->time_remaining);
    ui_text(&b, center_x + 72.0f * s, margin + 33.0f * s, 3.4f * s, buf,
            0.99f, time_ratio < 0.22f ? 0.42f : 0.90f, time_ratio < 0.22f ? 0.42f : 0.52f, 1.0f);

    /* Right Glassmorphic Capsule: Tachometer Arc, Velocity & Falls (debug FPS off by default) */
    ui_glass_panel(&b, right_x, margin, right_w, panel_h, 16.0f * s, 0.32f, 0.78f, 0.96f, 0.95f);
    ui_arc_gauge(&b, right_x + 36.0f * s, margin + 36.0f * s, 20.0f * s, 3.6f * s,
                 clamp_f(speed / 12.0f, 0.04f, 1.0f), 0.28f, 0.86f, 1.0f, 1.0f);
    snprintf(buf, sizeof(buf), "SPEED %4.1f", speed);
    ui_text(&b, right_x + 68.0f * s, margin + 15.0f * s, 2.1f * s, buf,
            0.94f, 0.97f, 1.0f, 1.0f);
    if (SDL_getenv("MARBLE_HUD_DEBUG") != NULL) {
        snprintf(buf, sizeof(buf), "FALLS %u  %.2f MS", view->falls, st->smooth_frame_ms);
    } else {
        snprintf(buf, sizeof(buf), "FALLS %u", view->falls);
    }
    ui_text(&b, right_x + 68.0f * s, margin + 44.0f * s, 1.75f * s, buf,
            0.68f, 0.86f, 0.96f, 0.92f);

    if (view->mode == GAME_TITLE) {
        float mw = 640.0f * s, mh = 142.0f * s;
        float mx = (float)width * 0.5f - mw * 0.5f;
        float my = (float)height * 0.72f;
        ui_glass_panel(&b, mx, my, mw, mh, 22.0f * s, 0.92f, 0.74f, 0.34f, 0.96f);
        ui_text(&b, mx + 56.0f * s, my + 22.0f * s, 3.1f * s, "MARBLE MADNESS : NATIVE HD",
                0.98f, 0.94f, 0.86f, 1.0f);
        ui_text(&b, mx + 86.0f * s, my + 64.0f * s, 2.2f * s, "PRESS START OR ENTER TO ROLL",
                0.96f, 0.78f, 0.34f, 1.0f);
        ui_text(&b, mx + 64.0f * s, my + 102.0f * s, 1.6f * s, "DPAD/1-6 SELECT COURSE   STICK/MOUSE/WASD STEER",
                0.76f, 0.84f, 0.92f, 0.92f);
    } else if (view->mode == GAME_PLAYING && view->countdown_time > 0.0f) {
        float mw = 320.0f * s, mh = 68.0f * s;
        float mx = (float)width * 0.5f - mw * 0.5f;
        float my = margin + panel_h + 18.0f * s;
        int sec = (int)ceilf(view->countdown_time);
        ui_glass_panel(&b, mx, my, mw, mh, 18.0f * s, 0.94f, 0.74f, 0.32f, 0.96f);
        snprintf(buf, sizeof(buf), "GET READY   %d", sec);
        ui_text(&b, mx + 42.0f * s, my + 22.0f * s, 2.8f * s, buf,
                0.99f, 0.90f, 0.46f, 1.0f);
    } else if (view->mode == GAME_PLAYING && view->race_start_cue_time > 0.0f) {
        float mw = 240.0f * s, mh = 64.0f * s;
        float mx = (float)width * 0.5f - mw * 0.5f;
        float my = margin + panel_h + 18.0f * s;
        ui_glass_panel(&b, mx, my, mw, mh, 18.0f * s, 0.36f, 0.94f, 0.66f, 0.96f);
        ui_text(&b, mx + 66.0f * s, my + 20.0f * s, 2.8f * s, "ROLL!",
                0.76f, 1.0f, 0.86f, 1.0f);
    } else if (view->mode == GAME_FINISHED || view->mode == GAME_TIME_UP) {
        float mw = 580.0f * s, mh = 120.0f * s;
        float mx = (float)width * 0.5f - mw * 0.5f;
        float my = (float)height * 0.76f;
        ui_glass_panel(&b, mx, my, mw, mh, 20.0f * s, 0.92f, 0.74f, 0.34f, 0.96f);
        if (view->mode == GAME_FINISHED) {
            snprintf(buf, sizeof(buf), "COURSE COMPLETE   %05.2f SEC", view->finish_time);
        } else {
            snprintf(buf, sizeof(buf), "TIME EXPIRED   TRY AGAIN");
        }
        ui_text(&b, mx + 48.0f * s, my + 26.0f * s, 2.7f * s, buf, 0.98f, 0.90f, 0.54f, 1.0f);
        ui_text(&b, mx + 82.0f * s, my + 76.0f * s, 1.8f * s, "PRESS START OR ENTER TO RACE AGAIN",
                0.86f, 0.92f, 0.96f, 0.94f);
    }

    SDL_UnmapGPUTransferBuffer(st->device, st->tb_ui);
    return b.count;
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
    Vec3 target, eye, light_dir;
    float view_mat[16], proj_mat[16], view_proj[16];
    float light_view[16], light_proj[16], light_vp[16];
    uint32_t ui_vert_count;
    SDL_GPUCommandBuffer *cmd;
    size_t i;

    if (!rebuild_course_mesh(st, view->level)) {
        if (window_cmd != NULL) SDL_SubmitGPUCommandBuffer(window_cmd);
        return false;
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
    } else if (st->smooth_frame_ms <= 0.0f) {
        st->smooth_frame_ms = 1.0f;
    }

    if (look_target_mode) {
        float mz = 10.0f;
        native_level_height(view->level, 19.0f, 5.4f, &mz, NULL);
        marble_radius = 0.72f;
        marble_pos = (Vec3){19.0f, 5.4f, mz + marble_radius};
        marble_quat = (Quaternion){0.0f, 0.0f, 0.0f, 1.0f};
        ground_z = 10.0f;
    } else if (!native_level_height(view->level, view->camera_x, view->camera_y, &ground_z, NULL)) {
        ground_z = marble_pos.z - marble_radius;
    }

    /* Update kinetic marble trail & impact shockwave rings */
    if (view->elapsed < 0.05f || view->respawn_cue_time > 0.40f) {
        for (i = 0; i < 4; ++i) {
            st->trail_pos[i] = marble_pos;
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

    for (i = 0; i < view->event_count; ++i) {
        if (view->events[i].type == GAME_EVENT_IMPACT ||
            view->events[i].type == GAME_EVENT_BUMPER_HIT) {
            st->cam_shake = fminf(0.18f, st->cam_shake + view->events[i].strength * 0.008f);
            if (view->events[i].strength > 3.5f) {
                unsigned slot = st->next_shock_slot++ & 3u;
                st->shock_pos[slot] = view->events[i].position;
                st->shock_radius[slot] = 0.25f;
            }
        }
    }
    st->cam_shake *= 0.86f;

    if (look_target_mode) {
        target = (Vec3){19.5f, 6.5f, 10.0f};
        eye = (Vec3){
            target.x + 31.0f,
            target.y + 31.0f,
            target.z + 36.5f,
        };
    } else {
        float look_x = view->camera_x + clamp_f(view->marble_velocity.x * 0.08f, -1.2f, 1.2f);
        float look_y = view->camera_y + clamp_f(view->marble_velocity.y * 0.08f, -1.2f, 1.2f);
        float look_z = ground_z;
        float pullback = 1.0f + clamp_f(speed * 0.008f, 0.0f, 0.06f);
        if (!st->cam_initialized || view->elapsed < 0.05f) {
            st->cam_smooth_x = look_x;
            st->cam_smooth_y = look_y;
            st->cam_smooth_z = look_z;
            st->cam_initialized = true;
        } else {
            st->cam_smooth_x += (look_x - st->cam_smooth_x) * 0.15f;
            st->cam_smooth_y += (look_y - st->cam_smooth_y) * 0.15f;
            st->cam_smooth_z += (look_z - st->cam_smooth_z) * 0.12f;
        }
        target = (Vec3){
            st->cam_smooth_x + sinf(view->elapsed * 38.0f) * st->cam_shake,
            st->cam_smooth_y + cosf(view->elapsed * 43.0f) * st->cam_shake,
            st->cam_smooth_z,
        };
        /* Exact space.py isometric camera framing: eye = target + (31.0, 31.0, 36.5), 18 deg FOV */
        eye = (Vec3){
            target.x + 31.0f * pullback,
            target.y + 31.0f * pullback,
            target.z + 36.5f * pullback,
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

    ui_vert_count = look_target_mode ? 0u : build_hud_vertices(st, view, width, height);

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
        bool has_steelie = view->steelie_active;
        Vec3 steelie_pos = lerp_vec3(view->previous_steelie_position,
                                     view->steelie_position,
                                     view->interpolation_alpha);
        float steelie_rad = view->steelie_radius;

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
        SDL_BindGPUGraphicsPipeline(pass, st->pipe_course);
        memcpy(cv_ubo.view_proj, view_proj, sizeof(view_proj));
        memcpy(cv_ubo.light_vp, light_vp, sizeof(light_vp));
        SDL_PushGPUVertexUniformData(cmd, 0, &cv_ubo, sizeof(cv_ubo));

        memset(&sf_ubo, 0, sizeof(sf_ubo));
        sf_ubo.camera_pos_time[0] = eye.x;
        sf_ubo.camera_pos_time[1] = eye.y;
        sf_ubo.camera_pos_time[2] = eye.z;
        sf_ubo.camera_pos_time[3] = view->elapsed;
        sf_ubo.marble_pos_radius[0] = marble_pos.x;
        sf_ubo.marble_pos_radius[1] = marble_pos.y;
        sf_ubo.marble_pos_radius[2] = marble_pos.z;
        sf_ubo.marble_pos_radius[3] = marble_radius;
        sf_ubo.light_dir_speed[0] = light_dir.x;
        sf_ubo.light_dir_speed[1] = light_dir.y;
        sf_ubo.light_dir_speed[2] = light_dir.z;
        sf_ubo.light_dir_speed[3] = speed;
        if (has_steelie) {
            sf_ubo.goal_pos_radius[0] = steelie_pos.x;
            sf_ubo.goal_pos_radius[1] = steelie_pos.y;
            sf_ubo.goal_pos_radius[2] = steelie_pos.z;
            sf_ubo.goal_pos_radius[3] = steelie_rad;
        } else {
            sf_ubo.goal_pos_radius[0] = view->level->goal.x;
            sf_ubo.goal_pos_radius[1] = view->level->goal.y;
            sf_ubo.goal_pos_radius[2] = view->level->goal.z;
            sf_ubo.goal_pos_radius[3] = 0.0f;
        }

        for (i = 0; i < 4 && i < view->level->bumper_count; ++i) {
            const Bumper *bm = &view->level->bumpers[i];
            float bz = 0.0f;
            native_level_height(view->level, bm->x, bm->y, &bz, NULL);
            sf_ubo.bumper_pos_rad[i][0] = bm->x;
            sf_ubo.bumper_pos_rad[i][1] = bm->y;
            sf_ubo.bumper_pos_rad[i][2] = bz;
            sf_ubo.bumper_pos_rad[i][3] = bm->radius;
            sf_ubo.bumper_col_int[i][0] = powf((float)bm->color.r / 255.0f, 2.2f);
            sf_ubo.bumper_col_int[i][1] = powf((float)bm->color.g / 255.0f, 2.2f);
            sf_ubo.bumper_col_int[i][2] = powf((float)bm->color.b / 255.0f, 2.2f);
            sf_ubo.bumper_col_int[i][3] = 1.0f;
        }
        for (i = 0; i < 4; ++i) {
            sf_ubo.trail_pos_age[i][0] = st->trail_pos[i].x;
            sf_ubo.trail_pos_age[i][1] = st->trail_pos[i].y;
            sf_ubo.trail_pos_age[i][2] = st->trail_pos[i].z;
            sf_ubo.trail_pos_age[i][3] = st->trail_strength[i];
            sf_ubo.shockwave_pos_rad[i][0] = st->shock_pos[i].x;
            sf_ubo.shockwave_pos_rad[i][1] = st->shock_pos[i].y;
            sf_ubo.shockwave_pos_rad[i][2] = st->shock_pos[i].z;
            sf_ubo.shockwave_pos_rad[i][3] = st->shock_radius[i];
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

        if (!look_target_mode && view->shatter_time > 0.0f) {
            /* Shatter Effect (18:44 backlog item 4): 10 flying faceted refractive glass shards */
            float t_sh = clamp_f(0.65f - view->shatter_time, 0.0f, 0.65f);
            float u_sh = t_sh / 0.65f;
            int sh_i;
            for (sh_i = 0; sh_i < 10; ++sh_i) {
                float ang = (float)sh_i * (TAU_F / 10.0f) + 0.37f * (float)(sh_i & 1);
                float elev = 0.35f + 0.28f * (float)(sh_i % 3);
                float v_out = (2.8f + 0.45f * (float)(sh_i % 4)) * cosf(elev);
                float v_up  = (3.4f + 0.55f * (float)(sh_i % 3)) * sinf(elev);
                float sx = view->shatter_position.x + cosf(ang) * v_out * t_sh;
                float sy = view->shatter_position.y + sinf(ang) * v_out * t_sh;
                float sz = view->shatter_position.z + v_up * t_sh - 7.8f * t_sh * t_sh;
                float floor_h = view->shatter_position.z - marble_radius;
                float s_rad = marble_radius * (0.36f - 0.14f * u_sh);
                float tumble = t_sh * (8.5f + 1.7f * (float)sh_i) + (float)sh_i * 1.1f;
                float ct = cosf(tumble * 0.5f), st_a = sinf(tumble * 0.5f);
                Vec3 ax = {cosf(ang + 1.2f), sinf(ang + 1.2f), 0.5f};
                float alen = sqrtf(ax.x * ax.x + ax.y * ax.y + ax.z * ax.z);
                ax.x /= alen; ax.y /= alen; ax.z /= alen;

                if (native_level_height(view->level, sx, sy, &floor_h, NULL)) {
                    if (sz < floor_h + s_rad * 0.5f) {
                        sz = floor_h + s_rad * 0.5f + fabsf(sz - (floor_h + s_rad * 0.5f)) * 0.35f;
                    }
                }

                mv_ubo.marble_pos_radius[0] = sx;
                mv_ubo.marble_pos_radius[1] = sy;
                mv_ubo.marble_pos_radius[2] = sz;
                mv_ubo.marble_pos_radius[3] = s_rad;
                SDL_PushGPUVertexUniformData(cmd, 0, &mv_ubo, sizeof(mv_ubo));

                mf_ubo.marble_pos_radius[0] = sx;
                mf_ubo.marble_pos_radius[1] = sy;
                mf_ubo.marble_pos_radius[2] = sz;
                mf_ubo.marble_pos_radius[3] = -(2.0f + s_rad); /* <= -1.5 selects glass shard */
                mf_ubo.marble_quat[0] = ax.x * st_a;
                mf_ubo.marble_quat[1] = ax.y * st_a;
                mf_ubo.marble_quat[2] = ax.z * st_a;
                mf_ubo.marble_quat[3] = ct;
                SDL_PushGPUFragmentUniformData(cmd, 0, &mf_ubo, sizeof(mf_ubo));
                SDL_DrawGPUIndexedPrimitives(pass, st->marble_box_index_count, 1, 0, 0, 0);
            }
        } else {
            /* Intact Hero Blue Glass Marble (with subtle dizzy wobble when dizzy_time > 0) */
            float wob_x = 0.0f, wob_y = 0.0f;
            if (!look_target_mode && view->dizzy_time > 0.0f) {
                float dz_amp = clamp_f(view->dizzy_time / 1.2f, 0.0f, 1.0f) * 0.065f;
                wob_x = cosf(view->elapsed * 22.0f) * dz_amp;
                wob_y = sinf(view->elapsed * 22.0f) * dz_amp;
            }
            mv_ubo.marble_pos_radius[0] = sf_ubo.marble_pos_radius[0] + wob_x;
            mv_ubo.marble_pos_radius[1] = sf_ubo.marble_pos_radius[1] + wob_y;
            mv_ubo.marble_pos_radius[2] = sf_ubo.marble_pos_radius[2];
            mv_ubo.marble_pos_radius[3] = sf_ubo.marble_pos_radius[3];
            SDL_PushGPUVertexUniformData(cmd, 0, &mv_ubo, sizeof(mv_ubo));

            memcpy(mf_ubo.marble_pos_radius, mv_ubo.marble_pos_radius, sizeof(mf_ubo.marble_pos_radius));
            mf_ubo.marble_quat[0] = marble_quat.x;
            mf_ubo.marble_quat[1] = marble_quat.y;
            mf_ubo.marble_quat[2] = marble_quat.z;
            mf_ubo.marble_quat[3] = marble_quat.w;
            SDL_PushGPUFragmentUniformData(cmd, 0, &mf_ubo, sizeof(mf_ubo));
            SDL_DrawGPUIndexedPrimitives(pass, st->marble_box_index_count, 1, 0, 0, 0);

            /* Dizzy Orbiting Tron-Bright 5-Pointed Neon Stars (18:44 backlog item 3) */
            if (!look_target_mode && view->dizzy_time > 0.0f) {
                static const float star_colors[5][3] = {
                    {1.00f, 0.82f, 0.12f}, /* Tron Gold */
                    {0.12f, 0.88f, 1.00f}, /* Electric Cyan */
                    {1.00f, 0.22f, 0.68f}, /* Neon Magenta */
                    {1.00f, 0.88f, 0.18f}, /* Warm Gold */
                    {0.25f, 1.00f, 0.58f}, /* Neon Mint */
                };
                float dz_fade = clamp_f(view->dizzy_time / 0.25f, 0.0f, 1.0f);
                float orbit_r = marble_radius * 1.12f;
                float star_r  = marble_radius * 0.28f * dz_fade;
                int st_i;
                for (st_i = 0; st_i < 5; ++st_i) {
                    float theta = view->elapsed * 6.8f + (float)st_i * (TAU_F / 5.0f);
                    float sx = marble_pos.x + wob_x + cosf(theta) * orbit_r;
                    float sy = marble_pos.y + wob_y + sinf(theta) * orbit_r;
                    float sz = marble_pos.z + marble_radius * 0.92f + sinf(theta * 2.0f + view->elapsed * 4.0f) * 0.11f;

                    mv_ubo.marble_pos_radius[0] = sx;
                    mv_ubo.marble_pos_radius[1] = sy;
                    mv_ubo.marble_pos_radius[2] = sz;
                    mv_ubo.marble_pos_radius[3] = star_r;
                    SDL_PushGPUVertexUniformData(cmd, 0, &mv_ubo, sizeof(mv_ubo));

                    mf_ubo.marble_pos_radius[0] = sx;
                    mf_ubo.marble_pos_radius[1] = sy;
                    mf_ubo.marble_pos_radius[2] = sz;
                    mf_ubo.marble_pos_radius[3] = -star_r; /* in (-0.45, 0) selects 5-pointed Tron star */
                    mf_ubo.marble_quat[0] = view->elapsed * 5.2f + (float)st_i * 0.8f;
                    mf_ubo.marble_quat[1] = star_colors[st_i][0];
                    mf_ubo.marble_quat[2] = star_colors[st_i][1];
                    mf_ubo.marble_quat[3] = star_colors[st_i][2];
                    SDL_PushGPUFragmentUniformData(cmd, 0, &mf_ubo, sizeof(mf_ubo));
                    SDL_DrawGPUIndexedPrimitives(pass, st->marble_box_index_count, 1, 0, 0, 0);
                }
            }
        }

        /* Draw Black Chrome Steelie where the simulation has it. */
        if (has_steelie) {
            mv_ubo.marble_pos_radius[0] = steelie_pos.x;
            mv_ubo.marble_pos_radius[1] = steelie_pos.y;
            mv_ubo.marble_pos_radius[2] = steelie_pos.z;
            mv_ubo.marble_pos_radius[3] = steelie_rad;
            SDL_PushGPUVertexUniformData(cmd, 0, &mv_ubo, sizeof(mv_ubo));

            mf_ubo.marble_pos_radius[0] = steelie_pos.x;
            mf_ubo.marble_pos_radius[1] = steelie_pos.y;
            mf_ubo.marble_pos_radius[2] = steelie_pos.z;
            mf_ubo.marble_pos_radius[3] = -steelie_rad; /* Negative radius selects Black Steelie in marble.frag */
            SDL_PushGPUFragmentUniformData(cmd, 0, &mf_ubo, sizeof(mf_ubo));
            SDL_DrawGPUIndexedPrimitives(pass, st->marble_box_index_count, 1, 0, 0, 0);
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
        pf_ubo.resolution_exposure_bloom[2] = 1.08f;
        pf_ubo.resolution_exposure_bloom[3] = (st->preset == HD_PRESET_LOW) ? 0.14f : 0.32f;
        pf_ubo.hdr_params[0] = hdr_mode;
        pf_ubo.hdr_params[1] = st->paper_white_nits;
        pf_ubo.hdr_params[2] = st->peak_nits;
        pf_ubo.hdr_params[3] = view->elapsed;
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

bool hd_gpu_save_preview_bmp(const RenderView *view, int width, int height,
                             HdPreset preset, const char *bmp_path)
{
    void *pixels;
    SDL_Surface *surf;
    bool ok;
    if (!ensure_gpu_device(preset, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM) ||
        !rebuild_present_pipelines(&g_gpu, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM) ||
        !ensure_render_targets(&g_gpu, width, height, true)) {
        return false;
    }
    if (!execute_gpu_frame(&g_gpu, view, NULL, g_gpu.tex_ldr, width, height, true, false)) {
        return false;
    }
    pixels = SDL_MapGPUTransferBuffer(g_gpu.device, g_gpu.readback_tb, false);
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
        if (g_gpu.pipe_marble)      SDL_ReleaseGPUGraphicsPipeline(g_gpu.device, g_gpu.pipe_marble);
        if (g_gpu.pipe_post)        SDL_ReleaseGPUGraphicsPipeline(g_gpu.device, g_gpu.pipe_post);
        if (g_gpu.pipe_ui)          SDL_ReleaseGPUGraphicsPipeline(g_gpu.device, g_gpu.pipe_ui);
        if (g_gpu.claimed_window)   SDL_ReleaseWindowFromGPUDevice(g_gpu.device, g_gpu.claimed_window);
        SDL_DestroyGPUDevice(g_gpu.device);
    }
    memset(&g_gpu, 0, sizeof(g_gpu));
}
