#include "hd_renderer.h"

#include <SDL3_image/SDL_image.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const uint32_t hd_colors[64] = {
    0xff545454, 0xff001e74, 0xff081090, 0xff300088, 0xff440064, 0xff5c0030,
    0xff540400, 0xff3c1800, 0xff202a00, 0xff083a00, 0xff004000, 0xff003c00,
    0xff00323c, 0xff000000, 0xff000000, 0xff000000, 0xff989698, 0xff084cc4,
    0xff3032ec, 0xff5c1ee4, 0xff8814b0, 0xffa01464, 0xff982220, 0xff783c00,
    0xff545a00, 0xff287200, 0xff087c00, 0xff007628, 0xff006678, 0xff000000,
    0xff000000, 0xff000000, 0xffeceeec, 0xff4c9aec, 0xff787cec, 0xffb062ec,
    0xffe454ec, 0xffec58b4, 0xffec6a64, 0xffd48820, 0xffa0aa00, 0xff74c400,
    0xff4cd020, 0xff38cc6c, 0xff38b4cc, 0xff3c3c3c, 0xff000000, 0xff000000,
    0xffeceeec, 0xffa8ccec, 0xffbcbcec, 0xffd4b2ec, 0xffecaee4, 0xffecb4d0,
    0xffecc4b0, 0xffe4d4a0, 0xffccd884, 0xffb4e490, 0xffa8e4a0, 0xffa0e4b8,
    0xffa0d6e4, 0xffa0a2a0, 0xff000000, 0xff000000,
};

static SDL_Texture *find_texture(HdRenderer *hd, uint64_t key)
{
    size_t i;
    for (i = 0; i < hd->texture_count; ++i) {
        if (hd->textures[i].key == key) {
            return hd->textures[i].texture;
        }
    }
    return NULL;
}

static SDL_Texture *load_replacement(HdRenderer *hd, uint64_t key)
{
    char path[1024];
    FILE *file;
    SDL_Texture *texture;
    if (hd->asset_directory == NULL) {
        return NULL;
    }
    if (snprintf(path, sizeof(path), "%s/%016llx.png", hd->asset_directory,
                 (unsigned long long)key) >= (int)sizeof(path)) {
        return NULL;
    }
    file = fopen(path, "rb");
    if (file == NULL) {
        return NULL;
    }
    fclose(file);
    texture = IMG_LoadTexture(hd->renderer, path);
    if (texture != NULL) {
        SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_LINEAR);
    }
    return texture;
}

static SDL_Texture *make_reference_texture(HdRenderer *hd, const Nes *nes,
                                           uint8_t pattern_index,
                                           const ScenePalette *palette,
                                           bool sprite, unsigned height)
{
    uint32_t pixels[8 * 16];
    unsigned row;
    uint16_t pattern_address;
    SDL_Texture *texture;

    if (sprite && height == 16) {
        pattern_address = (uint16_t)((pattern_index & 1) * 0x1000 +
                                     (pattern_index & 0xfe) * 16);
    } else {
        pattern_address = (uint16_t)(((sprite ? (nes->ppu.ctrl & 0x08) :
                                                (nes->ppu.ctrl & 0x10)) != 0
                                          ? 0x1000
                                          : 0) +
                                     (uint16_t)pattern_index * 16);
    }
    for (row = 0; row < height; ++row) {
        unsigned tile_row = row;
        uint16_t tile_address = pattern_address;
        uint8_t low;
        uint8_t high;
        unsigned column;
        if (height == 16 && row >= 8) {
            tile_address += 16;
            tile_row -= 8;
        }
        low = nes->chr[(tile_address + tile_row) & 0x1fff];
        high = nes->chr[(tile_address + tile_row + 8) & 0x1fff];
        for (column = 0; column < 8; ++column) {
            unsigned bit = 7 - column;
            unsigned color = ((low >> bit) & 1) | (((high >> bit) & 1) << 1);
            pixels[row * 8 + column] =
                color == 0 ? 0 : hd_colors[palette->nes_color[color] & 0x3f];
        }
    }
    texture = SDL_CreateTexture(hd->renderer, SDL_PIXELFORMAT_ARGB8888,
                                SDL_TEXTUREACCESS_STATIC, 8, (int)height);
    if (texture == NULL ||
        !SDL_UpdateTexture(texture, NULL, pixels, 8 * (int)sizeof(uint32_t))) {
        SDL_DestroyTexture(texture);
        return NULL;
    }
    SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
    SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_NEAREST);
    return texture;
}

