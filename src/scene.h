#ifndef MARBLE_SCENE_H
#define MARBLE_SCENE_H

#include <stddef.h>
#include <stdint.h>

/*
 * Renderer-neutral display list. The PPU compatibility backend fills this
 * today. Decompiled game systems can later emit named world entities into the
 * same structure, allowing an HD/3D renderer to replace the NES presentation
 * without changing timing, collision, or game rules.
 */

enum {
    SCENE_MAX_TILES = 1200,
    SCENE_MAX_SPRITES = 64,
};

typedef struct ScenePalette {
    uint8_t nes_color[4];
} ScenePalette;

typedef struct SceneTile {
    uint64_t asset_key;
    int16_t x;
    int16_t y;
    uint8_t pattern_index;
    uint8_t palette_index;
    ScenePalette palette;
} SceneTile;

typedef struct SceneSprite {
    uint64_t asset_key;
    int16_t x;
    int16_t y;
    uint8_t pattern_index;
    uint8_t palette_index;
    uint8_t width;
    uint8_t height;
    uint8_t flip_x;
    uint8_t flip_y;
    uint8_t behind_background;
    uint8_t oam_index;
    ScenePalette palette;
} SceneSprite;

typedef struct RenderScene {
    uint64_t frame_number;
    int native_width;
    int native_height;
    size_t tile_count;
    size_t sprite_count;
    SceneTile tiles[SCENE_MAX_TILES];
    SceneSprite sprites[SCENE_MAX_SPRITES];
} RenderScene;

#endif

