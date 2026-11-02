#ifndef MARBLE_HD_RENDERER_H
#define MARBLE_HD_RENDERER_H

#include "nes.h"

#include <SDL3/SDL.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct HdTexture {
    uint64_t key;
    SDL_Texture *texture;
} HdTexture;

typedef struct HdRenderer {
    SDL_Renderer *renderer;
    const char *asset_directory;
    RenderScene *scene;
    HdTexture textures[4096];
    size_t texture_count;
} HdRenderer;

bool hd_renderer_init(HdRenderer *hd, SDL_Renderer *renderer, const char *asset_directory);
bool hd_renderer_draw(HdRenderer *hd, Nes *nes);
void hd_renderer_destroy(HdRenderer *hd);

#endif

