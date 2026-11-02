#include "native_render.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PI_F 3.14159265359f
#define TAU_F 6.28318530718f

enum {
    TEX_SIZE = 128,
    MARBLE_TEX_SIZE = 160,
    MAX_SURFACES = 512,
    TRAIL_CAPACITY = 28,
};

typedef struct View {
    float center_x;
    float center_y;
    float camera_x;
    float camera_y;
    float camera_z;
    float scale;
} View;

typedef struct MarbleLutTexel {
    float nx;
    float ny;
    float nz;
    float diffuse;
    float spec_primary;
    float spec_secondary;
    float fresnel;
    float caustic;
    uint8_t alpha;
} MarbleLutTexel;

typedef struct TrailPoint {
    Vec3 pos;
    float speed;
} TrailPoint;

typedef struct HdContext {
    SDL_Renderer *renderer;
    SDL_Texture *tex_stone;
    SDL_Texture *tex_ice;
    SDL_Texture *tex_rubber;
    SDL_Texture *tex_goal;
    SDL_Texture *tex_bumper;
    SDL_Texture *tex_logo;
    SDL_Texture *tex_marble;
    SDL_Texture *tex_soft_disc;
    int logo_w;
    int logo_h;
    bool lut_ready;
    MarbleLutTexel marble_lut[MARBLE_TEX_SIZE * MARBLE_TEX_SIZE];
    uint32_t marble_pixels[MARBLE_TEX_SIZE * MARBLE_TEX_SIZE];
    TrailPoint trail[TRAIL_CAPACITY];
    size_t trail_count;
    float last_elapsed;
} HdContext;

static HdContext g_hd;

static uint8_t clamp_u8(float v)
{
    if (v <= 0.0f) return 0;
    if (v >= 255.0f) return 255;
    return (uint8_t)(v + 0.5f);
}

static float clamp_f(float v, float lo, float hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

static uint32_t pack_argb(uint8_t a, uint8_t r, uint8_t g, uint8_t b)
{
    return ((uint32_t)a << 24) | ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
}

static SDL_FColor fcolor(Rgb value, float multiplier, float alpha)
{
    SDL_FColor output = {
        clamp_f((float)value.r * multiplier / 255.0f, 0.0f, 1.0f),
        clamp_f((float)value.g * multiplier / 255.0f, 0.0f, 1.0f),
        clamp_f((float)value.b * multiplier / 255.0f, 0.0f, 1.0f),
        clamp_f(alpha, 0.0f, 1.0f),
    };
    return output;
}

static SDL_FPoint project(const View *view, float x, float y, float z)
{
    float dx = x - view->camera_x;
    float dy = y - view->camera_y;
    SDL_FPoint output = {
        view->center_x + (dx - dy) * view->scale,
        view->center_y + (dx + dy) * view->scale * 0.50f -
            (z - view->camera_z) * view->scale * 0.78f,
    };
    return output;
}

static bool draw_quad(SDL_Renderer *renderer, SDL_FPoint a, SDL_FPoint b,
                      SDL_FPoint c, SDL_FPoint d, SDL_FColor ca, SDL_FColor cb,
                      SDL_FColor cc, SDL_FColor cd)
{
    SDL_Vertex vertices[4] = {
        {a, ca, {0.0f, 0.0f}},
        {b, cb, {1.0f, 0.0f}},
        {c, cc, {1.0f, 1.0f}},
        {d, cd, {0.0f, 1.0f}},
    };
    const int indices[6] = {0, 1, 2, 0, 2, 3};
    return SDL_RenderGeometry(renderer, NULL, vertices, 4, indices, 6);
}

static bool draw_textured_quad(SDL_Renderer *renderer, SDL_Texture *tex,
                               SDL_FPoint a, SDL_FPoint b, SDL_FPoint c, SDL_FPoint d,
                               SDL_FColor ca, SDL_FColor cb, SDL_FColor cc, SDL_FColor cd)
{
    SDL_Vertex vertices[4] = {
        {a, ca, {0.0f, 0.0f}},
        {b, cb, {1.0f, 0.0f}},
        {c, cc, {1.0f, 1.0f}},
        {d, cd, {0.0f, 1.0f}},
    };
    const int indices[6] = {0, 1, 2, 0, 2, 3};
    return SDL_RenderGeometry(renderer, tex, vertices, 4, indices, 6);
}

static bool draw_thick_line(SDL_Renderer *renderer, float x0, float y0,
                            float x1, float y1, float thickness,
                            SDL_FColor c0, SDL_FColor c1)
{
    float dx = x1 - x0;
    float dy = y1 - y0;
    float len = sqrtf(dx * dx + dy * dy);
    float nx;
    float ny;
    SDL_FPoint p0, p1, p2, p3;
    if (len < 0.001f) {
        return true;
    }
    nx = -dy / len * (thickness * 0.5f);
    ny = dx / len * (thickness * 0.5f);
    p0 = (SDL_FPoint){x0 + nx, y0 + ny};
    p1 = (SDL_FPoint){x1 + nx, y1 + ny};
    p2 = (SDL_FPoint){x1 - nx, y1 - ny};
    p3 = (SDL_FPoint){x0 - nx, y0 - ny};
    return draw_quad(renderer, p0, p1, p2, p3, c0, c1, c1, c0);
}

static bool draw_ring(SDL_Renderer *renderer, float cx, float cy,
                      float rx, float ry, float thickness,
                      SDL_FColor col)
{
    enum { SEGMENTS = 40 };
    SDL_Vertex vertices[SEGMENTS * 2];
    int indices[SEGMENTS * 6];
    int i;
    float irx = fmaxf(0.0f, rx - thickness);
    float iry = fmaxf(0.0f, ry - thickness * (ry / fmaxf(1.0f, rx)));
    for (i = 0; i < SEGMENTS; ++i) {
        float a = (float)i * TAU_F / (float)SEGMENTS;
        float ca = cosf(a);
        float sa = sinf(a);
        int next = (i + 1) % SEGMENTS;
        vertices[i * 2] = (SDL_Vertex){{cx + ca * rx, cy + sa * ry}, col, {0, 0}};
        vertices[i * 2 + 1] = (SDL_Vertex){{cx + ca * irx, cy + sa * iry}, col, {0, 0}};
        indices[i * 6 + 0] = i * 2;
        indices[i * 6 + 1] = next * 2;
        indices[i * 6 + 2] = next * 2 + 1;
        indices[i * 6 + 3] = i * 2;
        indices[i * 6 + 4] = next * 2 + 1;
        indices[i * 6 + 5] = i * 2 + 1;
    }
    return SDL_RenderGeometry(renderer, NULL, vertices, SEGMENTS * 2,
                              indices, SEGMENTS * 6);
}

static SDL_Texture *load_bmp_asset(SDL_Renderer *renderer, const char *filename,
                                   int *out_w, int *out_h)
{
    static const char *prefixes[] = {
        "assets/hd/",
        "../assets/hd/",
        "/home/biosed/marblemadness/assets/hd/",
    };
    char path[512];
    size_t i;
    for (i = 0; i < sizeof(prefixes) / sizeof(prefixes[0]); ++i) {
        SDL_Surface *surf;
        SDL_Texture *tex;
        snprintf(path, sizeof(path), "%s%s", prefixes[i], filename);
        surf = SDL_LoadBMP(path);
        if (surf == NULL) {
            continue;
        }
        if (out_w != NULL) *out_w = surf->w;
        if (out_h != NULL) *out_h = surf->h;
        tex = SDL_CreateTextureFromSurface(renderer, surf);
        SDL_DestroySurface(surf);
        if (tex != NULL) {
            SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
            SDL_SetTextureScaleMode(tex, SDL_SCALEMODE_LINEAR);
            return tex;
        }
    }
    return NULL;
}

static SDL_Texture *create_procedural_tile_texture(SDL_Renderer *renderer,
                                                   SurfaceMaterial mat)
{
    uint32_t pixels[TEX_SIZE * TEX_SIZE];
    int y, x;
    SDL_Texture *tex;
    for (y = 0; y < TEX_SIZE; ++y) {
        float v = (float)y / (float)(TEX_SIZE - 1);
        for (x = 0; x < TEX_SIZE; ++x) {
            float u = (float)x / (float)(TEX_SIZE - 1);
            float edge = fminf(fminf(u, 1.0f - u), fminf(v, 1.0f - v));
            uint8_t r = 235, g = 235, b = 235;
            if (mat == SURFACE_STONE) {
                if (edge < 0.035f) {
                    r = g = b = 112;
                } else if (edge < 0.08f) {
                    uint8_t bv = (u + v < 1.0f) ? 254 : 210;
                    r = g = b = bv;
                } else {
                    float cx = u - 0.5f;
                    float cy = v - 0.5f;
                    float r2 = cx * cx + cy * cy;
                    float sub = sinf(u * PI_F * 4.0f) * sinf(v * PI_F * 4.0f) * 4.0f;
                    uint8_t val = clamp_u8(238.0f - r2 * 40.0f + sub - (cx + cy) * 14.0f);
                    r = g = b = val;
                }
            } else if (mat == SURFACE_ICE) {
                float s1 = powf(fmaxf(0.0f, sinf((u * 1.4f + v * 0.9f) * PI_F * 3.0f)), 6.0f);
                float s2 = powf(fmaxf(0.0f, cosf((u * 0.8f - v * 1.3f) * PI_F * 5.0f)), 8.0f);
                if (edge < 0.032f) {
                    r = 175; g = 228; b = 255;
                } else if (edge < 0.08f) {
                    r = 242; g = 252; b = 255;
                } else {
                    float base = 222.0f + s1 * 26.0f + s2 * 20.0f;
                    r = clamp_u8(base * 0.94f);
                    g = clamp_u8(base * 0.99f);
                    b = clamp_u8(base * 1.05f);
                }
            } else if (mat == SURFACE_RUBBER) {
                if (edge < 0.036f) {
                    r = g = b = 105;
                } else if (edge < 0.085f) {
                    r = g = b = (u + v < 1.0f) ? 248 : 195;
                } else {
                    float gu = (u - 0.14f) / 0.72f * 3.0f;
                    float gv = (v - 0.14f) / 0.72f * 3.0f;
                    uint8_t val = 228;
                    if (gu >= 0.0f && gu <= 3.0f && gv >= 0.0f && gv <= 3.0f) {
                        float du = (gu - floorf(gu)) - 0.5f;
                        float dv = (gv - floorf(gv)) - 0.5f;
                        float d = hypotf(du, dv);
                        if (d < 0.30f) {
                            float nz = sqrtf(fmaxf(0.0f, 1.0f - (d / 0.30f) * (d / 0.30f)));
                            float nl = (-du * 1.4f - dv * 1.4f + nz) / 1.6f;
                            val = clamp_u8(175.0f + nl * 55.0f);
                        }
                    }
                    r = g = b = val;
                }
            } else {
                int cx = ((int)floorf(u * 2.0f)) & 1;
                int cy = ((int)floorf(v * 2.0f)) & 1;
                if (edge < 0.045f) {
                    r = 255; g = 245; b = 175;
                } else if ((cx ^ cy) == 0) {
                    r = 245; g = 255; b = 250;
                } else {
                    r = 75; g = 145; b = 120;
                }
            }
            pixels[y * TEX_SIZE + x] = pack_argb(255, r, g, b);
        }
    }
    tex = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888,
                            SDL_TEXTUREACCESS_STATIC, TEX_SIZE, TEX_SIZE);
    if (tex != NULL) {
        SDL_UpdateTexture(tex, NULL, pixels, TEX_SIZE * (int)sizeof(uint32_t));
        SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
        SDL_SetTextureScaleMode(tex, SDL_SCALEMODE_LINEAR);
    }
    return tex;
}

