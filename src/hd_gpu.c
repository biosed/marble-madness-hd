#include "hd_gpu.h"
#include "shaders_embedded.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PI_F 3.14159265359f
#define TAU_F 6.28318530718f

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
    float r, g, b, a;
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
    float light_dir_pad[4];
    float goal_pos_radius[4];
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
    float light_dir_pad[4];
} MarbleFragUBO;

typedef struct PostFragUBO {
    float resolution_exposure_bloom[4];
    float hdr_params[4];
} PostFragUBO;

typedef struct UiVertUBO {
    float screen_size[4];
} UiVertUBO;

enum {
    MAX_COURSE_VERTS = 131072,
    MAX_COURSE_INDICES = 262144,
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
    uint32_t course_index_count;

    SDL_GPUBuffer *vb_marble_box;
    SDL_GPUBuffer *ib_marble_box;
    uint32_t marble_box_index_count;

    SDL_GPUBuffer *vb_marble_shadow;
    SDL_GPUBuffer *ib_marble_shadow;
    uint32_t marble_shadow_index_count;

    SDL_GPUBuffer *vb_ui;
    SDL_GPUTransferBuffer *tb_ui;

    float cam_smooth_x;
    float cam_smooth_y;
    float cam_smooth_z;
    float cam_shake;
    bool cam_initialized;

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

/* Vulkan/SDL_GPU [0, 1] depth perspective matrix */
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

/* Vulkan/SDL_GPU [0, 1] depth orthographic matrix */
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

/* Convert design sRGB color into tactile mineral linear sRGB palette */
static void mineral_palette_linear(Rgb design, SurfaceMaterial mat,
                                   float *out_r, float *out_g, float *out_b)
{
    float sr = (float)design.r / 255.0f;
    float sg = (float)design.g / 255.0f;
    float sb = (float)design.b / 255.0f;
    float lum = 0.299f * sr + 0.587f * sg + 0.114f * sb;

    if (mat == SURFACE_STONE) {
        /* Desaturate neon hues toward warm honed limestone/travertine & slate ceramic */
        float warm_r = 0.82f, warm_g = 0.77f, warm_b = 0.69f;
        sr = sr * 0.42f + lum * 0.26f + warm_r * 0.32f;
        sg = sg * 0.42f + lum * 0.26f + warm_g * 0.32f;
        sb = sb * 0.42f + lum * 0.26f + warm_b * 0.32f;
    } else if (mat == SURFACE_RUBBER) {
        /* Deep charcoal-emerald vulcanized elastomer */
        sr = 0.22f;
        sg = 0.42f;
        sb = 0.36f;
    } else if (mat == SURFACE_ICE) {
        sr = 0.72f;
        sg = 0.88f;
        sb = 0.96f;
    } else if (mat == SURFACE_GOAL) {
        sr = 0.90f;
        sg = 0.88f;
        sb = 0.82f;
    }
    *out_r = powf(clamp_f(sr, 0.02f, 1.0f), 2.2f);
    *out_g = powf(clamp_f(sg, 0.02f, 1.0f), 2.2f);
    *out_b = powf(clamp_f(sb, 0.02f, 1.0f), 2.2f);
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

static void mb_add_curb_rail(MeshBuilder *mb, const NativeLevel *level,
                             size_t self_index, const CourseSurface *s,
                             float ax, float ay, float bx, float by,
                             float out_nx, float out_ny)
{
    const float w = 0.14f;
    float span = hypotf(bx - ax, by - ay);
    int steps = (int)ceilf(fmaxf(1.0f, span));
    int i;
    float r = 0.68f, g = 0.54f, b = 0.26f;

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
        bool is_portal = false;
        float h;

        if (native_level_height(level, mx + out_nx * 0.30f, my + out_ny * 0.30f,
                                &adj_z, &adj_idx) &&
            adj_idx != (unsigned)self_index &&
            fabsf(adj_z - zm) < 0.75f) {
            is_portal = true;
        }
        /* Flush inlaid brass threshold across portals; raised curb on drop-off ledges */
        h = is_portal ? 0.008f : 0.13f;

        {
            Vec3 a_in_bot  = {x0 - out_nx * w, y0 - out_ny * w, za};
            Vec3 b_in_bot  = {x1 - out_nx * w, y1 - out_ny * w, zb};
            Vec3 a_in_top  = {x0 - out_nx * w * 0.82f, y0 - out_ny * w * 0.82f, za + h};
            Vec3 b_in_top  = {x1 - out_nx * w * 0.82f, y1 - out_ny * w * 0.82f, zb + h};
            Vec3 a_out_top = {x0 + out_nx * 0.02f, y0 + out_ny * 0.02f, za + h};
            Vec3 b_out_top = {x1 + out_nx * 0.02f, y1 + out_ny * 0.02f, zb + h};
            Vec3 a_out_bot = {x0 + out_nx * 0.02f, y0 + out_ny * 0.02f, za};
            Vec3 b_out_bot = {x1 + out_nx * 0.02f, y1 + out_ny * 0.02f, zb};

            mb_add_quad(mb, a_in_top, b_in_top, b_out_top, a_out_top,
                        (Vec3){0.0f, 0.0f, 1.0f}, (float)i, 0.0f, (float)(i + 1), 1.0f,
                        r, g, b, 4.0f);
            if (!is_portal) {
                mb_add_quad(mb, a_in_bot, b_in_bot, b_in_top, a_in_top,
                            (Vec3){-out_nx, -out_ny, 0.25f}, (float)i, 0.0f, (float)(i + 1), 1.0f,
                            r * 0.85f, g * 0.85f, b * 0.85f, 4.0f);
                mb_add_quad(mb, a_out_top, b_out_top, b_out_bot, a_out_bot,
                            (Vec3){out_nx, out_ny, 0.1f}, (float)i, 0.0f, (float)(i + 1), 1.0f,
                            r * 0.75f, g * 0.75f, b * 0.75f, 4.0f);
            }
        }
    }
}

static void mb_add_retaining_wall_and_pillars(MeshBuilder *mb,
                                              const NativeLevel *level,
                                              size_t self_index,
                                              const CourseSurface *s,
                                              float ax, float ay, float bx, float by,
                                              float out_nx, float out_ny,
                                              float floor_z)
{
    float span = hypotf(bx - ax, by - ay);
    int steps = (int)ceilf(fmaxf(1.0f, span));
    int i;
    const float wall_h = 2.6f;
    Vec3 n = {out_nx, out_ny, 0.0f};
    /* Carved architectural basalt-limestone superstructure */
    const float wr = 0.25f, wg = 0.23f, wb = 0.21f;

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

        if (native_level_height(level, mx + out_nx * 0.30f, my + out_ny * 0.30f,
                                &adj_z, &adj_idx) &&
            adj_idx != (unsigned)self_index) {
            if (adj_z >= zm - 0.15f) {
                continue;
            }
            if (zm - adj_z < drop) {
                drop = zm - adj_z;
            }
        }

        {
            Vec3 p0 = {x0, y0, z0};
            Vec3 p1 = {x1, y1, z1};
            Vec3 p2 = {x1, y1, z1 - drop};
            Vec3 p3 = {x0, y0, z0 - drop};
            mb_add_quad(mb, p0, p1, p2, p3, n, (float)i, 0.0f, (float)(i + 1), drop,
                        wr, wg, wb, 6.0f);
        }
    }

