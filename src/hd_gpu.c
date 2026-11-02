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
 * Luxury Architectural Stone & Mineral Palette:
 * Replaces flat pastel colors with high-contrast Calacatta marble, Nero Marquina
 * obsidian-slate, burnished terracotta porphyry, and warm Roman travertine.
 */
static void mineral_palette_linear(Rgb design, SurfaceMaterial mat,
                                   float *out_r, float *out_g, float *out_b)
{
    float sr = (float)design.r / 255.0f;
    float sg = (float)design.g / 255.0f;
    float sb = (float)design.b / 255.0f;

    if (mat == SURFACE_STONE) {
        if (sb > sr && sb > sg * 0.95f) {
            /* Deep Imperial Slate & Sapphire-Veined Calacatta Marble */
            sr = 0.24f; sg = 0.34f; sb = 0.48f;
        } else if (sr > 0.80f && sg < 0.55f && sb > 0.50f) {
            /* Burnished Porphyry & Rose-Copper Travertine (replaces flat pastel pink) */
            sr = 0.48f; sg = 0.28f; sb = 0.26f;
        } else if (sr > 0.80f && sg > 0.60f) {
            /* Warm Honed Roman Travertine & Gold Sandstone */
            sr = 0.78f; sg = 0.66f; sb = 0.48f;
        } else {
            /* Nero Marquina & Warm Basalt-Limestone */
            sr = 0.36f + sr * 0.28f;
            sg = 0.34f + sg * 0.25f;
            sb = 0.32f + sb * 0.22f;
        }
    } else if (mat == SURFACE_RUBBER) {
        sr = 0.14f; sg = 0.36f; sb = 0.28f;
    } else if (mat == SURFACE_ICE) {
        sr = 0.55f; sg = 0.82f; sb = 0.96f;
    } else if (mat == SURFACE_GOAL) {
        sr = 0.90f; sg = 0.86f; sb = 0.78f;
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

static void mb_add_monumental_pier(MeshBuilder *mb, float cx, float cy,
                                   float z_top, float z_bot, float radius)
{
    enum { SEGMENTS = 16 };
    int i;
    float height = z_top - z_bot;
    float base_h = 1.05f;
    float cap_h  = 0.78f;
    float shaft_bot = z_bot + base_h;
    float shaft_top = z_top - cap_h;
    if (height < 1.8f) return;

    /* 1. Stepped Roman Travertine & Bronze Plinth Base in the Sunken Courtyard */
    {
        float w1 = radius * 1.65f;
        float w2 = radius * 1.32f;
        float w3 = radius * 1.14f;
        mb_add_box(mb, cx - w1, cy - w1, z_bot,         cx + w1, cy + w1, z_bot + 0.48f,
                   0.52f, 0.45f, 0.36f, 6.0f);
        mb_add_box(mb, cx - w2, cy - w2, z_bot + 0.48f, cx + w2, cy + w2, z_bot + 0.88f,
                   0.58f, 0.50f, 0.40f, 6.0f);
        mb_add_box(mb, cx - w3, cy - w3, z_bot + 0.88f, cx + w3, cy + w3, shaft_bot,
                   0.76f, 0.58f, 0.28f, 4.0f);
    }

    /* 2. Classical Abacus Slab + 4 Cantilevered Stone Corbel Brackets Supporting the Deck */
    {
        float ab_w = radius * 1.48f;
        float cb_len = radius * 2.15f;
        float cb_thick = radius * 0.48f;
        mb_add_box(mb, cx - ab_w, cy - ab_w, z_top - 0.32f, cx + ab_w, cy + ab_w, z_top,
                   0.58f, 0.50f, 0.40f, 6.0f);
        /* X-axis & Y-axis stepped corbel brackets under the deck */
        mb_add_box(mb, cx - cb_len, cy - cb_thick, z_top - 0.56f, cx + cb_len, cy + cb_thick, z_top - 0.28f,
                   0.52f, 0.44f, 0.35f, 6.0f);
        mb_add_box(mb, cx - cb_thick, cy - cb_len, z_top - 0.56f, cx + cb_thick, cy + cb_len, z_top - 0.28f,
                   0.52f, 0.44f, 0.35f, 6.0f);
    }

    /* 3. Fluted Cylindrical Column Shaft (mat_id = 10) + Flared Bronze Echinus Capital */
    for (i = 0; i < SEGMENTS; ++i) {
        float u0 = (float)i / (float)SEGMENTS;
        float u1 = (float)(i + 1) / (float)SEGMENTS;
        float a0 = u0 * TAU_F;
        float a1 = u1 * TAU_F;
        Vec3 n0 = {cosf(a0), sinf(a0), 0.0f};
        Vec3 n1 = {cosf(a1), sinf(a1), 0.0f};

        /* Flared Echinus Capital */
        {
            float r_top  = radius * 1.36f;
            float r_neck = radius * 1.02f;
            Vec3 p0 = {cx + n0.x * r_top,  cy + n0.y * r_top,  z_top - 0.32f};
            Vec3 p1 = {cx + n1.x * r_top,  cy + n1.y * r_top,  z_top - 0.32f};
            Vec3 p2 = {cx + n1.x * r_neck, cy + n1.y * r_neck, shaft_top};
            Vec3 p3 = {cx + n0.x * r_neck, cy + n0.y * r_neck, shaft_top};
            mb_add_smooth_quad(mb, p0, p1, p2, p3, n0, n1, n1, n0,
                               u0, 0.0f, u1, 1.0f, 0.78f, 0.60f, 0.28f, 4.0f);
        }

        /* Classical Concave Fluted Stone Column Shaft */
        if (shaft_top > shaft_bot + 0.1f) {
            Vec3 p0 = {cx + n0.x * radius, cy + n0.y * radius, shaft_top};
            Vec3 p1 = {cx + n1.x * radius, cy + n1.y * radius, shaft_top};
            Vec3 p2 = {cx + n1.x * radius, cy + n1.y * radius, shaft_bot};
            Vec3 p3 = {cx + n0.x * radius, cy + n0.y * radius, shaft_bot};
            mb_add_smooth_quad(mb, p0, p1, p2, p3, n0, n1, n1, n0,
                               u0, 0.0f, u1, shaft_top - shaft_bot,
                               0.56f, 0.49f, 0.40f, 10.0f);
        }
    }
}

/* Spans a 3D segmented Classical stone arch between two adjacent support piers */
static void mb_add_stone_arch(MeshBuilder *mb,
                              float x0, float y0, float z0,
                              float x1, float y1, float z1,
                              float floor_z, float thickness)
{
    enum { ARCH_SEGS = 10 };
    float dx = x1 - x0;
    float dy = y1 - y0;
    float span = hypotf(dx, dy);
    float z_top = fminf(z0, z1);
    float arch_rise = fminf(1.65f, span * 0.30f);
    float z_spring = z_top - arch_rise - 0.35f;
    float nx = (span > 0.001f) ? (-dy / span) : 0.0f;
    float ny = (span > 0.001f) ? ( dx / span) : 1.0f;
    int s;
    if (fabsf(z0 - z1) > 0.25f || span < 2.5f || span > 9.2f || z_spring <= floor_z + 2.0f) {
        return;
    }

    for (s = 0; s < ARCH_SEGS; ++s) {
        float t0 = (float)s / (float)ARCH_SEGS;
        float t1 = (float)(s + 1) / (float)ARCH_SEGS;
        float sx0 = x0 + dx * t0;
        float sy0 = y0 + dy * t0;
        float sx1 = x0 + dx * t1;
        float sy1 = y0 + dy * t1;
        float bot0 = z_spring + sinf(t0 * PI_F) * arch_rise;
        float bot1 = z_spring + sinf(t1 * PI_F) * arch_rise;

        Vec3 f0 = {sx0 + nx * thickness, sy0 + ny * thickness, z_top};
        Vec3 f1 = {sx1 + nx * thickness, sy1 + ny * thickness, z_top};
        Vec3 f2 = {sx1 + nx * thickness, sy1 + ny * thickness, bot1};
        Vec3 f3 = {sx0 + nx * thickness, sy0 + ny * thickness, bot0};

        Vec3 b0 = {sx1 - nx * thickness, sy1 - ny * thickness, z_top};
        Vec3 b1 = {sx0 - nx * thickness, sy0 - ny * thickness, z_top};
        Vec3 b2 = {sx0 - nx * thickness, sy0 - ny * thickness, bot0};
        Vec3 b3 = {sx1 - nx * thickness, sy1 - ny * thickness, bot1};

        mb_add_quad(mb, f0, f1, f2, f3, (Vec3){nx, ny, 0.0f},
                    t0 * span, 0.0f, t1 * span, z_top - bot0, 0.48f, 0.41f, 0.33f, 6.0f);
        mb_add_quad(mb, b0, b1, b2, b3, (Vec3){-nx, -ny, 0.0f},
                    t0 * span, 0.0f, t1 * span, z_top - bot0, 0.48f, 0.41f, 0.33f, 6.0f);
        mb_add_quad(mb, f3, f2, b3, b2, (Vec3){0.0f, 0.0f, -1.0f},
                    t0 * span, 0.0f, t1 * span, thickness * 2.0f, 0.36f, 0.31f, 0.25f, 6.0f);
    }
}

static void mb_add_curb_rail(MeshBuilder *mb, const NativeLevel *level,
                             size_t self_index, const CourseSurface *s,
                             float ax, float ay, float bx, float by,
                             float out_nx, float out_ny)
{
    const float w = 0.16f;
    float span = hypotf(bx - ax, by - ay);
    int steps = (int)ceilf(fmaxf(1.0f, span));
    int i;
    float r = 0.76f, g = 0.58f, b = 0.26f;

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

        if (native_level_height(level, mx + out_nx * 0.30f, my + out_ny * 0.30f,
                                &adj_z, &adj_idx) &&
            adj_idx != (unsigned)self_index &&
            fabsf(adj_z - zm) < 0.75f) {
            is_portal = true;
        }

        if (is_portal) {
            /* Flush inlaid brushed-bronze transition threshold strip between connected slabs */
            float h = 0.008f;
            Vec3 p0 = {x0 - out_nx * 0.06f, y0 - out_ny * 0.06f, za + h};
            Vec3 p1 = {x1 - out_nx * 0.06f, y1 - out_ny * 0.06f, zb + h};
            Vec3 p2 = {x1 + out_nx * 0.02f, y1 + out_ny * 0.02f, zb + h};
            Vec3 p3 = {x0 + out_nx * 0.02f, y0 + out_ny * 0.02f, za + h};
            mb_add_quad(mb, p0, p1, p2, p3, (Vec3){0.0f, 0.0f, 1.0f},
                        (float)i, 0.0f, (float)(i + 1), 1.0f,
                        r, g, b, 4.0f);
        } else {
            /* 3D beveled architectural bronze & stone curb rail */
            float h = 0.16f;
            Vec3 a_in_bot  = {x0 - out_nx * w, y0 - out_ny * w, za};
            Vec3 b_in_bot  = {x1 - out_nx * w, y1 - out_ny * w, zb};
            Vec3 a_in_top  = {x0 - out_nx * w * 0.72f, y0 - out_ny * w * 0.72f, za + h};
            Vec3 b_in_top  = {x1 - out_nx * w * 0.72f, y1 - out_ny * w * 0.72f, zb + h};
            Vec3 a_out_top = {x0 + out_nx * 0.05f, y0 + out_ny * 0.05f, za + h};
            Vec3 b_out_top = {x1 + out_nx * 0.05f, y1 + out_ny * 0.05f, zb + h};
            Vec3 a_out_bot = {x0 + out_nx * 0.05f, y0 + out_ny * 0.05f, za};
            Vec3 b_out_bot = {x1 + out_nx * 0.05f, y1 + out_ny * 0.05f, zb};

            mb_add_quad(mb, a_in_top, b_in_top, b_out_top, a_out_top,
                        (Vec3){0.0f, 0.0f, 1.0f}, (float)i, 0.0f, (float)(i + 1), 1.0f,
                        r, g, b, 4.0f);
            mb_add_quad(mb, a_in_bot, b_in_bot, b_in_top, a_in_top,
                        (Vec3){-out_nx, -out_ny, 0.38f}, (float)i, 0.0f, (float)(i + 1), 1.0f,
                        r * 0.88f, g * 0.88f, b * 0.88f, 4.0f);
            mb_add_quad(mb, a_out_top, b_out_top, b_out_bot, a_out_bot,
                        (Vec3){out_nx, out_ny, 0.1f}, (float)i, 0.0f, (float)(i + 1), 1.0f,
                        r * 0.74f, g * 0.74f, b * 0.74f, 4.0f);
        }
    }
}

static void mb_add_retaining_wall(MeshBuilder *mb,
                                  const NativeLevel *level,
                                  size_t self_index,
                                  const CourseSurface *s,
                                  float ax, float ay, float bx, float by,
                                  float out_nx, float out_ny)
{
    float span = hypotf(bx - ax, by - ay);
    int steps = (int)ceilf(fmaxf(1.0f, span));
    int i;
    const float wall_h = 2.35f;
    Vec3 n = {out_nx, out_ny, 0.0f};
    const float wr = 0.50f, wg = 0.43f, wb = 0.35f;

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

        /* 3D projecting stone cornice molding at deck lip */
        {
            float cov_h = fminf(0.28f, drop * 0.32f);
            Vec3 c0 = {x0 + out_nx * 0.08f, y0 + out_ny * 0.08f, z0};
            Vec3 c1 = {x1 + out_nx * 0.08f, y1 + out_ny * 0.08f, z1};
            Vec3 c2 = {x1 + out_nx * 0.08f, y1 + out_ny * 0.08f, z1 - cov_h};
            Vec3 c3 = {x0 + out_nx * 0.08f, y0 + out_ny * 0.08f, z0 - cov_h};
            mb_add_quad(mb, c0, c1, c2, c3, n, (float)i, 0.0f, (float)(i + 1), cov_h,
                        0.66f, 0.56f, 0.42f, 6.0f);
        }

        /* Dressed ashlar stone retaining wall */
        {
            Vec3 p0 = {x0, y0, z0 - 0.24f};
            Vec3 p1 = {x1, y1, z1 - 0.24f};
            Vec3 p2 = {x1, y1, z1 - drop};
            Vec3 p3 = {x0, y0, z0 - drop};
            mb_add_quad(mb, p0, p1, p2, p3, n, (float)i, 0.24f, (float)(i + 1), drop,
                        wr, wg, wb, 6.0f);
        }
    }
}