static SDL_Texture *create_soft_disc_texture(SDL_Renderer *renderer)
{
    uint32_t pixels[TEX_SIZE * TEX_SIZE];
    int y, x;
    SDL_Texture *tex;
    for (y = 0; y < TEX_SIZE; ++y) {
        float v = ((float)y + 0.5f) / (float)(TEX_SIZE / 2) - 1.0f;
        for (x = 0; x < TEX_SIZE; ++x) {
            float u = ((float)x + 0.5f) / (float)(TEX_SIZE / 2) - 1.0f;
            float r = hypotf(u, v);
            if (r >= 1.0f) {
                pixels[y * TEX_SIZE + x] = 0;
            } else {
                float falloff = expf(-r * r * 3.4f) - expf(-3.4f);
                uint8_t a = clamp_u8(falloff * 255.0f);
                pixels[y * TEX_SIZE + x] = pack_argb(a, 255, 255, 255);
            }
        }
    }
    tex = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888,
                            SDL_TEXTUREACCESS_STATIC, TEX_SIZE, TEX_SIZE);
    if (tex != NULL) {
        SDL_UpdateTexture(tex, NULL, pixels, TEX_SIZE * (int)sizeof(uint32_t));
        SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
        SDL_SetTextureScaleMode(tex, SDL_SCALEMODE_LINEAR);
    }
    return tex;
}

static void init_marble_lut(HdContext *ctx)
{
    int y, x;
    const float lx = -0.42f, ly = -0.48f, lz = 0.77f;
    const float hx1 = -0.28f, hy1 = -0.34f, hz1 = 0.897f;
    const float hx2 = 0.35f, hy2 = 0.25f, hz2 = 0.903f;
    for (y = 0; y < MARBLE_TEX_SIZE; ++y) {
        float v = ((float)y + 0.5f) / ((float)MARBLE_TEX_SIZE * 0.5f) - 1.0f;
        for (x = 0; x < MARBLE_TEX_SIZE; ++x) {
            float u = ((float)x + 0.5f) / ((float)MARBLE_TEX_SIZE * 0.5f) - 1.0f;
            float r = hypotf(u, v);
            MarbleLutTexel *t = &ctx->marble_lut[y * MARBLE_TEX_SIZE + x];
            if (r >= 1.0f) {
                memset(t, 0, sizeof(*t));
                continue;
            }
            t->nx = u;
            t->ny = v;
            t->nz = sqrtf(fmaxf(0.0f, 1.0f - r * r));
            t->diffuse = fmaxf(0.0f, t->nx * lx + t->ny * ly + t->nz * lz);
            t->spec_primary = powf(fmaxf(0.0f, t->nx * hx1 + t->ny * hy1 + t->nz * hz1), 52.0f);
            t->spec_secondary = powf(fmaxf(0.0f, t->nx * hx2 + t->ny * hy2 + t->nz * hz2), 16.0f);
            t->fresnel = powf(1.0f - t->nz, 3.2f);
            t->caustic = powf(fmaxf(0.0f, t->nx * 0.32f + t->ny * 0.42f + (1.0f - t->nz) * 0.55f), 3.0f);
            t->alpha = clamp_u8((1.0f - r) * 64.0f * 255.0f);
        }
    }
    ctx->lut_ready = true;
}