    /* Architectural support pillars at platform corners descending to hall floor */
    {
        float za = surface_z(s, ax, ay) - wall_h * 0.90f;
        if (za > floor_z + 0.5f) {
            float pw = 0.38f;
            float cx = ax - out_nx * 0.52f;
            float cy = ay - out_ny * 0.52f;
            Vec3 t0 = {cx - pw, cy - pw, za};
            Vec3 t1 = {cx + pw, cy - pw, za};
            Vec3 t2 = {cx + pw, cy + pw, za};
            Vec3 t3 = {cx - pw, cy + pw, za};
            Vec3 b0 = {cx - pw, cy - pw, floor_z};
            Vec3 b1 = {cx + pw, cy - pw, floor_z};
            Vec3 b2 = {cx + pw, cy + pw, floor_z};
            Vec3 b3 = {cx - pw, cy + pw, floor_z};
            float ph = za - floor_z;
            mb_add_quad(mb, t1, t2, b2, b1, (Vec3){1.0f, 0.0f, 0.0f}, 0.0f, 0.0f, 1.0f, ph,
                        0.22f, 0.20f, 0.18f, 6.0f);
            mb_add_quad(mb, t3, t2, b2, b3, (Vec3){0.0f, 1.0f, 0.0f}, 0.0f, 0.0f, 1.0f, ph,
                        0.22f, 0.20f, 0.18f, 6.0f);
            mb_add_quad(mb, t0, t1, b1, b0, (Vec3){0.0f, -1.0f, 0.0f}, 0.0f, 0.0f, 1.0f, ph,
                        0.18f, 0.17f, 0.16f, 6.0f);
            mb_add_quad(mb, t0, t3, b3, b0, (Vec3){-1.0f, 0.0f, 0.0f}, 0.0f, 0.0f, 1.0f, ph,
                        0.18f, 0.17f, 0.16f, 6.0f);
        }
    }
}

static void mb_add_bumper_mesh(MeshBuilder *mb, const NativeLevel *level,
                               const Bumper *bumper)
{
    enum { SLICES = 24, RINGS = 7 };
    float ground = 0.0f;
    float r, g, b;
    int ring, s;
    float rad = bumper->radius;
    float h_scale = 0.78f;

    if (!native_level_height(level, bumper->x, bumper->y, &ground, NULL)) {
        return;
    }
    r = powf((float)bumper->color.r / 255.0f, 2.2f);
    g = powf((float)bumper->color.g / 255.0f, 2.2f);
    b = powf((float)bumper->color.b / 255.0f, 2.2f);

    for (ring = 0; ring < RINGS; ++ring) {
        float v0 = (float)ring / (float)RINGS;
        float v1 = (float)(ring + 1) / (float)RINGS;
        float phi0 = v0 * (PI_F * 0.5f);
        float phi1 = v1 * (PI_F * 0.5f);
        float r0 = cosf(phi0) * rad;
        float z0 = sinf(phi0) * rad * h_scale + ground;
        float r1 = cosf(phi1) * rad;
        float z1 = sinf(phi1) * rad * h_scale + ground;

        for (s = 0; s < SLICES; ++s) {
            float u0 = (float)s / (float)SLICES;
            float u1 = (float)(s + 1) / (float)SLICES;
            float a0 = u0 * TAU_F;
            float a1 = u1 * TAU_F;
            Vec3 p00 = {bumper->x + cosf(a0) * r0, bumper->y + sinf(a0) * r0, z0};
            Vec3 p10 = {bumper->x + cosf(a1) * r0, bumper->y + sinf(a1) * r0, z0};
            Vec3 p11 = {bumper->x + cosf(a1) * r1, bumper->y + sinf(a1) * r1, z1};
            Vec3 p01 = {bumper->x + cosf(a0) * r1, bumper->y + sinf(a0) * r1, z1};
            Vec3 n = {
                cosf(0.5f * (a0 + a1)) * cosf(0.5f * (phi0 + phi1)),
                sinf(0.5f * (a0 + a1)) * cosf(0.5f * (phi0 + phi1)),
                sinf(0.5f * (phi0 + phi1)),
            };
            mb_add_quad(mb, p00, p10, p11, p01, n, u0, v0, u1, v1, r, g, b, 5.0f);
        }
    }
}

static void mb_add_goal_ring(MeshBuilder *mb, const NativeLevel *level)
{
    enum { SEGMENTS = 32 };
    float ground = level->goal.z;
    float r_outer = level->goal_radius * 0.95f;
    float r_inner = level->goal_radius * 0.76f;
    float h = 0.06f;
    int i;
    native_level_height(level, level->goal.x, level->goal.y, &ground, NULL);
    for (i = 0; i < SEGMENTS; ++i) {
        float a0 = (float)i * TAU_F / (float)SEGMENTS;
        float a1 = (float)(i + 1) * TAU_F / (float)SEGMENTS;
        Vec3 p0 = {level->goal.x + cosf(a0) * r_inner, level->goal.y + sinf(a0) * r_inner, ground + h};
        Vec3 p1 = {level->goal.x + cosf(a1) * r_inner, level->goal.y + sinf(a1) * r_inner, ground + h};
        Vec3 p2 = {level->goal.x + cosf(a1) * r_outer, level->goal.y + sinf(a1) * r_outer, ground + h};
        Vec3 p3 = {level->goal.x + cosf(a0) * r_outer, level->goal.y + sinf(a0) * r_outer, ground + h};
        mb_add_quad(mb, p0, p1, p2, p3, (Vec3){0.0f, 0.0f, 1.0f},
                    (float)i / (float)SEGMENTS, 0.0f, (float)(i + 1) / (float)SEGMENTS, 1.0f,
                    0.88f, 0.70f, 0.28f, 4.0f);
    }
}