/* Builds a 3D Sunken Classical Courtyard with Coffered Plazas, Aqueduct Bridges & Reflecting Pools */
static void mb_add_sunken_courtyard(MeshBuilder *mb,
                                    float min_x, float max_x,
                                    float min_y, float max_y,
                                    float floor_z)
{
    float pad = 140.0f;
    float gx, gy;
    float step = 12.0f;
    float start_x = floorf((min_x - 36.0f) / step) * step;
    float end_x   = ceilf((max_x + 36.0f) / step) * step;
    float start_y = floorf((min_y - 36.0f) / step) * step;
    float end_y   = ceilf((max_y + 36.0f) / step) * step;

    /* 1. Calm Subterranean Reflecting Water Basin */
    mb_add_quad(mb,
                (Vec3){min_x - pad, min_y - pad, floor_z},
                (Vec3){max_x + pad, min_y - pad, floor_z},
                (Vec3){max_x + pad, max_y + pad, floor_z},
                (Vec3){min_x - pad, max_y + pad, floor_z},
                (Vec3){0.0f, 0.0f, 1.0f},
                min_x - pad, min_y - pad, max_x + pad, max_y + pad,
                0.02f, 0.04f, 0.06f, 7.0f);

    /* 2. 3D Raised Coffered Stone Courtyard Terraces, Bridges & Lantern Pavilions */
    for (gy = start_y; gy <= end_y; gy += step) {
        for (gx = start_x; gx <= end_x; gx += step) {
            int ix = (int)floorf(gx / step + 0.5f);
            int iy = (int)floorf(gy / step + 0.5f);
            float p_w = 4.2f;
            float p_h = 0.72f;

            /* Stepped dark basalt-slate courtyard island */
            mb_add_box(mb, gx - p_w, gy - p_w, floor_z, gx + p_w, gy + p_w, floor_z + p_h,
                       0.12f, 0.14f, 0.18f, 6.0f);
            /* Upper honed basalt terrace deck with tile seams */
            mb_add_quad(mb,
                        (Vec3){gx - (p_w - 0.35f), gy - (p_w - 0.35f), floor_z + p_h + 0.02f},
                        (Vec3){gx + (p_w - 0.35f), gy - (p_w - 0.35f), floor_z + p_h + 0.02f},
                        (Vec3){gx + (p_w - 0.35f), gy + (p_w - 0.35f), floor_z + p_h + 0.02f},
                        (Vec3){gx - (p_w - 0.35f), gy + (p_w - 0.35f), floor_z + p_h + 0.02f},
                        (Vec3){0.0f, 0.0f, 1.0f},
                        gx - (p_w - 0.35f), gy - (p_w - 0.35f),
                        gx + (p_w - 0.35f), gy + (p_w - 0.35f),
                        0.14f, 0.17f, 0.22f, 0.0f);

            /* Stone causeway bridges spanning across the reflecting pool between islands */
            if (gx + step <= end_x) {
                mb_add_box(mb, gx + p_w, gy - 1.35f, floor_z, gx + step - p_w, gy + 1.35f, floor_z + 0.48f,
                           0.10f, 0.12f, 0.16f, 6.0f);
            }
            if (gy + step <= end_y) {
                mb_add_box(mb, gx - 1.35f, gy + p_w, floor_z, gx + 1.35f, gy + step - p_w, floor_z + 0.48f,
                           0.10f, 0.12f, 0.16f, 6.0f);
            }

            /* Warm bronze courtyard lantern obelisk on alternating outer courtyard plazas */
            if (((ix + iy) & 1) == 0 &&
                (gx < min_x - 3.5f || gx > max_x + 3.5f || gy < min_y - 3.5f || gy > max_y + 3.5f)) {
                mb_add_box(mb, gx - 0.55f, gy - 0.55f, floor_z + p_h, gx + 0.55f, gy + 0.55f, floor_z + p_h + 1.65f,
                           0.24f, 0.22f, 0.20f, 6.0f);
                mb_add_box(mb, gx - 0.36f, gy - 0.36f, floor_z + p_h + 1.65f, gx + 0.36f, gy + 0.36f, floor_z + p_h + 2.15f,
                           1.0f, 0.68f, 0.22f, 9.0f);
            }
        }
    }
}