static bool ensure_hd_context(SDL_Renderer *renderer)
{
    if (g_hd.renderer == renderer && g_hd.tex_marble != NULL) {
        return true;
    }
    memset(&g_hd, 0, sizeof(g_hd));
    g_hd.renderer = renderer;
    init_marble_lut(&g_hd);

    g_hd.tex_stone = load_bmp_asset(renderer, "tile_stone.bmp", NULL, NULL);
    if (g_hd.tex_stone == NULL) {
        g_hd.tex_stone = create_procedural_tile_texture(renderer, SURFACE_STONE);
    }
    g_hd.tex_ice = load_bmp_asset(renderer, "tile_ice.bmp", NULL, NULL);
    if (g_hd.tex_ice == NULL) {
        g_hd.tex_ice = create_procedural_tile_texture(renderer, SURFACE_ICE);
    }
    g_hd.tex_rubber = load_bmp_asset(renderer, "tile_rubber.bmp", NULL, NULL);
    if (g_hd.tex_rubber == NULL) {
        g_hd.tex_rubber = create_procedural_tile_texture(renderer, SURFACE_RUBBER);
    }
    g_hd.tex_goal = load_bmp_asset(renderer, "tile_goal.bmp", NULL, NULL);
    if (g_hd.tex_goal == NULL) {
        g_hd.tex_goal = create_procedural_tile_texture(renderer, SURFACE_GOAL);
    }
    g_hd.tex_bumper = load_bmp_asset(renderer, "bumper_dome.bmp", NULL, NULL);
    g_hd.tex_logo = load_bmp_asset(renderer, "logo_marble_madness.bmp",
                                   &g_hd.logo_w, &g_hd.logo_h);
    g_hd.tex_soft_disc = create_soft_disc_texture(renderer);
    g_hd.tex_marble = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888,
                                        SDL_TEXTUREACCESS_STREAMING,
                                        MARBLE_TEX_SIZE, MARBLE_TEX_SIZE);
    if (g_hd.tex_marble == NULL || g_hd.tex_soft_disc == NULL) {
        return false;
    }
    SDL_SetTextureBlendMode(g_hd.tex_marble, SDL_BLENDMODE_BLEND);
    SDL_SetTextureScaleMode(g_hd.tex_marble, SDL_SCALEMODE_LINEAR);
    return true;
}

static void update_marble_texture(HdContext *ctx, const NativeGame *game)
{
    /* Compute 3D rolling rotation from world position along isometric axes */
    float inv_r = 1.0f / fmaxf(0.25f, game->marble_radius);
    float rx = (game->marble_position.x - game->marble_position.y) * inv_r * 0.85f;
    float ry = (game->marble_position.x + game->marble_position.y) * inv_r * 0.85f;
    float cx = cosf(rx), sx = sinf(rx);
    float cy = cosf(ry), sy = sinf(ry);
    int i;

    for (i = 0; i < MARBLE_TEX_SIZE * MARBLE_TEX_SIZE; ++i) {
        const MarbleLutTexel *t = &ctx->marble_lut[i];
        float y1, z1, mx, my, mz;
        float swirl, band, ribbon;
        float base_r, base_g, base_b;
        float light, r, g, b;
        if (t->alpha == 0) {
            ctx->marble_pixels[i] = 0;
            continue;
        }
        /* Rotate normal by Rx then Ry to get rolling object-space coordinates */
        y1 = t->ny * cx - t->nz * sx;
        z1 = t->ny * sx + t->nz * cx;
        mx = t->nx * cy + z1 * sy;
        my = y1;
        mz = -t->nx * sy + z1 * cy;

        /* 3D procedural sapphire & liquid-cyan glass swirl */
        swirl = sinf(mx * 4.2f + 2.2f * sinf(my * 3.5f + mz * 2.5f)) *
                cosf(mz * 3.8f - 1.8f * cosf(mx * 2.8f));
        band = 0.5f + 0.5f * sinf(my * 6.0f + swirl * 2.4f);
        ribbon = powf(fmaxf(0.0f, sinf(mx * 5.0f - my * 4.0f + mz * 3.0f)), 4.0f);

        /* Deep royal cobalt core to electric cyan & pearl white veins */
        base_r = 12.0f + band * 38.0f + ribbon * 135.0f;
        base_g = 72.0f + band * 132.0f + ribbon * 95.0f;
        base_b = 185.0f + band * 65.0f + ribbon * 40.0f;

        light = 0.28f + 0.78f * t->diffuse;
        r = base_r * light + t->caustic * 45.0f + t->fresnel * 95.0f +
            t->spec_secondary * 90.0f + t->spec_primary * 255.0f;
        g = base_g * light + t->caustic * 155.0f + t->fresnel * 205.0f +
            t->spec_secondary * 130.0f + t->spec_primary * 255.0f;
        b = base_b * light + t->caustic * 220.0f + t->fresnel * 255.0f +
            t->spec_secondary * 165.0f + t->spec_primary * 255.0f;

        ctx->marble_pixels[i] = pack_argb(t->alpha, clamp_u8(r), clamp_u8(g), clamp_u8(b));
    }
    SDL_UpdateTexture(ctx->tex_marble, NULL, ctx->marble_pixels,
                      MARBLE_TEX_SIZE * (int)sizeof(uint32_t));
}

static float height_at(const CourseSurface *surface, float x, float y)
{
    return surface->z + surface->slope_x * (x - surface->x0) +
           surface->slope_y * (y - surface->y0);
}

static SDL_Texture *material_texture(SurfaceMaterial mat)
{
    switch (mat) {
    case SURFACE_ICE: return g_hd.tex_ice;
    case SURFACE_RUBBER: return g_hd.tex_rubber;
    case SURFACE_GOAL: return g_hd.tex_goal;
    case SURFACE_STONE:
    default:
        return g_hd.tex_stone;
    }
}

static bool draw_cliff_strip(SDL_Renderer *renderer, const View *view,
                             const CourseSurface *surface,
                             float x0, float y0, float x1, float y1,
                             bool is_x_face, float wall_depth)
{
    float span = is_x_face ? (y1 - y0) : (x1 - x0);
    int steps = (int)ceilf(fmaxf(1.0f, span));
    int s;
    float base_shade = is_x_face ? 0.54f : 0.70f;
    for (s = 0; s < steps; ++s) {
        float t0 = (float)s / (float)steps;
        float t1 = (float)(s + 1) / (float)steps;
        float ax = x0 + (x1 - x0) * t0;
        float ay = y0 + (y1 - y0) * t0;
        float bx = x0 + (x1 - x0) * t1;
        float by = y0 + (y1 - y0) * t1;
        float za = height_at(surface, ax, ay);
        float zb = height_at(surface, bx, by);
        float lip = 0.22f;

        SDL_FPoint p_top_a = project(view, ax, ay, za);
        SDL_FPoint p_top_b = project(view, bx, by, zb);
        SDL_FPoint p_lip_a = project(view, ax, ay, za - lip);
        SDL_FPoint p_lip_b = project(view, bx, by, zb - lip);
        SDL_FPoint p_bot_a = project(view, ax, ay, za - wall_depth);
        SDL_FPoint p_bot_b = project(view, bx, by, zb - wall_depth);

        float alt = (s & 1) ? 0.96f : 1.04f;
        SDL_FColor c_lip = fcolor(surface->color, base_shade * 1.28f * alt, 1.0f);
        SDL_FColor c_mid = fcolor(surface->color, base_shade * 0.88f * alt, 1.0f);
        SDL_FColor c_bot = {0.02f, 0.03f, 0.08f, 0.96f};

        if (!draw_quad(renderer, p_top_a, p_top_b, p_lip_b, p_lip_a,
                       c_lip, c_lip, c_mid, c_mid) ||
            !draw_quad(renderer, p_lip_a, p_lip_b, p_bot_b, p_bot_a,
                       c_mid, c_mid, c_bot, c_bot)) {
            return false;
        }
        /* Subtle vertical architectural rib line */
        SDL_SetRenderDrawColor(renderer,
                               clamp_u8((float)surface->color.r * base_shade * 0.45f),
                               clamp_u8((float)surface->color.g * base_shade * 0.45f),
                               clamp_u8((float)surface->color.b * base_shade * 0.45f), 140);
        SDL_RenderLine(renderer, p_top_a.x, p_top_a.y, p_bot_a.x, p_bot_a.y);
    }
    return true;
}

