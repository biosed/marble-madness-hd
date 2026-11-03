#ifndef MARBLE_NATIVE_ARCADE_RESPAWN_H
#define MARBLE_NATIVE_ARCADE_RESPAWN_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * The arcade's respawn target search: FUN_262B2, FUN_2637A and the occupancy test
 * FUN_17CB8, in the 68000's 16-bit arithmetic. Evidence: work/respawn_rule/RULE.md.
 *
 * Dormant. Nothing in the game calls this yet: it needs one owner for the live and
 * saved logical layers, an exact current-overlay ground lookup, a per-body actor
 * snapshot and a validated runtime binding first. Placement looks up the floor
 * before committing the target live layer, so the lookup has no logical-layer
 * input. This module reads no ROM, keeps no state and calls no game, course, render
 * or audio code.
 *
 * Words are position high words, 8 to the cell. The ROM's write of the hit slot to
 * $40046A is not modelled; nothing here reads it.
 */
enum {
    NATIVE_ARCADE_RESPAWN_RECORD_BYTES = 4,
    NATIVE_ARCADE_RESPAWN_MAX_RECORDS = 255,
    NATIVE_ARCADE_RESPAWN_PLAYER_SLOTS = 2,
    NATIVE_ARCADE_RESPAWN_STEELIE_SLOTS = 2,
    NATIVE_ARCADE_RESPAWN_SLINKY_SLOTS = 4,
    /* FUN_2591A's search, and state 4's test of the marble's own position. */
    NATIVE_ARCADE_RESPAWN_SEARCH_RADIUS = 0x180,
    NATIVE_ARCADE_RESPAWN_HOLD_END_RADIUS = 0x70,
};

typedef struct NativeArcadeRespawnBody {
    bool present; /* $18 != 0 */
    int16_t word_x;
    int16_t word_y;
} NativeArcadeRespawnBody;

/* Everything FUN_17CB8 looks at, fixed for the body. "Slinky" and "Steelie" are
 * inferred labels for the pools at $401302 and $4009A4. */
typedef struct NativeArcadeRespawnOccupancy {
    NativeArcadeRespawnBody players[NATIVE_ARCADE_RESPAWN_PLAYER_SLOTS];
    uint8_t player_count; /* $400396 */
    uint8_t self_index;   /* the ROM skips this player only, by pointer */
    NativeArcadeRespawnBody steelies[NATIVE_ARCADE_RESPAWN_STEELIE_SLOTS];
    NativeArcadeRespawnBody slinkies[NATIVE_ARCADE_RESPAWN_SLINKY_SLOTS];
} NativeArcadeRespawnOccupancy;

typedef struct NativeArcadeRespawnQuery {
    int16_t saved_cell_x; /* $32 */
    int16_t saved_cell_y; /* $34 */
    uint8_t saved_layer;  /* $1D, not the live $1B */
} NativeArcadeRespawnQuery;

typedef enum NativeArcadeRespawnSource {
    NATIVE_ARCADE_RESPAWN_NEAREST = 0,
    NATIVE_ARCADE_RESPAWN_FALLBACK = 1,
    /* (0,0) and layer FF. The ROM continues through placement/floor lookup and
     * writes live layer FF; only the downstream consequence is unknown. */
    NATIVE_ARCADE_RESPAWN_TOTAL_FAILURE = 2,
} NativeArcadeRespawnSource;

typedef struct NativeArcadeRespawnTarget {
    NativeArcadeRespawnSource source;
    int record_index; /* -1 on total failure */
    int16_t word_x;   /* $400462 */
    int16_t word_y;   /* $400466 */
    int32_t position_x; /* $0C */
    int32_t position_y; /* $10 */
    uint8_t layer;    /* $400472, then $1B */
} NativeArcadeRespawnTarget;

/*
 * Immutable per-race evidence. identity is FNV-1a over exactly byte_count table
 * bytes. The pointer and C struct representation never participate.
 */
typedef struct NativeArcadeRespawnTable {
    const uint8_t *bytes;
    uint32_t byte_count;
    uint64_t identity;
} NativeArcadeRespawnTable;

/* Audited from the logical 68010 image documented in the source file. */
extern const NativeArcadeRespawnTable native_arcade_respawn_practice;
extern const NativeArcadeRespawnTable native_arcade_respawn_beginner;

/*
 * A table is (cell x, cell y, layer, 0) records in ROM order, ending FF FF FF 00.
 * Stricter than the ROM, which stops at any x of FF: a layer of 0x80 or more could
 * never match the sign-extended saved layer, so it's rejected. All six arcade tables
 * pass. Repeated records are real (Beginner repeats 113,98,12) and are allowed.
 */
bool native_arcade_respawn_table_valid(const uint8_t *table, size_t byte_count);
uint64_t native_arcade_respawn_table_identity(const uint8_t *table,
                                              size_t byte_count);
bool native_arcade_respawn_descriptor_valid(
    const NativeArcadeRespawnTable *table);

/* False on a bad table, query or occupancy, leaving target untouched. Otherwise
 * target always holds an answer, total failure included. */
bool native_arcade_respawn_select(const uint8_t *table, size_t byte_count,
                                  const NativeArcadeRespawnQuery *query,
                                  const NativeArcadeRespawnOccupancy *occupancy,
                                  NativeArcadeRespawnTarget *target);

/* Strict: a distance equal to the radius is free. A malformed occupancy is reported
 * as free, so check it with native_arcade_respawn_occupancy_valid. */
bool native_arcade_respawn_occupied(const NativeArcadeRespawnOccupancy *occupancy,
                                    int16_t word_x, int16_t word_y,
                                    int16_t radius);

bool native_arcade_respawn_occupancy_valid(
    const NativeArcadeRespawnOccupancy *occupancy);

#endif