static bool rebuild_course_mesh(HdGpuState *st, const NativeLevel *level)
{
    MeshBuilder mb;
    size_t i;
    float min_x = 1000.0f, max_x = -1000.0f;
    float min_y = 1000.0f, max_y = -1000.0f;
    float min_z = 1000.0f;
    float floor_z;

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

    for (i = 0; i < level->surface_count; ++i) {
        const CourseSurface *s = &level->surfaces[i];
        float z_low = fminf(surface_z(s, s->x0, s->y0), surface_z(s, s->x1, s->y1));
        if (s->x0 < min_x) min_x = s->x0;
        if (s->x1 > max_x) max_x = s->x1;
        if (s->y0 < min_y) min_y = s->y0;
        if (s->y1 > max_y) max_y = s->y1;
        if (z_low < min_z) min_z = z_low;
    }
    floor_z = min_z - 14.0f;

    /* 1. Subterranean architectural hall floor beneath the course */
    {
        float pad = 160.0f;
        float x0 = min_x - pad, x1 = max_x + pad;
        float y0 = min_y - pad, y1 = max_y + pad;
        mb_add_quad(&mb,
                    (Vec3){x0, y0, floor_z}, (Vec3){x1, y0, floor_z},
                    (Vec3){x1, y1, floor_z}, (Vec3){x0, y1, floor_z},
                    (Vec3){0.0f, 0.0f, 1.0f}, x0, y0, x1, y1,
                    0.02f, 0.025f, 0.035f, 7.0f);
    }

    /* 2. Subdivided 1.0 x 1.0 world-unit architectural tiles, curb rails, and pillars */
    for (i = 0; i < level->surface_count; ++i) {
        const CourseSurface *s = &level->surfaces[i];
        Vec3 n = surface_norm(s);
        float r, g, b;
        float mat = (float)s->material;
        float x, y;
        bool sloped = fabsf(s->slope_x) > 0.02f || fabsf(s->slope_y) > 0.02f;

        mineral_palette_linear(s->color, s->material, &r, &g, &b);

        for (y = s->y0; y < s->y1 - 0.001f; y += 1.0f) {
            float y1 = fminf(s->y1, y + 1.0f);
            for (x = s->x0; x < s->x1 - 0.001f; x += 1.0f) {
                float x1 = fminf(s->x1, x + 1.0f);
                Vec3 p00 = {x,  y,  surface_z(s, x,  y)};
                Vec3 p10 = {x1, y,  surface_z(s, x1, y)};
                Vec3 p11 = {x1, y1, surface_z(s, x1, y1)};
                Vec3 p01 = {x,  y1, surface_z(s, x,  y1)};
                mb_add_quad(&mb, p00, p10, p11, p01, n, x, y, x1, y1, r, g, b, mat);

                /* Inlaid brushed-brass chevron on sloped ramps */
                if (sloped && (((int)floorf(x) + (int)floorf(y)) & 1) == 0 &&
                    (x1 - x) > 0.8f && (y1 - y) > 0.8f) {
                    float cx = 0.5f * (x + x1);
                    float cy = 0.5f * (y + y1);
                    float dx = -s->slope_x;
                    float dy = -s->slope_y;
                    float dlen = hypotf(dx, dy);
                    if (dlen > 0.001f) {
                        float ux = dx / dlen * 0.22f;
                        float uy = dy / dlen * 0.22f;
                        float px = -uy * 0.85f;
                        float py = ux * 0.85f;
                        Vec3 tip = {cx + ux, cy + uy, surface_z(s, cx + ux, cy + uy) + 0.012f};
                        Vec3 back = {cx - ux * 0.35f, cy - uy * 0.35f, surface_z(s, cx - ux * 0.35f, cy - uy * 0.35f) + 0.012f};
                        Vec3 lw = {cx - ux * 0.45f + px, cy - uy * 0.45f + py, surface_z(s, cx - ux * 0.45f + px, cy - uy * 0.45f + py) + 0.012f};
                        Vec3 rw = {cx - ux * 0.45f - px, cy - uy * 0.45f - py, surface_z(s, cx - ux * 0.45f - px, cy - uy * 0.45f - py) + 0.012f};
                        mb_add_quad(&mb, lw, tip, rw, back, n, 0.0f, 0.0f, 1.0f, 1.0f,
                                    0.85f, 0.68f, 0.28f, 8.0f);
                    }
                }
            }
        }

        /* Retaining walls & support columns on all 4 sides */
        mb_add_retaining_wall_and_pillars(&mb, level, i, s, s->x1, s->y0, s->x1, s->y1,
                                          1.0f, 0.0f, floor_z);
        mb_add_retaining_wall_and_pillars(&mb, level, i, s, s->x0, s->y1, s->x1, s->y1,
                                          0.0f, 1.0f, floor_z);
        mb_add_retaining_wall_and_pillars(&mb, level, i, s, s->x0, s->y0, s->x0, s->y1,
                                          -1.0f, 0.0f, floor_z);
        mb_add_retaining_wall_and_pillars(&mb, level, i, s, s->x0, s->y0, s->x1, s->y0,
                                          0.0f, -1.0f, floor_z);

        /* Raised brushed-brass perimeter curb trim on exterior drop-offs & flush portal thresholds */
        mb_add_curb_rail(&mb, level, i, s, s->x0, s->y0, s->x1, s->y0, 0.0f, -1.0f);
        mb_add_curb_rail(&mb, level, i, s, s->x0, s->y1, s->x1, s->y1, 0.0f, 1.0f);
        mb_add_curb_rail(&mb, level, i, s, s->x0, s->y0, s->x0, s->y1, -1.0f, 0.0f);
        mb_add_curb_rail(&mb, level, i, s, s->x1, s->y0, s->x1, s->y1, 1.0f, 0.0f);
    }

    /* 3. Turned-metal & enamel bumpers + brushed-brass goal ring */
    for (i = 0; i < level->bumper_count; ++i) {
        mb_add_bumper_mesh(&mb, level, &level->bumpers[i]);
    }
    mb_add_goal_ring(&mb, level);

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
        2, 6, 7, 2, 7, 3,
        0, 3, 7, 0, 7, 4,
        1, 5, 6, 1, 6, 2,
    };
    enum { S_RINGS = 10, S_SLICES = 20 };
    CourseVertex sverts[(S_RINGS + 1) * (S_SLICES + 1)];
    uint16_t sindices[S_RINGS * S_SLICES * 6];
    uint32_t vc = 0, ic = 0;
    int r, s;

    st->vb_marble_box = upload_gpu_buffer(st->device, SDL_GPU_BUFFERUSAGE_VERTEX,
                                          box_verts, sizeof(box_verts));
    st->ib_marble_box = upload_gpu_buffer(st->device, SDL_GPU_BUFFERUSAGE_INDEX,
                                          box_indices, sizeof(box_indices));
    st->marble_box_index_count = 36;

    for (r = 0; r <= S_RINGS; ++r) {
        float phi = (float)r * PI_F / (float)S_RINGS;
        for (s = 0; s <= S_SLICES; ++s) {
            float theta = (float)s * TAU_F / (float)S_SLICES;
            float x = sinf(phi) * cosf(theta);
            float y = sinf(phi) * sinf(theta);
            float z = cosf(phi);
            sverts[vc++] = (CourseVertex){x, y, z, x, y, z, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f, 0.0f};
        }
    }
    for (r = 0; r < S_RINGS; ++r) {
        for (s = 0; s < S_SLICES; ++s) {
            uint16_t a = (uint16_t)(r * (S_SLICES + 1) + s);
            uint16_t b = (uint16_t)(a + S_SLICES + 1);
            sindices[ic++] = a;
            sindices[ic++] = b;
            sindices[ic++] = (uint16_t)(b + 1);
            sindices[ic++] = a;
            sindices[ic++] = (uint16_t)(b + 1);
            sindices[ic++] = (uint16_t)(a + 1);
        }
    }
    st->vb_marble_shadow = upload_gpu_buffer(st->device, SDL_GPU_BUFFERUSAGE_VERTEX,
                                             sverts, sizeof(sverts));
    st->ib_marble_shadow = upload_gpu_buffer(st->device, SDL_GPU_BUFFERUSAGE_INDEX,
                                             sindices, sizeof(sindices));
    st->marble_shadow_index_count = ic;
    return st->vb_marble_box != NULL && st->ib_marble_box != NULL &&
           st->vb_marble_shadow != NULL && st->ib_marble_shadow != NULL;
}