static bool draw_surface(SDL_Renderer *renderer, const View *view,
                         const CourseSurface *surface, float elapsed)
{
    float pulse = 0.5f + 0.5f * sinf(elapsed * 4.5f);
    float wall_depth = 3.2f;
    SDL_Texture *tex = material_texture(surface->material);

    /* Compute surface normal directional lighting from slope */
    float nx = -surface->slope_x;
    float ny = -surface->slope_y;
    float nz = 1.0f;
    float nlen = sqrtf(nx * nx + ny * ny + nz * nz);
    float ndotl;
    float shade_base;
    float x, y;
    bool has_slope = fabsf(surface->slope_x) > 0.02f || fabsf(surface->slope_y) > 0.02f;

    nx /= nlen;
    ny /= nlen;
    nz /= nlen;
    ndotl = clamp_f(nx * -0.42f + ny * -0.35f + nz * 0.84f, 0.25f, 1.25f);
    shade_base = 0.72f + 0.46f * ndotl;
    if (surface->material == SURFACE_GOAL) {
        shade_base *= (0.95f + 0.16f * pulse);
    }

    /* 1. Extrude front-facing architectural cliff walls (+X and +Y edges) */
    if (!draw_cliff_strip(renderer, view, surface,
                          surface->x1, surface->y0, surface->x1, surface->y1,
                          true, wall_depth) ||
        !draw_cliff_strip(renderer, view, surface,
                          surface->x0, surface->y1, surface->x1, surface->y1,
                          false, wall_depth)) {
        return false;
    }

    /* 2. Subdivide surface into 1.0 x 1.0 world-unit 3D isometric tiles */
    for (y = surface->y0; y < surface->y1 - 0.001f; y += 1.0f) {
        float y1 = fminf(surface->y1, y + 1.0f);
        int iy = (int)floorf(y);
        for (x = surface->x0; x < surface->x1 - 0.001f; x += 1.0f) {
            float x1 = fminf(surface->x1, x + 1.0f);
            int ix = (int)floorf(x);
            float z00 = height_at(surface, x, y);
            float z10 = height_at(surface, x1, y);
            float z11 = height_at(surface, x1, y1);
            float z01 = height_at(surface, x, y1);

            SDL_FPoint p00 = project(view, x, y, z00);
            SDL_FPoint p10 = project(view, x1, y, z10);
            SDL_FPoint p11 = project(view, x1, y1, z11);
            SDL_FPoint p01 = project(view, x, y1, z01);

            /* Subtle alternating arcade tile luminance */
            float checker = ((ix + iy) & 1) ? 0.965f : 1.035f;
            SDL_FColor c_top = fcolor(surface->color, shade_base * checker * 1.05f, 1.0f);
            SDL_FColor c_bot = fcolor(surface->color, shade_base * checker * 0.96f, 1.0f);

            if (!draw_textured_quad(renderer, tex, p00, p10, p11, p01,
                                    c_top, c_top, c_bot, c_bot)) {
                return false;
            }

            /* Downhill speed chevron on sloped ramp tiles */
            if (has_slope && ((ix + iy) & 1) == 0) {
                float cx = 0.5f * (x + x1);
                float cy = 0.5f * (y + y1);
                float dx = -surface->slope_x;
                float dy = -surface->slope_y;
                float dlen = hypotf(dx, dy);
                if (dlen > 0.001f) {
                    float ux = dx / dlen * 0.26f;
                    float uy = dy / dlen * 0.26f;
                    float px = -uy * 0.85f;
                    float py = ux * 0.85f;
                    float tip_x = cx + ux, tip_y = cy + uy;
                    float l_x = cx - ux * 0.5f + px, l_y = cy - uy * 0.5f + py;
                    float r_x = cx - ux * 0.5f - px, r_y = cy - uy * 0.5f - py;
                    SDL_FPoint p_tip = project(view, tip_x, tip_y, height_at(surface, tip_x, tip_y) + 0.02f);
                    SDL_FPoint p_l = project(view, l_x, l_y, height_at(surface, l_x, l_y) + 0.02f);
                    SDL_FPoint p_r = project(view, r_x, r_y, height_at(surface, r_x, r_y) + 0.02f);
                    SDL_FColor chev = {1.0f, 1.0f, 1.0f, 0.36f + 0.18f * pulse};
                    draw_thick_line(renderer, p_l.x, p_l.y, p_tip.x, p_tip.y, 2.2f, chev, chev);
                    draw_thick_line(renderer, p_r.x, p_r.y, p_tip.x, p_tip.y, 2.2f, chev, chev);
                }
            }
        }
    }

    /* 3. Crisp glowing perimeter trim around the entire platform top */
    {
        float z00 = height_at(surface, surface->x0, surface->y0);
        float z10 = height_at(surface, surface->x1, surface->y0);
        float z11 = height_at(surface, surface->x1, surface->y1);
        float z01 = height_at(surface, surface->x0, surface->y1);
        SDL_FPoint p00 = project(view, surface->x0, surface->y0, z00);
        SDL_FPoint p10 = project(view, surface->x1, surface->y0, z10);
        SDL_FPoint p11 = project(view, surface->x1, surface->y1, z11);
        SDL_FPoint p01 = project(view, surface->x0, surface->y1, z01);
        SDL_FColor hi = fcolor(surface->color, 1.45f, 0.85f);
        SDL_FColor lo = fcolor(surface->color, 1.20f, 0.70f);
        draw_thick_line(renderer, p00.x, p00.y, p10.x, p10.y, 2.2f, hi, hi);
        draw_thick_line(renderer, p00.x, p00.y, p01.x, p01.y, 2.2f, hi, hi);
        draw_thick_line(renderer, p10.x, p10.y, p11.x, p11.y, 2.0f, lo, lo);
        draw_thick_line(renderer, p01.x, p01.y, p11.x, p11.y, 2.0f, lo, lo);
    }
    return true;
}

static void sort_surfaces(const NativeLevel *level, size_t *order, size_t count)
{
    size_t i;
    for (i = 0; i < count; ++i) {
        size_t position = i;
        order[i] = i;
        while (position > 0) {
            const CourseSurface *a = &level->surfaces[order[position - 1]];
            const CourseSurface *b = &level->surfaces[order[position]];
            float depth_a = (a->x0 + a->x1 + a->y0 + a->y1) + a->z * 0.05f;
            float depth_b = (b->x0 + b->x1 + b->y0 + b->y1) + b->z * 0.05f;
            size_t temporary;
            if (depth_a <= depth_b) {
                break;
            }
            temporary = order[position - 1];
            order[position - 1] = order[position];
            order[position] = temporary;
            --position;
        }
    }
}

