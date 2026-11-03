#ifndef MARBLE_NATIVE_ARCADE_PROGRESS_H
#define MARBLE_NATIVE_ARCADE_PROGRESS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * The player's logical course progress fields from the arcade object record:
 * live layer $1B, saved layer $1D, last-safe cells $32/$34 and saved Z $2A.
 *
 * Dormant and self-contained. Nothing in NativeGame calls this module. It
 * owns no course geometry, floor lookup, actor pool, respawn, finish effect or
 * Wand state, and it reads no ROM.
 */
typedef struct NativeArcadeProgress {
    uint8_t live_layer;
    uint8_t saved_layer;
    int16_t saved_cell_x;
    int16_t saved_cell_y;
    int32_t saved_z_q16;
} NativeArcadeProgress;

enum {
    NATIVE_ARCADE_REGION_RECORD_BYTES = 6,
    NATIVE_ARCADE_REGION_MAX_RECORDS = 255,
    NATIVE_ARCADE_REGION_FINISH_LAYER = 0xFF,
};

typedef enum NativeArcadeRegionEvent {
    NATIVE_ARCADE_REGION_EVENT_NONE = 0,
    NATIVE_ARCADE_REGION_EVENT_LAYER_CHANGED,
    NATIVE_ARCADE_REGION_EVENT_FINISH,
} NativeArcadeRegionEvent;

typedef struct NativeArcadeRegionResult {
    NativeArcadeRegionEvent event;
    int record_index; /* -1 if no line was left. */
    uint8_t old_layer;
    uint8_t new_layer;
} NativeArcadeRegionResult;

/*
 * Immutable per-race evidence. identity is FNV-1a over exactly byte_count raw
 * table bytes; pointers and struct padding never participate.
 */
typedef struct NativeArcadeRegionTable {
    const uint8_t *bytes;
    size_t byte_count;
    uint64_t identity;
} NativeArcadeRegionTable;

/* Audited from the logical 68010 image documented in the source file. */
extern const NativeArcadeRegionTable native_arcade_region_practice;
extern const NativeArcadeRegionTable native_arcade_region_beginner;

void native_arcade_progress_power_on(NativeArcadeProgress *progress);

/* FUN_259B4: a race setup writes live layer zero and preserves the saved quartet. */
void native_arcade_progress_setup(NativeArcadeProgress *progress);

/* FUN_2591A's layer commit. Floor lookup and all placement effects are out of scope. */
void native_arcade_progress_place(NativeArcadeProgress *progress,
                                  uint8_t layer);

/*
 * FUN_253BC. Returns true only when the quartet was replaced: player state is
 * 0, 1, 5 or 7 and raw support byte $36 is zero. Signed Q19-to-cell conversion
 * is an explicit arithmetic shift, including for negative positions.
 */
bool native_arcade_progress_save_if_safe(NativeArcadeProgress *progress,
                                         uint8_t player_state,
                                         uint8_t support,
                                         int32_t x_q19,
                                         int32_t y_q19,
                                         int32_t z_q16);

bool native_arcade_region_table_valid(const uint8_t *bytes,
                                      size_t byte_count);
uint64_t native_arcade_region_table_identity(const uint8_t *bytes,
                                             size_t byte_count);
bool native_arcade_region_descriptor_valid(
    const NativeArcadeRegionTable *table);

/*
 * Pure evaluation of FUN_1365C's first matching cell-line departure. A valid
 * no-match is true with record_index -1. Invalid input/table is false and
 * leaves result untouched. There is deliberately no grounded/support input:
 * airborne departures use the same rule. The returned old/new layers are raw
 * bytes; a later production integration owns committing new_layer.
 */
bool native_arcade_region_departure(
    const NativeArcadeRegionTable *table,
    uint8_t live_layer,
    int16_t body_start_cell_x,
    int16_t body_start_cell_y,
    int16_t current_cell_x,
    int16_t current_cell_y,
    NativeArcadeRegionResult *result);

#endif