static SDL_Texture *get_texture(HdRenderer *hd, const Nes *nes, uint64_t key,
                                uint8_t pattern_index, const ScenePalette *palette,
                                bool sprite, unsigned height)
{
    SDL_Texture *texture = find_texture(hd, key);
    if (texture != NULL) {
        return texture;
    }
    if (hd->texture_count >= sizeof(hd->textures) / sizeof(hd->textures[0])) {
        SDL_SetError("HD texture cache is full");
        return NULL;
    }
    texture = load_replacement(hd, key);
    if (texture == NULL) {
        texture = make_reference_texture(hd, nes, pattern_index, palette, sprite, height);
    }
    if (texture == NULL) {
        return NULL;
    }
    hd->textures[hd->texture_count].key = key;
    hd->textures[hd->texture_count].texture = texture;
    ++hd->texture_count;
    return texture;
}

bool hd_renderer_init(HdRenderer *hd, SDL_Renderer *renderer, const char *asset_directory)
{
    memset(hd, 0, sizeof(*hd));
    hd->renderer = renderer;
    hd->asset_directory = asset_directory;
    hd->scene = malloc(sizeof(*hd->scene));
    if (hd->scene == NULL) {
        SDL_SetError("out of memory for HD scene");
        return false;
    }
    return true;
}

static bool draw_sprite(HdRenderer *hd, Nes *nes, const SceneSprite *sprite)
{
    SDL_Texture *texture;
    SDL_FRect destination;
    SDL_FlipMode flip = SDL_FLIP_NONE;
    if (sprite->y >= NES_HEIGHT || sprite->x >= NES_WIDTH) {
        return true;
    }
    texture = get_texture(hd, nes, sprite->asset_key, sprite->pattern_index,
                          &sprite->palette, true, sprite->height);
    if (texture == NULL) {
        return false;
    }
    destination.x = sprite->x;
    destination.y = sprite->y;
    destination.w = sprite->width;
    destination.h = sprite->height;
    if (sprite->flip_x) flip = (SDL_FlipMode)(flip | SDL_FLIP_HORIZONTAL);
    if (sprite->flip_y) flip = (SDL_FlipMode)(flip | SDL_FLIP_VERTICAL);
    return SDL_RenderTextureRotated(hd->renderer, texture, NULL, &destination, 0.0, NULL, flip);
}

bool hd_renderer_draw(HdRenderer *hd, Nes *nes)
{
    size_t i;
    uint8_t universal;
    nes_capture_scene(nes, hd->scene);
    universal = nes->palette[0] & 0x3f;
    if (!SDL_SetRenderDrawColor(hd->renderer,
                                (uint8_t)(hd_colors[universal] >> 16),
                                (uint8_t)(hd_colors[universal] >> 8),
                                (uint8_t)hd_colors[universal], 255) ||
        !SDL_RenderClear(hd->renderer)) {
        return false;
    }

    /* Lower OAM indices win, so draw in reverse order. */
    for (i = hd->scene->sprite_count; i-- > 0;) {
        if (hd->scene->sprites[i].behind_background &&
            !draw_sprite(hd, nes, &hd->scene->sprites[i])) {
            return false;
        }
    }
    for (i = 0; i < hd->scene->tile_count; ++i) {
        const SceneTile *tile = &hd->scene->tiles[i];
        SDL_Texture *texture = get_texture(hd, nes, tile->asset_key,
                                           tile->pattern_index, &tile->palette,
                                           false, 8);
        SDL_FRect destination = {(float)tile->x, (float)tile->y, 8.0f, 8.0f};
        if (texture == NULL || !SDL_RenderTexture(hd->renderer, texture, NULL, &destination)) {
            return false;
        }
    }
    for (i = hd->scene->sprite_count; i-- > 0;) {
        if (!hd->scene->sprites[i].behind_background &&
            !draw_sprite(hd, nes, &hd->scene->sprites[i])) {
            return false;
        }
    }
    return true;
}

void hd_renderer_destroy(HdRenderer *hd)
{
    size_t i;
    for (i = 0; i < hd->texture_count; ++i) {
        SDL_DestroyTexture(hd->textures[i].texture);
    }
    free(hd->scene);
    memset(hd, 0, sizeof(*hd));
}