static bool draw_goal_beacon(SDL_Renderer *renderer, const View *view,
                             const NativeGame *game)
{
    Vec3 g = game->level->goal;
    float ground = g.z;
    SDL_FPoint p_ground;
    SDL_FPoint p_top, p_bot, p_left, p_right;
    float rx, ry, pulse, bob;
    native_level_height(game->level, g.x, g.y, &ground, NULL);
    p_ground = project(view, g.x, g.y, ground + 0.04f);
    rx = game->level->goal_radius * view->scale * 1.05f;
    ry = rx * 0.50f;
    pulse = 0.5f + 0.5f * sinf(game->elapsed * 5.0f);

    /* Animated concentric target rings on the goal pad */
    draw_ring(renderer, p_ground.x, p_ground.y, rx * (0.85f + 0.25f * pulse),
              ry * (0.85f + 0.25f * pulse), 3.0f,
              (SDL_FColor){0.40f, 1.0f, 0.78f, 0.75f * (1.0f - 0.5f * pulse)});
    draw_ring(renderer, p_ground.x, p_ground.y, rx * 0.62f, ry * 0.62f, 2.5f,
              (SDL_FColor){1.0f, 0.92f, 0.40f, 0.85f});

    /* Floating 3D holographic crystal above the goal */
    bob = 1.35f + 0.28f * sinf(game->elapsed * 3.6f);
    p_top = project(view, g.x, g.y, ground + bob + 0.65f);
    p_bot = project(view, g.x, g.y, ground + bob - 0.45f);
    p_left = project(view, g.x - 0.35f, g.y + 0.35f, ground + bob + 0.1f);
    p_right = project(view, g.x + 0.35f, g.y - 0.35f, ground + bob + 0.1f);
    draw_quad(renderer, p_top, p_right, p_bot, p_left,
              (SDL_FColor){0.85f, 1.0f, 0.95f, 0.92f},
              (SDL_FColor){0.20f, 0.95f, 0.70f, 0.88f},
              (SDL_FColor){0.10f, 0.65f, 0.55f, 0.88f},
              (SDL_FColor){0.45f, 1.0f, 0.82f, 0.92f});
    return true;
}

static bool draw_course(SDL_Renderer *renderer, const View *view,
                        const NativeGame *game)
{
    size_t order[MAX_SURFACES];
    size_t count = game->level->surface_count;
    size_t i;
    if (count > MAX_SURFACES) {
        count = MAX_SURFACES;
    }
    sort_surfaces(game->level, order, count);
    for (i = 0; i < count; ++i) {
        if (!draw_surface(renderer, view, &game->level->surfaces[order[i]], game->elapsed)) {
            return false;
        }
    }
    return draw_goal_beacon(renderer, view, game);
}

static bool draw_bumpers(SDL_Renderer *renderer, const View *view,
                         const NativeGame *game)
{
    size_t i;
    float pulse = 0.5f + 0.5f * sinf(game->elapsed * 6.0f);
    for (i = 0; i < game->level->bumper_count; ++i) {
        const Bumper *bumper = &game->level->bumpers[i];
        float ground = 0;
        SDL_FPoint p_base, p_dome;
        float rx, ry;
        SDL_FRect dst;
        if (!native_level_height(game->level, bumper->x, bumper->y, &ground, NULL)) {
            continue;
        }
        p_base = project(view, bumper->x, bumper->y, ground + 0.03f);
        p_dome = project(view, bumper->x, bumper->y, ground + bumper->radius * 0.62f);
        rx = bumper->radius * view->scale * 1.12f;
        ry = rx * 0.80f;

        /* Soft contact shadow under bumper */
        dst = (SDL_FRect){p_base.x - rx * 1.25f, p_base.y - ry * 0.75f, rx * 2.5f, ry * 1.5f};
        SDL_SetTextureColorMod(g_hd.tex_soft_disc, 0, 0, 0);
        SDL_SetTextureAlphaMod(g_hd.tex_soft_disc, 150);
        SDL_RenderTexture(renderer, g_hd.tex_soft_disc, NULL, &dst);

        /* Glowing repulsion ring on floor */
        draw_ring(renderer, p_base.x, p_base.y,
                  rx * (1.05f + 0.18f * pulse), ry * (0.55f + 0.10f * pulse),
                  2.2f, fcolor(bumper->color, 1.35f, 0.55f * (1.0f - 0.4f * pulse)));

        /* 3D raytraced bumper dome */
        if (g_hd.tex_bumper != NULL) {
            SDL_FRect dome_rect = {p_dome.x - rx, p_dome.y - ry, rx * 2.0f, ry * 2.0f};
            SDL_SetTextureColorMod(g_hd.tex_bumper,
                                   clamp_u8((float)bumper->color.r * 1.15f),
                                   clamp_u8((float)bumper->color.g * 1.15f),
                                   clamp_u8((float)bumper->color.b * 1.15f));
            SDL_SetTextureAlphaMod(g_hd.tex_bumper, 255);
            SDL_RenderTexture(renderer, g_hd.tex_bumper, NULL, &dome_rect);
        }
    }
    return true;
}

static void update_trail(HdContext *ctx, const NativeGame *game)
{
    float speed = hypotf(game->marble_velocity.x, game->marble_velocity.y);
    if (game->elapsed < ctx->last_elapsed || game->mode == GAME_TITLE) {
        ctx->trail_count = 0;
    }
    ctx->last_elapsed = game->elapsed;
    if (ctx->trail_count == 0 ||
        hypotf(game->marble_position.x - ctx->trail[0].pos.x,
               game->marble_position.y - ctx->trail[0].pos.y) > 0.18f) {
        size_t move_count = ctx->trail_count < TRAIL_CAPACITY - 1
                                ? ctx->trail_count
                                : TRAIL_CAPACITY - 1;
        if (move_count > 0) {
            memmove(&ctx->trail[1], &ctx->trail[0], move_count * sizeof(TrailPoint));
        }
        ctx->trail[0] = (TrailPoint){game->marble_position, speed};
        if (ctx->trail_count < TRAIL_CAPACITY) {
            ++ctx->trail_count;
        }
    }
}