/* --- Pipeline & Target Creation --- */

static bool init_gpu_pipelines(HdGpuState *st)
{
    SDL_GPUShader *sh_shadow_v = NULL, *sh_shadow_f = NULL;
    SDL_GPUShader *sh_course_v = NULL, *sh_course_f = NULL;
    SDL_GPUShader *sh_marble_v = NULL, *sh_marble_f = NULL;
    SDL_GPUShader *sh_post_v = NULL, *sh_post_f = NULL;
    SDL_GPUShader *sh_ui_v = NULL, *sh_ui_f = NULL;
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

    SDL_GPUVertexBufferDescription ui_vbd = {
        0, sizeof(UiVertex), SDL_GPU_VERTEXINPUTRATE_VERTEX, 0
    };
    SDL_GPUVertexAttribute ui_attrs[2] = {
        {0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, 0},
        {1, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, 8},
    };

    sh_shadow_v = load_spirv_shader(st->device, "shadow.vert", SDL_GPU_SHADERSTAGE_VERTEX, 0, 1);
    sh_shadow_f = load_spirv_shader(st->device, "shadow.frag", SDL_GPU_SHADERSTAGE_FRAGMENT, 0, 0);
    sh_course_v = load_spirv_shader(st->device, "course.vert", SDL_GPU_SHADERSTAGE_VERTEX, 0, 1);
    sh_course_f = load_spirv_shader(st->device, "course.frag", SDL_GPU_SHADERSTAGE_FRAGMENT, 1, 1);
    sh_marble_v = load_spirv_shader(st->device, "marble.vert", SDL_GPU_SHADERSTAGE_VERTEX, 0, 1);
    sh_marble_f = load_spirv_shader(st->device, "marble.frag", SDL_GPU_SHADERSTAGE_FRAGMENT, 0, 1);
    sh_post_v   = load_spirv_shader(st->device, "post.vert",   SDL_GPU_SHADERSTAGE_VERTEX, 0, 0);
    sh_post_f   = load_spirv_shader(st->device, "post.frag",   SDL_GPU_SHADERSTAGE_FRAGMENT, 1, 1);
    sh_ui_v     = load_spirv_shader(st->device, "ui.vert",     SDL_GPU_SHADERSTAGE_VERTEX, 0, 1);
    sh_ui_f     = load_spirv_shader(st->device, "ui.frag",     SDL_GPU_SHADERSTAGE_FRAGMENT, 0, 0);

    if (!sh_shadow_v || !sh_shadow_f || !sh_course_v || !sh_course_f ||
        !sh_marble_v || !sh_marble_f || !sh_post_v || !sh_post_f ||
        !sh_ui_v || !sh_ui_f) {
        goto cleanup;
    }

    /* 1. Shadow Map Pipeline */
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

    /* 2. Course PBR Pipeline (Linear HDR) */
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

    /* 3. Analytic Ray-Sphere Hero Marble Pipeline (Linear HDR + gl_FragDepth) */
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

    /* 4. Post-Process ACES Tonemap & Highlight Bloom Pipeline */
    {
        SDL_GPUColorTargetDescription col_desc;
        SDL_GPUGraphicsPipelineCreateInfo pinfo;
        memset(&col_desc, 0, sizeof(col_desc));
        col_desc.format = st->ldr_format;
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

    /* 5. Motion-Designed Vector HUD & Overlay Pipeline */
    {
        SDL_GPUColorTargetDescription col_desc;
        SDL_GPUGraphicsPipelineCreateInfo pinfo;
        memset(&col_desc, 0, sizeof(col_desc));
        col_desc.format = st->ldr_format;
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
        pinfo.vertex_input_state.num_vertex_attributes = 2;
        pinfo.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
        pinfo.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
        pinfo.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
        pinfo.target_info.color_target_descriptions = &col_desc;
        pinfo.target_info.num_color_targets = 1;
        st->pipe_ui = SDL_CreateGPUGraphicsPipeline(st->device, &pinfo);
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
    if (sh_post_v)   SDL_ReleaseGPUShader(st->device, sh_post_v);
    if (sh_post_f)   SDL_ReleaseGPUShader(st->device, sh_post_f);
    if (sh_ui_v)     SDL_ReleaseGPUShader(st->device, sh_ui_v);
    if (sh_ui_f)     SDL_ReleaseGPUShader(st->device, sh_ui_f);
    return ok;
}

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
    SDL_GPUVertexAttribute ui_attrs[2] = {
        {0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, 0},
        {1, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, 8},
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
        pinfo.vertex_input_state.num_vertex_attributes = 2;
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

static bool ensure_gpu_device(HdPreset preset, SDL_GPUTextureFormat ldr_format)
{
    SDL_GPUBufferCreateInfo ui_binfo;
    SDL_GPUTransferBufferCreateInfo ui_tinfo;
    bool prev_hdr_set = g_gpu.hdr_config_set;
    bool prev_hdr_en  = g_gpu.hdr_enabled;
    float prev_peak   = g_gpu.peak_nits;
    float prev_pw     = g_gpu.paper_white_nits;

    if (g_gpu.device != NULL) {
        return true;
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

    /* Create Vulkan SDL_GPUDevice (no OpenGL fallback per BC-250 spec) */
    g_gpu.device = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV, false, "vulkan");
    if (g_gpu.device == NULL) {
        fprintf(stderr, "SDL_CreateGPUDevice(vulkan) failed: %s\n", SDL_GetError());
        return false;
    }

    /* Capability checks via SDL_GPUTextureSupportsFormat */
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

    g_gpu.shadow_size = (preset == HD_PRESET_HIGH) ? 2048u :
                        (preset == HD_PRESET_LOW)  ? 512u  : 1024u;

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
    int max_internal_h = (st->preset == HD_PRESET_LOW) ? 720 :
                         (st->preset == HD_PRESET_DEFAULT) ? 1080 : 4320;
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

/* --- GPU Vector HUD Builder --- */

typedef struct UiBatch {
    UiVertex *verts;
    uint32_t count;
} UiBatch;

static void ui_rect(UiBatch *b, float x, float y, float w, float h,
                    float r, float g, float bl, float a)
{
    if (b->count + 6 > MAX_UI_VERTS) return;
    b->verts[b->count++] = (UiVertex){x,     y,     r, g, bl, a};
    b->verts[b->count++] = (UiVertex){x + w, y,     r, g, bl, a};
    b->verts[b->count++] = (UiVertex){x + w, y + h, r, g, bl, a};
    b->verts[b->count++] = (UiVertex){x,     y,     r, g, bl, a};
    b->verts[b->count++] = (UiVertex){x + w, y + h, r, g, bl, a};
    b->verts[b->count++] = (UiVertex){x,     y + h, r, g, bl, a};
}

static const uint8_t *ui_glyph(char c)
{
    static const uint8_t G_SPACE[7] = {0, 0, 0, 0, 0, 0, 0};
    static const uint8_t G_DASH[7]  = {0, 0, 0, 14, 0, 0, 0};
    static const uint8_t G_DOT[7]   = {0, 0, 0, 0, 0, 6, 6};
    static const uint8_t G_COLON[7] = {0, 6, 6, 0, 6, 6, 0};
    static const uint8_t G_SLASH[7] = {1, 2, 4, 4, 8, 16, 0};
    static const uint8_t G_BANG[7]  = {4, 4, 4, 4, 4, 0, 4};
    static const uint8_t G_PCT[7]   = {25, 26, 4, 4, 8, 11, 19};
    static const uint8_t G_DIGITS[10][7] = {
        {14, 17, 19, 21, 25, 17, 14}, {4, 12, 4, 4, 4, 4, 14},
        {14, 17, 1, 6, 8, 16, 31},    {30, 1, 1, 14, 1, 1, 30},
        {2, 6, 10, 18, 31, 2, 2},     {31, 16, 30, 1, 1, 17, 14},
        {14, 16, 30, 17, 17, 17, 14}, {31, 1, 2, 4, 8, 8, 8},
        {14, 17, 17, 14, 17, 17, 14}, {14, 17, 17, 15, 1, 1, 14},
    };
    static const uint8_t G_ALPHA[26][7] = {
        {14, 17, 17, 31, 17, 17, 17}, {30, 17, 17, 30, 17, 17, 30},
        {14, 17, 16, 16, 16, 17, 14}, {30, 17, 17, 17, 17, 17, 30},
        {31, 16, 16, 30, 16, 16, 31}, {31, 16, 16, 30, 16, 16, 16},
        {14, 17, 16, 23, 17, 17, 14}, {17, 17, 17, 31, 17, 17, 17},
        {14, 4, 4, 4, 4, 4, 14},      {7, 2, 2, 2, 2, 18, 12},
        {17, 18, 20, 24, 20, 18, 17}, {16, 16, 16, 16, 16, 16, 31},
        {17, 27, 21, 21, 17, 17, 17}, {17, 25, 21, 19, 17, 17, 17},
        {14, 17, 17, 17, 17, 17, 14}, {30, 17, 17, 30, 16, 16, 16},
        {14, 17, 17, 17, 21, 18, 13}, {30, 17, 17, 30, 20, 18, 17},
        {15, 16, 16, 14, 1, 1, 30},   {31, 4, 4, 4, 4, 4, 4},
        {17, 17, 17, 17, 17, 17, 14}, {17, 17, 17, 17, 17, 10, 4},
        {17, 17, 17, 21, 21, 27, 17}, {17, 17, 10, 4, 10, 17, 17},
        {17, 17, 10, 4, 4, 4, 4},     {31, 1, 2, 4, 8, 16, 31},
    };
    if (c >= '0' && c <= '9') return G_DIGITS[c - '0'];
    if (c >= 'A' && c <= 'Z') return G_ALPHA[c - 'A'];
    if (c >= 'a' && c <= 'z') return G_ALPHA[c - 'a'];
    switch (c) {
    case '-': return G_DASH;
    case '.': return G_DOT;
    case ':': return G_COLON;
    case '/': return G_SLASH;
    case '!': return G_BANG;
    case '%': return G_PCT;
    default:  return G_SPACE;
    }
}

static void ui_text(UiBatch *b, float x, float y, float ps, const char *text,
                    float r, float g, float bl, float a)
{
    size_t i;
    float adv = floorf(ps * 6.0f + 0.5f);
    x = floorf(x);
    y = floorf(y);
    for (i = 0; text[i] != '\0'; ++i) {
        const uint8_t *rows = ui_glyph(text[i]);
        float cx = x + (float)i * adv;
        int row, col;
        for (row = 0; row < 7; ++row) {
            uint8_t bits = rows[row];
            if (bits == 0) continue;
            for (col = 0; col < 5; ++col) {
                if ((bits & (1u << (4 - col))) != 0) {
                    ui_rect(b, cx + (float)col * ps + 1.5f, y + (float)row * ps + 1.5f,
                            ps + 0.8f, ps + 0.8f, 0.02f, 0.02f, 0.03f, a * 0.78f);
                    ui_rect(b, cx + (float)col * ps, y + (float)row * ps,
                            ps + 0.8f, ps + 0.8f, r, g, bl, a);
                }
            }
        }
    }
}

static void ui_panel(UiBatch *b, float x, float y, float w, float h,
                     float br, float bg, float bb, float a)
{
    ui_rect(b, x, y, w, h, 0.055f, 0.062f, 0.078f, 0.86f * a);
    ui_rect(b, x, y, w, 2.0f, br, bg, bb, 0.92f * a);
    ui_rect(b, x, y + h - 1.5f, w, 1.5f, br * 0.6f, bg * 0.6f, bb * 0.6f, 0.75f * a);
    ui_rect(b, x, y, 2.0f, h, br * 0.8f, bg * 0.8f, bb * 0.8f, 0.85f * a);
    ui_rect(b, x + w - 2.0f, y, 2.0f, h, br * 0.8f, bg * 0.8f, bb * 0.8f, 0.85f * a);
}

static uint32_t build_hud_vertices(HdGpuState *st, const RenderView *view,
                                   int width, int height)
{
    UiBatch b;
    char buf[128];
    float s = clamp_f((float)height / 1080.0f, 0.65f, 2.5f);
    float margin = 22.0f * s;
    float panel_h = 62.0f * s;
    float left_w = 340.0f * s;
    float center_w = 236.0f * s;
    float right_w = 330.0f * s;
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

    /* Left Architectural Plaque: Course Name & Progress */
    ui_panel(&b, margin, margin, left_w, panel_h, 0.78f, 0.66f, 0.42f, 1.0f);
    ui_text(&b, margin + 16.0f * s, margin + 12.0f * s, 2.4f * s, view->level->name,
            0.94f, 0.91f, 0.85f, 1.0f);
    snprintf(buf, sizeof(buf), "PROGRESS %3d%%", (int)(progress * 100.0f + 0.5f));
    ui_text(&b, margin + 16.0f * s, margin + 39.0f * s, 1.6f * s, buf,
            0.78f, 0.75f, 0.68f, 0.92f);
    ui_rect(&b, margin + 162.0f * s, margin + 41.0f * s, 158.0f * s, 8.0f * s, 0.14f, 0.16f, 0.20f, 0.9f);
    ui_rect(&b, margin + 162.0f * s, margin + 41.0f * s, 158.0f * s * progress, 8.0f * s, 0.85f, 0.68f, 0.32f, 1.0f);

    /* Center Architectural Plaque: Chronometer */
    ui_panel(&b, center_x, margin, center_w, panel_h,
             time_ratio < 0.22f ? 0.92f : 0.84f,
             time_ratio < 0.22f ? 0.32f : 0.68f,
             time_ratio < 0.22f ? 0.32f : 0.34f, 1.0f);
    ui_text(&b, center_x + 18.0f * s, margin + 15.0f * s, 1.9f * s, "TIME",
            0.80f, 0.78f, 0.72f, 0.90f);
    snprintf(buf, sizeof(buf), "%05.1f", view->time_remaining);
    ui_text(&b, center_x + 84.0f * s, margin + 10.0f * s, 3.3f * s, buf,
            0.98f, time_ratio < 0.22f ? 0.42f : 0.86f, time_ratio < 0.22f ? 0.42f : 0.52f, 1.0f);
    ui_rect(&b, center_x + 18.0f * s, margin + 46.0f * s, center_w - 36.0f * s, 6.0f * s, 0.14f, 0.15f, 0.18f, 0.9f);
    ui_rect(&b, center_x + 18.0f * s, margin + 46.0f * s, (center_w - 36.0f * s) * time_ratio, 6.0f * s,
            0.90f, time_ratio < 0.22f ? 0.32f : 0.72f, 0.32f, 1.0f);

    /* Right Architectural Plaque: Velocity, Falls & Frame-Time Telemetry */
    ui_panel(&b, right_x, margin, right_w, panel_h, 0.58f, 0.72f, 0.78f, 1.0f);
    snprintf(buf, sizeof(buf), "SPEED %4.1f  FALLS %u", speed, view->falls);
    ui_text(&b, right_x + 16.0f * s, margin + 12.0f * s, 2.0f * s, buf,
            0.92f, 0.94f, 0.96f, 1.0f);
    snprintf(buf, sizeof(buf), "%.2f MS  %3.0f FPS",
             st->smooth_frame_ms, 1000.0f / fmaxf(0.1f, st->smooth_frame_ms));
    ui_text(&b, right_x + 16.0f * s, margin + 39.0f * s, 1.6f * s, buf,
            0.66f, 0.82f, 0.90f, 0.90f);

    if (view->mode == GAME_TITLE) {
        float mw = 600.0f * s, mh = 136.0f * s;
        float mx = (float)width * 0.5f - mw * 0.5f;
        float my = (float)height * 0.68f;
        ui_panel(&b, mx, my, mw, mh, 0.86f, 0.70f, 0.34f, 0.96f);
        ui_text(&b, mx + 44.0f * s, my + 20.0f * s, 3.2f * s, "MARBLE MADNESS : NATIVE HD",
                0.96f, 0.92f, 0.84f, 1.0f);
        ui_text(&b, mx + 68.0f * s, my + 62.0f * s, 2.2f * s, "PRESS START OR ENTER TO ROLL",
                0.92f, 0.76f, 0.38f, 1.0f);
        ui_text(&b, mx + 52.0f * s, my + 98.0f * s, 1.6f * s, "DPAD/1-6 SELECT COURSE   STICK/MOUSE/WASD STEER",
                0.78f, 0.82f, 0.86f, 0.92f);
    } else if (view->mode == GAME_PLAYING && view->countdown_time > 0.0f) {
        float mw = 310.0f * s, mh = 68.0f * s;
        float mx = (float)width * 0.5f - mw * 0.5f;
        float my = margin + panel_h + 16.0f * s;
        int sec = (int)ceilf(view->countdown_time);
        ui_panel(&b, mx, my, mw, mh, 0.88f, 0.72f, 0.34f, 0.94f);
        snprintf(buf, sizeof(buf), "GET READY   %d", sec);
        ui_text(&b, mx + 36.0f * s, my + 22.0f * s, 2.8f * s, buf,
                0.98f, 0.88f, 0.48f, 1.0f);
    } else if (view->mode == GAME_PLAYING && view->race_start_cue_time > 0.0f) {
        float mw = 240.0f * s, mh = 62.0f * s;
        float mx = (float)width * 0.5f - mw * 0.5f;
        float my = margin + panel_h + 16.0f * s;
        ui_panel(&b, mx, my, mw, mh, 0.48f, 0.88f, 0.62f, 0.92f);
        ui_text(&b, mx + 62.0f * s, my + 19.0f * s, 2.8f * s, "ROLL!",
                0.72f, 0.98f, 0.82f, 1.0f);
    } else if (view->mode == GAME_FINISHED || view->mode == GAME_TIME_UP) {
        float mw = 560.0f * s, mh = 116.0f * s;
        float mx = (float)width * 0.5f - mw * 0.5f;
        float my = (float)height * 0.76f;
        ui_panel(&b, mx, my, mw, mh, 0.86f, 0.70f, 0.34f, 0.96f);
        if (view->mode == GAME_FINISHED) {
            snprintf(buf, sizeof(buf), "COURSE COMPLETE   %05.2f SEC", view->finish_time);
        } else {
            snprintf(buf, sizeof(buf), "TIME EXPIRED   TRY AGAIN");
        }
        ui_text(&b, mx + 42.0f * s, my + 24.0f * s, 2.8f * s, buf, 0.96f, 0.88f, 0.58f, 1.0f);
        ui_text(&b, mx + 72.0f * s, my + 74.0f * s, 1.8f * s, "PRESS START OR ENTER TO RACE AGAIN",
                0.88f, 0.90f, 0.92f, 0.92f);
    }

    SDL_UnmapGPUTransferBuffer(st->device, st->tb_ui);
    return b.count;
}

/* --- Core Multi-Pass Linear HDR Frame Execution --- */

static bool execute_gpu_frame(HdGpuState *st, const RenderView *view,
                              SDL_GPUTexture *final_target,
                              int width, int height, bool download_to_tb)
{
    uint64_t now_ns = SDL_GetTicksNS();
    float frame_ms = (float)(now_ns - st->last_frame_ns) / 1000000.0f;
    Vec3 marble_pos = lerp_vec3(view->previous_marble_position,
                                view->marble_position,
                                view->interpolation_alpha);
    Quaternion marble_quat = nlerp_quat(view->previous_marble_orientation,
                                        view->marble_orientation,
                                        view->interpolation_alpha);
    float ground_z = marble_pos.z - view->marble_radius;
    Vec3 target, eye, light_dir;
    float view_mat[16], proj_mat[16], view_proj[16];
    float light_view[16], light_proj[16], light_vp[16];
    uint32_t ui_vert_count;
    SDL_GPUCommandBuffer *cmd;
    size_t i;

    if (!rebuild_course_mesh(st, view->level)) {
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
        st->smooth_frame_ms = 2.4f;
    }

    if (!native_level_height(view->level, view->camera_x, view->camera_y, &ground_z, NULL)) {
        ground_z = marble_pos.z - view->marble_radius;
    }

    /* Damped look-ahead camera + subtle impact response */
    for (i = 0; i < view->event_count; ++i) {
        if (view->events[i].type == GAME_EVENT_IMPACT ||
            view->events[i].type == GAME_EVENT_BUMPER_HIT) {
            st->cam_shake = fminf(0.18f, st->cam_shake + view->events[i].strength * 0.008f);
        }
    }
    st->cam_shake *= 0.86f;

    {
        float look_x = view->camera_x + clamp_f(view->marble_velocity.x * 0.09f, -1.6f, 1.6f);
        float look_y = view->camera_y + clamp_f(view->marble_velocity.y * 0.09f, -1.6f, 1.6f);
        float look_z = ground_z;
        if (!st->cam_initialized || view->elapsed < 0.05f) {
            st->cam_smooth_x = look_x;
            st->cam_smooth_y = look_y;
            st->cam_smooth_z = look_z;
            st->cam_initialized = true;
        } else {
            st->cam_smooth_x += (look_x - st->cam_smooth_x) * 0.14f;
            st->cam_smooth_y += (look_y - st->cam_smooth_y) * 0.14f;
            st->cam_smooth_z += (look_z - st->cam_smooth_z) * 0.12f;
        }
    }

    target = (Vec3){
        st->cam_smooth_x + sinf(view->elapsed * 38.0f) * st->cam_shake,
        st->cam_smooth_y + cosf(view->elapsed * 43.0f) * st->cam_shake,
        st->cam_smooth_z - 0.5f,
    };
    /* Telephoto isometric camera (18 deg FOV at 54 units distance) */
    eye = (Vec3){
        target.x + 31.0f,
        target.y + 31.0f,
        target.z + 36.5f,
    };
    mat4_look_at(view_mat, eye, target, (Vec3){0.0f, 0.0f, 1.0f});
    mat4_perspective_vk(proj_mat, 18.0f * (PI_F / 180.0f),
                        (float)width / fmaxf(1.0f, (float)height), 4.0f, 180.0f);
    mat4_mul(view_proj, proj_mat, view_mat);

    /* Directional sun orthographic shadow matrix centered on camera focus */
    light_dir = (Vec3){-0.38f, 0.48f, 0.790569f};
    {
        Vec3 light_eye = {
            target.x + light_dir.x * 40.0f,
            target.y + light_dir.y * 40.0f,
            target.z + light_dir.z * 40.0f,
        };
        mat4_look_at(light_view, light_eye, target, (Vec3){0.0f, 0.0f, 1.0f});
        mat4_ortho_vk(light_proj, -22.0f, 22.0f, -22.0f, 22.0f, 2.0f, 95.0f);
        mat4_mul(light_vp, light_proj, light_view);
    }

    ui_vert_count = build_hud_vertices(st, view, width, height);

    cmd = SDL_AcquireGPUCommandBuffer(st->device);
    if (cmd == NULL) return false;

    /* Upload UI vertices */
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
        SDL_DrawGPUIndexedPrimitives(pass, st->course_index_count, 1, 0, 0, 0);
        SDL_EndGPURenderPass(pass);
    }

    /* --- PASS 2: Linear HDR PBR Course + Analytic Ray-Sphere Hero Marble --- */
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

        memset(&cti, 0, sizeof(cti));
        cti.texture = st->tex_hdr;
        cti.clear_color = (SDL_FColor){0.028f, 0.036f, 0.055f, 1.0f};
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

        /* 2A: 3D Architectural Course, Curbs, Columns, and Bumpers */
        SDL_BindGPUGraphicsPipeline(pass, st->pipe_course);
        memcpy(cv_ubo.view_proj, view_proj, sizeof(view_proj));
        memcpy(cv_ubo.light_vp, light_vp, sizeof(light_vp));
        SDL_PushGPUVertexUniformData(cmd, 0, &cv_ubo, sizeof(cv_ubo));

        sf_ubo.camera_pos_time[0] = eye.x;
        sf_ubo.camera_pos_time[1] = eye.y;
        sf_ubo.camera_pos_time[2] = eye.z;
        sf_ubo.camera_pos_time[3] = view->elapsed;
        sf_ubo.marble_pos_radius[0] = marble_pos.x;
        sf_ubo.marble_pos_radius[1] = marble_pos.y;
        sf_ubo.marble_pos_radius[2] = marble_pos.z;
        sf_ubo.marble_pos_radius[3] = view->marble_radius;
        sf_ubo.light_dir_pad[0] = light_dir.x;
        sf_ubo.light_dir_pad[1] = light_dir.y;
        sf_ubo.light_dir_pad[2] = light_dir.z;
        sf_ubo.light_dir_pad[3] = 0.0f;
        sf_ubo.goal_pos_radius[0] = view->level->goal.x;
        sf_ubo.goal_pos_radius[1] = view->level->goal.y;
        sf_ubo.goal_pos_radius[2] = view->level->goal.z;
        sf_ubo.goal_pos_radius[3] = view->level->goal_radius;
        SDL_PushGPUFragmentUniformData(cmd, 0, &sf_ubo, sizeof(sf_ubo));
        SDL_BindGPUFragmentSamplers(pass, 0, &shadow_bind, 1);

        SDL_BindGPUVertexBuffers(pass, 0, &vbind, 1);
        SDL_BindGPUIndexBuffer(pass, &ibind, SDL_GPU_INDEXELEMENTSIZE_32BIT);
        SDL_DrawGPUIndexedPrimitives(pass, st->course_index_count, 1, 0, 0, 0);

        /* 2B: Analytic Ray-Sphere Hero Marble with Quaternion Dichroic Swirl */
        SDL_BindGPUGraphicsPipeline(pass, st->pipe_marble);
        memcpy(mv_ubo.view_proj, view_proj, sizeof(view_proj));
        memcpy(mv_ubo.marble_pos_radius, sf_ubo.marble_pos_radius, sizeof(mv_ubo.marble_pos_radius));
        SDL_PushGPUVertexUniformData(cmd, 0, &mv_ubo, sizeof(mv_ubo));

        memcpy(mf_ubo.view_proj, view_proj, sizeof(view_proj));
        memcpy(mf_ubo.camera_pos_time, sf_ubo.camera_pos_time, sizeof(mf_ubo.camera_pos_time));
        memcpy(mf_ubo.marble_pos_radius, sf_ubo.marble_pos_radius, sizeof(mf_ubo.marble_pos_radius));
        mf_ubo.marble_quat[0] = marble_quat.x;
        mf_ubo.marble_quat[1] = marble_quat.y;
        mf_ubo.marble_quat[2] = marble_quat.z;
        mf_ubo.marble_quat[3] = marble_quat.w;
        memcpy(mf_ubo.light_dir_pad, sf_ubo.light_dir_pad, sizeof(mf_ubo.light_dir_pad));
        SDL_PushGPUFragmentUniformData(cmd, 0, &mf_ubo, sizeof(mf_ubo));

        vbind.buffer = st->vb_marble_box;
        ibind.buffer = st->ib_marble_box;
        SDL_BindGPUVertexBuffers(pass, 0, &vbind, 1);
        SDL_BindGPUIndexBuffer(pass, &ibind, SDL_GPU_INDEXELEMENTSIZE_16BIT);
        SDL_DrawGPUIndexedPrimitives(pass, st->marble_box_index_count, 1, 0, 0, 0);

        SDL_EndGPURenderPass(pass);
    }

    /* --- PASS 3: HDR10 ST2084 PQ / SDR ACES Tonemap, Highlight Bloom & Vector HUD --- */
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
        pf_ubo.resolution_exposure_bloom[2] = 1.05f;
        pf_ubo.resolution_exposure_bloom[3] = (st->preset == HD_PRESET_LOW) ? 0.08f : 0.22f;
        pf_ubo.hdr_params[0] = hdr_mode;
        pf_ubo.hdr_params[1] = st->paper_white_nits;
        pf_ubo.hdr_params[2] = st->peak_nits;
        pf_ubo.hdr_params[3] = 0.0f;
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

        /* Prefer HDR10_ST2084 (PQ with BT.2020) when supported, fall back to SDR */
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

        /* Pace frames for 60 fps when running on a >65 Hz panel (e.g. 120 Hz LG TV without VRR) */
        disp_id = SDL_GetDisplayForWindow(window);
        disp_mode = disp_id ? SDL_GetCurrentDisplayMode(disp_id) : NULL;
        g_gpu.pace_60hz = (disp_mode != NULL && disp_mode->refresh_rate > 65.0f);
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
    SDL_CancelGPUCommandBuffer(cmd);
    if (swapchain == NULL || sw == 0 || sh == 0) {
        return true;
    }
    if (!ensure_render_targets(&g_gpu, (int)sw, (int)sh, false)) {
        return false;
    }
    ok = execute_gpu_frame(&g_gpu, view, swapchain, (int)sw, (int)sh, false);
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
    if (!execute_gpu_frame(&g_gpu, view, g_gpu.tex_ldr, w, h, true)) {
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
    if (!execute_gpu_frame(&g_gpu, view, g_gpu.tex_ldr, width, height, true)) {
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
    /* Advance past 3.0s (360-step) pre-race countdown so benchmark measures active rolling */
    for (i = 0; i < 360; ++i) {
        native_game_update(&game, 1.0f / 120.0f, 0);
    }

    /* Warmup 8 GPU frames */
    for (i = 0; i < 8; ++i) {
        RenderView view = native_game_render_view(&game, 1.0f);
        if (!execute_gpu_frame(&g_gpu, &view, g_gpu.tex_ldr, width, height, false)) {
            free(times_ms);
            return false;
        }
        SDL_WaitForGPUIdle(g_gpu.device);
    }

    for (i = 0; i < frames; ++i) {
        uint64_t t0, t1;
        RenderView view;
        /* Fixed deterministic camera/marble sweep across Practice Race */
        uint32_t inp = (i < 120) ? INPUT_RIGHT :
                       (i < 240) ? INPUT_DOWN :
                       (i < 360) ? (INPUT_DOWN | INPUT_LEFT) : INPUT_LEFT;
        native_game_update(&game, 1.0f / 120.0f, inp);
        native_game_update(&game, 1.0f / 120.0f, inp);
        view = native_game_render_view(&game, 1.0f);

        t0 = SDL_GetTicksNS();
        if (!execute_gpu_frame(&g_gpu, &view, g_gpu.tex_ldr, width, height, false)) {
            free(times_ms);
            return false;
        }
        SDL_WaitForGPUIdle(g_gpu.device);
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
        if (g_gpu.vb_marble_shadow) SDL_ReleaseGPUBuffer(g_gpu.device, g_gpu.vb_marble_shadow);
        if (g_gpu.ib_marble_shadow) SDL_ReleaseGPUBuffer(g_gpu.device, g_gpu.ib_marble_shadow);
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