static void mb_add_bumper_mesh(MeshBuilder *mb, const NativeLevel *level,
                               const Bumper *bumper)
{
    enum { SLICES = 28, RINGS = 9 };
    float ground = 0.0f;
    float r, g, b;
    int ring, s;
    float rad = bumper->radius;
    float h_scale = 0.82f;

    if (!native_level_height(level, bumper->x, bumper->y, &ground, NULL)) {
        return;
    }
    r = powf((float)bumper->color.r / 255.0f, 2.2f);
    g = powf((float)bumper->color.g / 255.0f, 2.2f);
    b = powf((float)bumper->color.b / 255.0f, 2.2f);

    /* Recessed brushed-bronze floor bezel around bumper */
    for (s = 0; s < SLICES; ++s) {
        float a0 = (float)s * TAU_F / (float)SLICES;
        float a1 = (float)(s + 1) * TAU_F / (float)SLICES;
        float ri = rad * 1.00f;
        float ro = rad * 1.20f;
        Vec3 p0 = {bumper->x + cosf(a0) * ri, bumper->y + sinf(a0) * ri, ground + 0.015f};
        Vec3 p1 = {bumper->x + cosf(a1) * ri, bumper->y + sinf(a1) * ri, ground + 0.015f};
        Vec3 p2 = {bumper->x + cosf(a1) * ro, bumper->y + sinf(a1) * ro, ground + 0.015f};
        Vec3 p3 = {bumper->x + cosf(a0) * ro, bumper->y + sinf(a0) * ro, ground + 0.015f};
        mb_add_quad(mb, p0, p1, p2, p3, (Vec3){0.0f, 0.0f, 1.0f},
                    0.0f, 0.0f, 1.0f, 1.0f, 0.78f, 0.60f, 0.28f, 4.0f);
    }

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
            Vec3 n00 = {cosf(a0) * cosf(phi0), sinf(a0) * cosf(phi0), sinf(phi0)};
            Vec3 n10 = {cosf(a1) * cosf(phi0), sinf(a1) * cosf(phi0), sinf(phi0)};
            Vec3 n11 = {cosf(a1) * cosf(phi1), sinf(a1) * cosf(phi1), sinf(phi1)};
            Vec3 n01 = {cosf(a0) * cosf(phi1), sinf(a0) * cosf(phi1), sinf(phi1)};
            mb_add_smooth_quad(mb, p00, p10, p11, p01, n00, n10, n11, n01,
                               u0, v0, u1, v1, r, g, b, 5.0f);
        }
    }
}