static bool draw_marble(SDL_Renderer *renderer, const View *view,
                        const NativeGame *game)
{
    float ground = game->marble_position.z - game->marble_radius;
    float radius = game->marble_radius * view->scale * 1.06f;
    float height_above_ground;
    float shadow_scale;
    float shadow_alpha;
    SDL_FPoint shadow;
    SDL_FPoint center;
    SDL_FRect shadow_rect, caustic_rect, glow_rect, marble_rect;
    size_t i;

    native_level_height(game->level, game->marble_position.x,
                        game->marble_position.y, &ground, NULL);
    height_above_ground = fmaxf(0.0f, (game->marble_position.z - game->marble_radius) - ground);
    shadow_scale = 1.0f + fminf(1.5f, height_above_ground * 0.25f);
    shadow_alpha = clamp_f(1.0f - height_above_ground * 0.14f, 0.15f, 1.0f);

    shadow = project(view, game->marble_position.x,
                     game->marble_position.y, ground + 0.03f);
    center = project(view, game->marble_position.x,
                     game->marble_position.y, game->marble_position.z);

    /* 1. Velocity motion wake ribbon */
    update_trail(&g_hd, game);
    for (i = 0; i + 1 < g_hd.trail_count; ++i) {
        float t0 = 1.0f - (float)i / (float)g_hd.trail_count;
        float t1 = 1.0f - (float)(i + 1) / (float)g_hd.trail_count;
        SDL_FPoint p0 = project(view, g_hd.trail[i].pos.x, g_hd.trail[i].pos.y,
                                g_hd.trail[i].pos.z - game->marble_radius * 0.25f);
        SDL_FPoint p1 = project(view, g_hd.trail[i + 1].pos.x, g_hd.trail[i + 1].pos.y,
                                g_hd.trail[i + 1].pos.z - game->marble_radius * 0.25f);
        float w = radius * 0.72f * t0;
        SDL_FColor c0 = {0.20f, 0.82f, 1.0f, 0.28f * t0 * t0};
        SDL_FColor c1 = {0.10f, 0.55f, 1.0f, 0.28f * t1 * t1};
        draw_thick_line(renderer, p0.x, p0.y, p1.x, p1.y, w, c0, c1);
    }

    /* 2. Soft Gaussian drop shadow + blue subsurface glass caustic on tile below */
    shadow_rect = (SDL_FRect){
        shadow.x - radius * 1.35f * shadow_scale,
        shadow.y - radius * 0.62f * shadow_scale + radius * 0.12f,
        radius * 2.70f * shadow_scale,
        radius * 1.24f * shadow_scale,
    };
    SDL_SetTextureColorMod(g_hd.tex_soft_disc, 0, 0, 0);
    SDL_SetTextureAlphaMod(g_hd.tex_soft_disc, clamp_u8(215.0f * shadow_alpha));
    SDL_RenderTexture(renderer, g_hd.tex_soft_disc, NULL, &shadow_rect);

    caustic_rect = (SDL_FRect){
        shadow.x - radius * 0.75f,
        shadow.y - radius * 0.35f + radius * 0.14f,
        radius * 1.50f,
        radius * 0.70f,
    };
    SDL_SetTextureColorMod(g_hd.tex_soft_disc, 65, 195, 255);
    SDL_SetTextureAlphaMod(g_hd.tex_soft_disc, clamp_u8(110.0f * shadow_alpha));
    SDL_RenderTexture(renderer, g_hd.tex_soft_disc, NULL, &caustic_rect);

    /* 3. Outer Fresnel bloom around the marble */
    glow_rect = (SDL_FRect){
        center.x - radius * 1.45f,
        center.y - radius * 1.45f,
        radius * 2.90f,
        radius * 2.90f,
    };
    SDL_SetTextureColorMod(g_hd.tex_soft_disc, 45, 165, 255);
    SDL_SetTextureAlphaMod(g_hd.tex_soft_disc, 75);
    SDL_RenderTexture(renderer, g_hd.tex_soft_disc, NULL, &glow_rect);

    /* 4. Real-time raytraced 3D rolling glass/chrome marble sphere */
    update_marble_texture(&g_hd, game);
    marble_rect = (SDL_FRect){
        center.x - radius,
        center.y - radius,
        radius * 2.0f,
        radius * 2.0f,
    };
    return SDL_RenderTexture(renderer, g_hd.tex_marble, NULL, &marble_rect);
}

static bool draw_background(SDL_Renderer *renderer, const View *view,
                            int width, int height, float elapsed)
{
    SDL_FPoint p0 = {0.0f, 0.0f};
    SDL_FPoint p1 = {(float)width, 0.0f};
    SDL_FPoint p2 = {(float)width, (float)height * 0.58f};
    SDL_FPoint p3 = {0.0f, (float)height * 0.58f};
    SDL_FPoint p4 = {(float)width, (float)height};
    SDL_FPoint p5 = {0.0f, (float)height};

    SDL_FColor c_top = {0.012f, 0.020f, 0.058f, 1.0f};
    SDL_FColor c_mid = {0.035f, 0.045f, 0.125f, 1.0f};
    SDL_FColor c_bot = {0.085f, 0.028f, 0.145f, 1.0f};
    int i;
    float grid_z = view->camera_z - 15.0f;
    float base_gx = floorf(view->camera_x / 4.0f) * 4.0f;
    float base_gy = floorf(view->camera_y / 4.0f) * 4.0f;

    if (!draw_quad(renderer, p0, p1, p2, p3, c_top, c_top, c_mid, c_mid) ||
        !draw_quad(renderer, p3, p2, p4, p5, c_mid, c_mid, c_bot, c_bot)) {
        return false;
    }

    /* Ambient nebula glow behind the course */
    if (g_hd.tex_soft_disc != NULL) {
        SDL_FRect neb1 = {width * 0.15f, height * 0.08f, width * 0.70f, height * 0.75f};
        SDL_SetTextureColorMod(g_hd.tex_soft_disc, 35, 95, 220);
        SDL_SetTextureAlphaMod(g_hd.tex_soft_disc, 42);
        SDL_RenderTexture(renderer, g_hd.tex_soft_disc, NULL, &neb1);
    }

    /* Perspective 3D isometric abyss grid far below the course */
    SDL_SetRenderDrawColor(renderer, 55, 115, 215, 34);
    for (i = -12; i <= 12; ++i) {
        float offset = (float)i * 4.0f;
        SDL_FPoint a = project(view, base_gx + offset, base_gy - 48.0f, grid_z);
        SDL_FPoint b = project(view, base_gx + offset, base_gy + 48.0f, grid_z);
        SDL_FPoint c = project(view, base_gx - 48.0f, base_gy + offset, grid_z);
        SDL_FPoint d = project(view, base_gx + 48.0f, base_gy + offset, grid_z);
        SDL_RenderLine(renderer, a.x, a.y, b.x, b.y);
        SDL_RenderLine(renderer, c.x, c.y, d.x, d.y);
    }

    /* Twinkling multi-layered starfield */
    for (i = 0; i < 110; ++i) {
        float sx = (float)((i * 977 + 43) % (width > 0 ? width : 1));
        float sy = (float)((i * 613 + 19) % (height > 0 ? height : 1));
        float twinkle = 0.55f + 0.45f * sinf(elapsed * 2.5f + (float)i * 1.7f);
        uint8_t alpha = clamp_u8(140.0f * twinkle);
        SDL_SetRenderDrawColor(renderer, 180, 215, 255, alpha);
        if ((i % 7) == 0) {
            SDL_FRect star = {sx - 1.5f, sy - 1.5f, 3.0f, 3.0f};
            SDL_RenderFillRect(renderer, &star);
        } else {
            SDL_RenderPoint(renderer, sx, sy);
        }
    }
    return true;
}

/*
 * Crisp 5x7 geometric vector block font rendered with anti-aliased quads,
 * drop shadows, and top-to-bottom metallic gradient.
 */
