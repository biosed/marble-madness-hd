#ifndef MARBLE_NATIVE_ARCADE_PLAYER_BODY_TRANSACTION_H
#define MARBLE_NATIVE_ARCADE_PLAYER_BODY_TRANSACTION_H

#include "arcade_physics.h"
#include "native_arcade_barrier.h"
#include "native_arcade_progress.h"
#include "native_arcade_runtime.h"
#include "native_course_dynamic.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * Dormant fixed-point owner for the proved terrain span of one player body.
 * It is deliberately absent from NATIVE_OBJECTS.  The caller still owns
 * input/capping before this span and the physical-barrier, contact, object and
 * early-removal stages exposed by the synchronous callback seam.
 */
enum {
    NATIVE_ARCADE_PLAYER_GRID_CACHE_WORDS = 16,
};

typedef enum NativeArcadePlayerGridCacheWord {
    NATIVE_ARCADE_GRID_NW_P10 = 0,
    NATIVE_ARCADE_GRID_N_P00 = 1,
    NATIVE_ARCADE_GRID_HERE_P01 = 2,
    NATIVE_ARCADE_GRID_W_P11 = 3,
    NATIVE_ARCADE_GRID_N_P10 = 4,
    NATIVE_ARCADE_GRID_NE_P00 = 5,
    NATIVE_ARCADE_GRID_E_P01 = 6,
    NATIVE_ARCADE_GRID_HERE_P11 = 7,
    NATIVE_ARCADE_GRID_HERE_P10 = 8,
    NATIVE_ARCADE_GRID_E_P00 = 9,
    NATIVE_ARCADE_GRID_SE_P01 = 10,
    NATIVE_ARCADE_GRID_S_P11 = 11,
    NATIVE_ARCADE_GRID_W_P10 = 12,
    NATIVE_ARCADE_GRID_HERE_P00 = 13,
    NATIVE_ARCADE_GRID_S_P01 = 14,
    NATIVE_ARCADE_GRID_SW_P11 = 15,
} NativeArcadePlayerGridCacheWord;

typedef struct NativeArcadePlayerGridScratch {
    int16_t x_word;
    int16_t y_word;
    int16_t z_word;
    int16_t cell_a;
    int16_t cell_b;
    int16_t previous_cell_a;
    int16_t previous_cell_b;
    uint8_t fraction_a;
    uint8_t fraction_b;
    uint8_t triangle;
    bool valid;
    uint32_t sample_count;
    uint32_t cache_reload_count;
    int16_t cache[NATIVE_ARCADE_PLAYER_GRID_CACHE_WORDS];
} NativeArcadePlayerGridScratch;

/*
 * FUN_1C676 clears flags/corner bits on every classification but does not
 * clear these eight height words.  Active entries are replaced with absolute
 * heights and then every entry has the current Z word subtracted.  Keeping
 * the full structure between bodies is therefore required even where a flag
 * or bit is currently inactive.
 */
typedef struct NativeArcadePlayerTerrainMemory {
    uint8_t edge_flag[4];
    int16_t edge_height[4];
    uint8_t corner_bits;
    int16_t corner_height[4];
} NativeArcadePlayerTerrainMemory;

typedef struct NativeArcadePlayerBodyState {
    NativeArcadeBarrierBody body;
    ArcadeSupportMemory support;
    NativeArcadeProgress progress;
    NativeArcadePlayerTerrainMemory terrain;
    int32_t grounded_z;
} NativeArcadePlayerBodyState;

typedef enum NativeArcadePlayerExternalHalt {
    NATIVE_ARCADE_PLAYER_EXTERNAL_CONTINUE = 0,
    NATIVE_ARCADE_PLAYER_EXTERNAL_REMOVED,
    NATIVE_ARCADE_PLAYER_EXTERNAL_FINISHED,
} NativeArcadePlayerExternalHalt;

/*
 * Borrowed only for one synchronous callback.  Callers must not retain it.
 * The snapshot is an owned copy local to the transaction, never the mutable
 * dynamic runtime itself.
 */
typedef struct NativeArcadePlayerBodySampler {
    const NativeCourseAsset *course;
    const NativeCourseDynamicSnapshot *snapshot;
    uint32_t course_id;
    uint16_t course_version_major;
    uint16_t course_version_minor;
    uint64_t course_content_hash;
    uint64_t dynamic_identity;
} NativeArcadePlayerBodySampler;

typedef struct NativeArcadePlayerBodyExternalScratch {
    NativeArcadeBarrierBody body;
    NativeArcadePlayerGridScratch grid;
    uint8_t halt;
    bool stage_complete;
} NativeArcadePlayerBodyExternalScratch;

/*
 * Grid-only FUN_1BAB2 boundary for an independently owned contact/object
 * stage.  It changes sampled words/fractions/triangle and conditionally the
 * cache, but never terrain flags or height memory.
 */
bool native_arcade_player_body_external_resample(
    const NativeArcadePlayerBodySampler *sampler,
    NativeArcadePlayerBodyExternalScratch *scratch);

typedef bool (*NativeArcadePlayerBodyExternalStage)(
    void *context,
    const NativeArcadePlayerBodySampler *sampler,
    NativeArcadePlayerBodyExternalScratch *scratch);

typedef enum NativeArcadePlayerBodyStatus {
    NATIVE_ARCADE_PLAYER_BODY_OK = 0,
    NATIVE_ARCADE_PLAYER_BODY_INVALID_ARGUMENT,
    NATIVE_ARCADE_PLAYER_BODY_STORAGE_OVERLAP,
    NATIVE_ARCADE_PLAYER_BODY_INVALID_RUNTIME,
    NATIVE_ARCADE_PLAYER_BODY_INVALID_STATE,
    NATIVE_ARCADE_PLAYER_BODY_UNRESOLVED_TERRAIN,
    NATIVE_ARCADE_PLAYER_BODY_CALLBACK_VETO,
    NATIVE_ARCADE_PLAYER_BODY_CALLBACK_INVALID,
    NATIVE_ARCADE_PLAYER_BODY_EXTERNAL_HOLD,
    NATIVE_ARCADE_PLAYER_BODY_FINISH_HOLD,
    NATIVE_ARCADE_PLAYER_BODY_STALE_SNAPSHOT,
} NativeArcadePlayerBodyStatus;

typedef struct NativeArcadePlayerBodyResult {
    NativeArcadePlayerBodyState state;
    NativeArcadePlayerGridScratch grid;
    NativeArcadeRegionResult region;
    ArcadeSupportBodyResult support_result;
    bool confinement_applied;
    uint8_t terrain_restore_axes;
    uint8_t post_restore_resamples;
    bool retained_terrain_provenance;
} NativeArcadePlayerBodyResult;

/*
 * One copy-on-write body.  Success is the only path that writes result.
 * context/context_size describe caller-owned transaction scratch and must be
 * disjoint from every module input/output/binding object.  The callback must
 * set stage_complete and leave halt == CONTINUE; removal/finish are explicit
 * enclosing-transaction HOLDs and publish nothing here.
 */
NativeArcadePlayerBodyStatus native_arcade_player_body_transaction(
    const NativeArcadePlayerBodyState *input,
    const NativeCourseAsset *course,
    const NativeArcadeRuntime *runtime,
    const NativeCourseDynamicRuntime *dynamic_runtime,
    NativeArcadePlayerBodyExternalStage external_stage,
    void *context,
    size_t context_size,
    NativeArcadePlayerBodyResult *result);

#endif