static void mb_add_goal_ring(MeshBuilder *mb, const NativeLevel *level)
{
    enum { SEGMENTS = 36 };
    float ground = level->goal.z;
    float r_outer = level->goal_radius * 0.98f;
    float r_mid   = level->goal_radius * 0.80f;
    float r_inner = level->goal_radius * 0.68f;
    int i;
    native_level_height(level, level->goal.x, level->goal.y, &ground, NULL);
    for (i = 0; i < SEGMENTS; ++i) {
        float a0 = (float)i * TAU_F / (float)SEGMENTS;
        float a1 = (float)(i + 1) * TAU_F / (float)SEGMENTS;
        Vec3 p0 = {level->goal.x + cosf(a0) * r_mid,   level->goal.y + sinf(a0) * r_mid,   ground + 0.055f};
        Vec3 p1 = {level->goal.x + cosf(a1) * r_mid,   level->goal.y + sinf(a1) * r_mid,   ground + 0.055f};
        Vec3 p2 = {level->goal.x + cosf(a1) * r_outer, level->goal.y + sinf(a1) * r_outer, ground + 0.025f};
        Vec3 p3 = {level->goal.x + cosf(a0) * r_outer, level->goal.y + sinf(a0) * r_outer, ground + 0.025f};
        mb_add_quad(mb, p0, p1, p2, p3, (Vec3){0.0f, 0.0f, 1.0f},
                    (float)i / (float)SEGMENTS, 0.0f, (float)(i + 1) / (float)SEGMENTS, 1.0f,
                    0.92f, 0.72f, 0.28f, 4.0f);
        {
            Vec3 g0 = {level->goal.x + cosf(a0) * r_inner, level->goal.y + sinf(a0) * r_inner, ground + 0.045f};
            Vec3 g1 = {level->goal.x + cosf(a1) * r_inner, level->goal.y + sinf(a1) * r_inner, ground + 0.045f};
            mb_add_quad(mb, g0, g1, p1, p0, (Vec3){0.0f, 0.0f, 1.0f},
                        0.0f, 0.0f, 1.0f, 1.0f, 1.0f, 0.82f, 0.32f, 9.0f);
        }
    }
}