static const uint8_t *glyph_rows(char c)
{
    static const uint8_t G_SPACE[7] = {0, 0, 0, 0, 0, 0, 0};
    static const uint8_t G_DASH[7]  = {0, 0, 0, 14, 0, 0, 0};
    static const uint8_t G_DOT[7]   = {0, 0, 0, 0, 0, 6, 6};
    static const uint8_t G_COLON[7] = {0, 6, 6, 0, 6, 6, 0};
    static const uint8_t G_SLASH[7] = {1, 2, 4, 4, 8, 16, 0};
    static const uint8_t G_BANG[7]  = {4, 4, 4, 4, 4, 0, 4};
    static const uint8_t G_PCT[7]   = {25, 26, 4, 4, 8, 11, 19};
    static const uint8_t G_DIGITS[10][7] = {
        {14, 17, 19, 21, 25, 17, 14}, /* 0 */
        {4, 12, 4, 4, 4, 4, 14},      /* 1 */
        {14, 17, 1, 6, 8, 16, 31},    /* 2 */
        {30, 1, 1, 14, 1, 1, 30},     /* 3 */
        {2, 6, 10, 18, 31, 2, 2},     /* 4 */
        {31, 16, 30, 1, 1, 17, 14},   /* 5 */
        {14, 16, 30, 17, 17, 17, 14}, /* 6 */
        {31, 1, 2, 4, 8, 8, 8},       /* 7 */
        {14, 17, 17, 14, 17, 17, 14}, /* 8 */
        {14, 17, 17, 15, 1, 1, 14},   /* 9 */
    };
    static const uint8_t G_ALPHA[26][7] = {
        {14, 17, 17, 31, 17, 17, 17}, /* A */
        {30, 17, 17, 30, 17, 17, 30}, /* B */
        {14, 17, 16, 16, 16, 17, 14}, /* C */
        {30, 17, 17, 17, 17, 17, 30}, /* D */
        {31, 16, 16, 30, 16, 16, 31}, /* E */
        {31, 16, 16, 30, 16, 16, 16}, /* F */
        {14, 17, 16, 23, 17, 17, 14}, /* G */
        {17, 17, 17, 31, 17, 17, 17}, /* H */
        {14, 4, 4, 4, 4, 4, 14},      /* I */
        {7, 2, 2, 2, 2, 18, 12},      /* J */
        {17, 18, 20, 24, 20, 18, 17}, /* K */
        {16, 16, 16, 16, 16, 16, 31}, /* L */
        {17, 27, 21, 21, 17, 17, 17}, /* M */
        {17, 25, 21, 19, 17, 17, 17}, /* N */
        {14, 17, 17, 17, 17, 17, 14}, /* O */
        {30, 17, 17, 30, 16, 16, 16}, /* P */
        {14, 17, 17, 17, 21, 18, 13}, /* Q */
        {30, 17, 17, 30, 20, 18, 17}, /* R */
        {15, 16, 16, 14, 1, 1, 30},   /* S */
        {31, 4, 4, 4, 4, 4, 4},       /* T */
        {17, 17, 17, 17, 17, 17, 14}, /* U */
        {17, 17, 17, 17, 17, 10, 4},  /* V */
        {17, 17, 17, 21, 21, 27, 17}, /* W */
        {17, 17, 10, 4, 10, 17, 17},  /* X */
        {17, 17, 10, 4, 4, 4, 4},     /* Y */
        {31, 1, 2, 4, 8, 16, 31},     /* Z */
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

static void draw_hd_text(SDL_Renderer *renderer, float x, float y,
                         float pixel_size, const char *text,
                         Rgb top_rgb, Rgb bot_rgb, float alpha)
{
    size_t i;
    float advance = pixel_size * 6.0f;
    for (i = 0; text[i] != '\0'; ++i) {
        const uint8_t *rows = glyph_rows(text[i]);
        float cx = x + (float)i * advance;
        int r, c;
        for (r = 0; r < 7; ++r) {
            uint8_t bits = rows[r];
            float t = (float)r / 6.0f;
            uint8_t cr = clamp_u8((float)top_rgb.r * (1.0f - t) + (float)bot_rgb.r * t);
            uint8_t cg = clamp_u8((float)top_rgb.g * (1.0f - t) + (float)bot_rgb.g * t);
            uint8_t cb = clamp_u8((float)top_rgb.b * (1.0f - t) + (float)bot_rgb.b * t);
            if (bits == 0) continue;
            for (c = 0; c < 5; ++c) {
                if ((bits & (1u << (4 - c))) != 0) {
                    SDL_FRect sh = {
                        cx + (float)c * pixel_size + pixel_size * 0.45f,
                        y + (float)r * pixel_size + pixel_size * 0.55f,
                        pixel_size * 1.04f,
                        pixel_size * 1.04f,
                    };
                    SDL_FRect fg = {
                        cx + (float)c * pixel_size,
                        y + (float)r * pixel_size,
                        pixel_size * 1.04f,
                        pixel_size * 1.04f,
                    };
                    SDL_SetRenderDrawColor(renderer, 0, 4, 18, clamp_u8(190.0f * alpha));
                    SDL_RenderFillRect(renderer, &sh);
                    SDL_SetRenderDrawColor(renderer, cr, cg, cb, clamp_u8(255.0f * alpha));
                    SDL_RenderFillRect(renderer, &fg);
                }
            }
        }
    }
}

static float measure_hd_text(const char *text, float pixel_size)
{
    size_t len = strlen(text);
    if (len == 0) return 0.0f;
    return (float)len * pixel_size * 6.0f - pixel_size;
}

static void draw_hud_panel(SDL_Renderer *renderer, float x, float y,
                           float w, float h, Rgb border_rgb, float alpha)
{
    SDL_FPoint p0 = {x, y};
    SDL_FPoint p1 = {x + w, y};
    SDL_FPoint p2 = {x + w, y + h};
    SDL_FPoint p3 = {x, y + h};
    SDL_FColor bg_top = {0.025f, 0.045f, 0.125f, 0.84f * alpha};
    SDL_FColor bg_bot = {0.010f, 0.018f, 0.055f, 0.90f * alpha};
    SDL_FColor border = fcolor(border_rgb, 1.15f, 0.85f * alpha);

    draw_quad(renderer, p0, p1, p2, p3, bg_top, bg_top, bg_bot, bg_bot);
    draw_thick_line(renderer, x, y, x + w, y, 2.0f, border, border);
    draw_thick_line(renderer, x, y + h, x + w, y + h, 1.5f, border, border);
    draw_thick_line(renderer, x, y, x, y + h, 1.8f, border, border);
    draw_thick_line(renderer, x + w, y, x + w, y + h, 1.8f, border, border);
}

static bool draw_ui(SDL_Renderer *renderer, const NativeGame *game,
                    int width, int height)
{
    char text[128];
    float pulse = 0.5f + 0.5f * sinf(game->elapsed * 5.0f);
    Rgb cyan_top = {195, 245, 255};
    Rgb cyan_bot = {65, 175, 255};
    Rgb gold_top = {255, 250, 190};
    Rgb gold_bot = {245, 175, 45};
    Rgb white_top = {255, 255, 255};
    Rgb white_bot = {185, 215, 245};

    /* Top Broadcast HUD Bar (Always visible so gameplay & previews look sleek) */
    {
        float margin = 20.0f;
        float panel_h = 62.0f;
        float left_w = 340.0f;
        float center_w = 240.0f;
        float right_w = 300.0f;
        float center_x = (float)width * 0.5f - center_w * 0.5f;
        float right_x = (float)width - margin - right_w;
        float progress = 0.0f;
        float speed = hypotf(game->marble_velocity.x, game->marble_velocity.y);
        float time_ratio = clamp_f(game->time_remaining / fmaxf(1.0f, game->level->time_limit), 0.0f, 1.0f);
        Rgb timer_top = time_ratio < 0.22f ? (Rgb){255, 180, 180} : gold_top;
        Rgb timer_bot = time_ratio < 0.22f ? (Rgb){255, 55, 75} : gold_bot;

        if (game->level->surface_count > 1) {
            progress = clamp_f((float)game->current_surface /
                                   (float)(game->level->surface_count - 1),
                               0.0f, 1.0f);
        }

        /* Left Card: Course Title + Progress Bar */
        draw_hud_panel(renderer, margin, margin, left_w, panel_h, (Rgb){75, 195, 255}, 1.0f);
        draw_hd_text(renderer, margin + 16.0f, margin + 12.0f, 2.5f,
                     game->level->name, cyan_top, cyan_bot, 1.0f);
        snprintf(text, sizeof(text), "COURSE %3d%%", (int)(progress * 100.0f + 0.5f));
        draw_hd_text(renderer, margin + 16.0f, margin + 39.0f, 1.7f,
                     text, white_top, white_bot, 0.90f);
        {
            SDL_FRect bar_bg = {margin + 150.0f, margin + 41.0f, 172.0f, 9.0f};
            SDL_FRect bar_fg = {margin + 150.0f, margin + 41.0f, 172.0f * progress, 9.0f};
            SDL_SetRenderDrawColor(renderer, 15, 35, 75, 220);
            SDL_RenderFillRect(renderer, &bar_bg);
            SDL_SetRenderDrawColor(renderer, 75, 225, 255, 245);
            SDL_RenderFillRect(renderer, &bar_fg);
        }

        /* Center Card: Giant Arcade Timer */
        draw_hud_panel(renderer, center_x, margin, center_w, panel_h,
                       time_ratio < 0.22f ? (Rgb){255, 75, 95} : (Rgb){255, 205, 75}, 1.0f);
        draw_hd_text(renderer, center_x + 18.0f, margin + 14.0f, 2.0f,
                     "TIME", white_top, white_bot, 0.85f);
        snprintf(text, sizeof(text), "%05.1f", game->time_remaining);
        draw_hd_text(renderer, center_x + 88.0f, margin + 10.0f, 3.4f,
                     text, timer_top, timer_bot, 1.0f);
        {
            SDL_FRect t_bg = {center_x + 18.0f, margin + 46.0f, center_w - 36.0f, 7.0f};
            SDL_FRect t_fg = {center_x + 18.0f, margin + 46.0f, (center_w - 36.0f) * time_ratio, 7.0f};
            SDL_SetRenderDrawColor(renderer, 25, 25, 45, 220);
            SDL_RenderFillRect(renderer, &t_bg);
            SDL_SetRenderDrawColor(renderer, timer_bot.r, timer_bot.g, timer_bot.b, 245);
            SDL_RenderFillRect(renderer, &t_fg);
        }

        /* Right Card: Velocity & Falls */
        draw_hud_panel(renderer, right_x, margin, right_w, panel_h, (Rgb){110, 235, 190}, 1.0f);
        snprintf(text, sizeof(text), "SPEED %4.1f", speed);
        draw_hd_text(renderer, right_x + 16.0f, margin + 12.0f, 2.1f,
                     text, (Rgb){195, 255, 225}, (Rgb){65, 215, 155}, 1.0f);
        snprintf(text, sizeof(text), "FALLS %u", game->falls);
        draw_hd_text(renderer, right_x + 185.0f, margin + 12.0f, 2.1f,
                     text, gold_top, gold_bot, 1.0f);
        {
            float sp_ratio = clamp_f(speed / 16.0f, 0.0f, 1.0f);
            SDL_FRect s_bg = {right_x + 16.0f, margin + 41.0f, right_w - 32.0f, 9.0f};
            SDL_FRect s_fg = {right_x + 16.0f, margin + 41.0f, (right_w - 32.0f) * sp_ratio, 9.0f};
            SDL_SetRenderDrawColor(renderer, 15, 45, 45, 220);
            SDL_RenderFillRect(renderer, &s_bg);
            SDL_SetRenderDrawColor(renderer, 85, 245, 185, 245);
            SDL_RenderFillRect(renderer, &s_fg);
        }
    }

    if (game->mode == GAME_TITLE) {
        float banner_w = 560.0f;
        float banner_h = 118.0f;
        float bx = (float)width * 0.5f - banner_w * 0.5f;
        float by = (float)height * 0.72f;
        if (g_hd.tex_logo != NULL && g_hd.logo_w > 0 && g_hd.logo_h > 0) {
            float logo_scale = fminf((float)width * 0.68f / (float)g_hd.logo_w, 0.72f);
            float lw = (float)g_hd.logo_w * logo_scale;
            float lh = (float)g_hd.logo_h * logo_scale;
            float bob = sinf(game->elapsed * 2.5f) * 6.0f;
            SDL_FRect dst = {(float)width * 0.5f - lw * 0.5f,
                             (float)height * 0.14f + bob, lw, lh};
            SDL_RenderTexture(renderer, g_hd.tex_logo, NULL, &dst);
        } else {
            const char *t_str = "MARBLE MADNESS HD";
            float tw = measure_hd_text(t_str, 5.0f);
            draw_hd_text(renderer, (float)width * 0.5f - tw * 0.5f,
                         (float)height * 0.20f, 5.0f, t_str, cyan_top, cyan_bot, 1.0f);
        }
        draw_hud_panel(renderer, bx, by, banner_w, banner_h, (Rgb){95, 215, 255}, 0.95f);
        {
            const char *p1 = "PRESS ENTER OR SPACE TO ROLL";
            const char *p2 = "KEYS 1-6 SELECT COURSE   ARROWS/WASD STEER";
            float w1 = measure_hd_text(p1, 2.8f);
            float w2 = measure_hd_text(p2, 1.9f);
            draw_hd_text(renderer, (float)width * 0.5f - w1 * 0.5f,
                         by + 24.0f, 2.8f, p1, gold_top, gold_bot, 0.85f + 0.15f * pulse);
            draw_hd_text(renderer, (float)width * 0.5f - w2 * 0.5f,
                         by + 72.0f, 1.9f, p2, white_top, white_bot, 0.90f);
        }
    } else if (game->mode == GAME_FINISHED || game->mode == GAME_TIME_UP) {
        float modal_w = 620.0f;
        float modal_h = 130.0f;
        float mx = (float)width * 0.5f - modal_w * 0.5f;
        float my = (float)height * 0.42f;
        bool won = (game->mode == GAME_FINISHED);
        draw_hud_panel(renderer, mx, my, modal_w, modal_h,
                       won ? (Rgb){95, 255, 185} : (Rgb){255, 95, 110}, 0.96f);
        if (won) {
            snprintf(text, sizeof(text), "COURSE COMPLETE!  %05.2f SEC", game->finish_time);
        } else {
            snprintf(text, sizeof(text), "TIME UP!  TRY AGAIN");
        }
        {
            float tw = measure_hd_text(text, 3.2f);
            const char *sub = "PRESS ENTER TO RACE AGAIN   KEYS 1-6 CHANGE COURSE";
            float sw = measure_hd_text(sub, 1.9f);
            draw_hd_text(renderer, (float)width * 0.5f - tw * 0.5f,
                         my + 26.0f, 3.2f, text, gold_top, gold_bot, 1.0f);
            draw_hd_text(renderer, (float)width * 0.5f - sw * 0.5f,
                         my + 82.0f, 1.9f, sub, white_top, white_bot, 0.92f);
        }
    } else {
        /* Subtle bottom control strip */
        const char *footer = "ARROWS/WASD ROLL    1-6 COURSE    R RESTART    ESC QUIT";
        float fw = measure_hd_text(footer, 1.7f);
        draw_hd_text(renderer, (float)width * 0.5f - fw * 0.5f,
                     (float)height - 26.0f, 1.7f, footer, white_top, white_bot, 0.65f);
    }
    return true;
}

bool native_render_frame(SDL_Renderer *renderer, const NativeGame *game)
{
    int width;
    int height;
    float camera_z = 0;
    View view;
    if (!SDL_GetRenderOutputSize(renderer, &width, &height)) {
        return false;
    }
    if (!ensure_hd_context(renderer)) {
        return false;
    }
    if (!native_level_height(game->level, game->camera_x, game->camera_y,
                             &camera_z, NULL)) {
        camera_z = game->marble_position.z - game->marble_radius;
    }
    view = (View){
        (float)width * 0.5f,
        (float)height * 0.56f,
        game->camera_x,
        game->camera_y,
        camera_z,
        fmaxf(20.0f, fminf((float)width / 43.0f, (float)height / 25.0f)),
    };
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    return draw_background(renderer, &view, width, height, game->elapsed) &&
           draw_course(renderer, &view, game) &&
           draw_bumpers(renderer, &view, game) &&
           draw_marble(renderer, &view, game) &&
           draw_ui(renderer, game, width, height) &&
           SDL_RenderPresent(renderer);
}