typedef struct PierPos {
    float x, y, z_top;
} PierPos;

static void register_pier(PierPos *piers, size_t *count, size_t max_piers,
                          float x, float y, float z_top)
{
    size_t i;
    for (i = 0; i < *count; ++i) {
        if (hypotf(piers[i].x - x, piers[i].y - y) < 2.35f) {
            if (z_top > piers[i].z_top) {
                piers[i].z_top = z_top;
            }
            return;
        }
    }
    if (*count < max_piers) {
        piers[*count] = (PierPos){x, y, z_top};
        (*count)++;
    }
}

static bool rebuild_course_mesh(HdGpuState *st, const NativeLevel *level)
{
    MeshBuilder mb;
    PierPos piers[256];
    size_t pier_count = 0;
    size_t i, j;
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
    floor_z = min_z - 11.5f;

    /* 1. 3D Sunken Classical Courtyard, Coffered Plazas, Causeways & Reflecting Basin */
    mb_add_sunken_courtyard(&mb, min_x, max_x, min_y, max_y, floor_z);

    /* 2. Subdivided 1.0 x 1.0 architectural stone slabs, inlaid chevrons, curbs & ashlar walls */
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

                /* Inlaid Brushed-Brass Speed Chevron on Sloped Ramps */
                if (sloped && (((int)floorf(x) + (int)floorf(y)) & 1) == 0 &&
                    (x1 - x) > 0.8f && (y1 - y) > 0.8f) {
                    float cx = 0.5f * (x + x1);
                    float cy = 0.5f * (y + y1);
                    float dx = -s->slope_x;
                    float dy = -s->slope_y;
                    float dlen = hypotf(dx, dy);
                    if (dlen > 0.001f) {
                        float ux = dx / dlen * 0.25f;
                        float uy = dy / dlen * 0.25f;
                        float px = -uy * 0.90f;
                        float py = ux * 0.90f;
                        Vec3 tip  = {cx + ux, cy + uy, surface_z(s, cx + ux, cy + uy) + 0.016f};
                        Vec3 back = {cx - ux * 0.30f, cy - uy * 0.30f, surface_z(s, cx - ux * 0.30f, cy - uy * 0.30f) + 0.016f};
                        Vec3 lw   = {cx - ux * 0.45f + px, cy - uy * 0.45f + py, surface_z(s, cx - ux * 0.45f + px, cy - uy * 0.45f + py) + 0.012f};
                        Vec3 rw   = {cx - ux * 0.45f - px, cy - uy * 0.45f - py, surface_z(s, cx - ux * 0.45f - px, cy - uy * 0.45f - py) + 0.012f};
                        mb_add_quad(&mb, lw, tip, rw, back, n, 0.0f, 0.0f, 1.0f, 1.0f,
                                    0.92f, 0.72f, 0.28f, 8.0f);
                    }
                }
            }
        }

        mb_add_retaining_wall(&mb, level, i, s, s->x1, s->y0, s->x1, s->y1,  1.0f,  0.0f);
        mb_add_retaining_wall(&mb, level, i, s, s->x0, s->y1, s->x1, s->y1,  0.0f,  1.0f);
        mb_add_retaining_wall(&mb, level, i, s, s->x0, s->y0, s->x0, s->y1, -1.0f,  0.0f);
        mb_add_retaining_wall(&mb, level, i, s, s->x0, s->y0, s->x1, s->y0,  0.0f, -1.0f);

        mb_add_curb_rail(&mb, level, i, s, s->x0, s->y0, s->x1, s->y0,  0.0f, -1.0f);
        mb_add_curb_rail(&mb, level, i, s, s->x0, s->y1, s->x1, s->y1,  0.0f,  1.0f);
        mb_add_curb_rail(&mb, level, i, s, s->x0, s->y0, s->x0, s->y1, -1.0f,  0.0f);
        mb_add_curb_rail(&mb, level, i, s, s->x1, s->y0, s->x1, s->y1,  1.0f,  0.0f);

        /* Register deduplicated corner piers inset slightly under each platform */
        {
            const float inset = 0.62f;
            float cx0 = s->x0 + inset, cx1 = s->x1 - inset;
            float cy0 = s->y0 + inset, cy1 = s->y1 - inset;
            if (cx1 > cx0 + 0.5f && cy1 > cy0 + 0.5f) {
                register_pier(piers, &pier_count, 256, cx0, cy0, surface_z(s, cx0, cy0) - 1.95f);
                register_pier(piers, &pier_count, 256, cx1, cy0, surface_z(s, cx1, cy0) - 1.95f);
                register_pier(piers, &pier_count, 256, cx1, cy1, surface_z(s, cx1, cy1) - 1.95f);
                register_pier(piers, &pier_count, 256, cx0, cy1, surface_z(s, cx0, cy1) - 1.95f);
            }
        }
    }

    /* 3. Emit Monumental Classical Piers & Spanning Under-Deck Stone Arches */
    for (i = 0; i < pier_count; ++i) {
        mb_add_monumental_pier(&mb, piers[i].x, piers[i].y, piers[i].z_top, floor_z, 0.46f);
        for (j = i + 1; j < pier_count; ++j) {
            float dx = fabsf(piers[i].x - piers[j].x);
            float dy = fabsf(piers[i].y - piers[j].y);
            if ((dx < 0.45f && dy > 2.3f && dy < 9.5f) ||
                (dy < 0.45f && dx > 2.3f && dx < 9.5f)) {
                mb_add_stone_arch(&mb,
                                  piers[i].x, piers[i].y, piers[i].z_top,
                                  piers[j].x, piers[j].y, piers[j].z_top,
                                  floor_z, 0.34f);
            }
        }
    }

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

    if (!native_level_height(view->level, view->camera_x, view->camera_y, &ground_z, NULL)) {
        ground_z = marble_pos.z - view->marble_radius;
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
            st->trail_pos[0] = (Vec3){marble_pos.x, marble_pos.y, marble_pos.z - view->marble_radius};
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

    {
        float look_x = view->camera_x + clamp_f(view->marble_velocity.x * 0.09f, -1.5f, 1.5f);
        float look_y = view->camera_y + clamp_f(view->marble_velocity.y * 0.09f, -1.5f, 1.5f);
        float look_z = ground_z;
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
    }

    target = (Vec3){
        st->cam_smooth_x + sinf(view->elapsed * 38.0f) * st->cam_shake,
        st->cam_smooth_y + cosf(view->elapsed * 43.0f) * st->cam_shake,
        st->cam_smooth_z - 0.35f,
    };
    /* Cinematic perspective isometric framing (24 deg FOV at 36m distance) */
    {
        float pullback = 1.0f + clamp_f(speed * 0.012f, 0.0f, 0.10f);
        eye = (Vec3){
            target.x + 21.5f * pullback,
            target.y + 21.5f * pullback,
            target.z + 24.5f * pullback,
        };
    }
    mat4_look_at(view_mat, eye, target, (Vec3){0.0f, 0.0f, 1.0f});
    mat4_perspective_vk(proj_mat, 24.0f * (PI_F / 180.0f),
                        (float)width / fmaxf(1.0f, (float)height), 2.5f, 160.0f);
    mat4_mul(view_proj, proj_mat, view_mat);

    /* Directional sun orthographic shadow matrix centered on camera focus */
    light_dir = (Vec3){-0.38f, 0.48f, 0.790569f};
    {
        Vec3 light_eye = {
            target.x + light_dir.x * 38.0f,
            target.y + light_dir.y * 38.0f,
            target.z + light_dir.z * 38.0f,
        };
        mat4_look_at(light_view, light_eye, target, (Vec3){0.0f, 0.0f, 1.0f});
        mat4_ortho_vk(light_proj, -23.5f, 23.5f, -23.5f, 23.5f, 2.0f, 96.0f);
        mat4_mul(light_vp, light_proj, light_view);
    }

    ui_vert_count = build_hud_vertices(st, view, width, height);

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
        cti.clear_color = (SDL_FColor){0.014f, 0.022f, 0.038f, 1.0f};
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

        memset(&sf_ubo, 0, sizeof(sf_ubo));
        sf_ubo.camera_pos_time[0] = eye.x;
        sf_ubo.camera_pos_time[1] = eye.y;
        sf_ubo.camera_pos_time[2] = eye.z;
        sf_ubo.camera_pos_time[3] = view->elapsed;
        sf_ubo.marble_pos_radius[0] = marble_pos.x;
        sf_ubo.marble_pos_radius[1] = marble_pos.y;
        sf_ubo.marble_pos_radius[2] = marble_pos.z;
        sf_ubo.marble_pos_radius[3] = view->marble_radius;
        sf_ubo.light_dir_speed[0] = light_dir.x;
        sf_ubo.light_dir_speed[1] = light_dir.y;
        sf_ubo.light_dir_speed[2] = light_dir.z;
        sf_ubo.light_dir_speed[3] = speed;
        sf_ubo.goal_pos_radius[0] = view->level->goal.x;
        sf_ubo.goal_pos_radius[1] = view->level->goal.y;
        sf_ubo.goal_pos_radius[2] = view->level->goal.z;
        sf_ubo.goal_pos_radius[3] = view->level->goal_radius;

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
        memcpy(mf_ubo.light_dir_speed, sf_ubo.light_dir_speed, sizeof(mf_ubo.light_dir_speed));
        SDL_PushGPUFragmentUniformData(cmd, 0, &mf_ubo, sizeof(mf_ubo));

        vbind.buffer = st->vb_marble_box;
        ibind.buffer = st->ib_marble_box;
        SDL_BindGPUVertexBuffers(pass, 0, &vbind, 1);
        SDL_BindGPUIndexBuffer(pass, &ibind, SDL_GPU_INDEXELEMENTSIZE_16BIT);
        SDL_DrawGPUIndexedPrimitives(pass, st->marble_box_index_count, 1, 0, 0, 0);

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
