#ifndef MARBLE_NATIVE_ARCADE_PLAYER_PLACEMENT_H
#define MARBLE_NATIVE_ARCADE_PLAYER_PLACEMENT_H

#include "native_arcade_occupancy.h"
#include "native_arcade_player_lifecycle.h"
#include "native_arcade_progress.h"
#include "native_course.h"

#include <stdbool.h>
#include <stdint.h>

/*
 * Dormant value owner for exact player placement mode 4 and its state-4
 * hold.  It reads no ROM and calls no game, renderer or audio code.  Both
 * entry points work on local copies and publish every value and result only
 * after the complete transition validates.
 */
enum {
    NATIVE_ARCADE_PLAYER_ORIENTATION_SAMPLES = 8,
    NATIVE_ARCADE_PLAYER_PLACEMENT_CUE_SPECIAL = 0x3C,
    NATIVE_ARCADE_PLAYER_PLACEMENT_CUE_ORDINARY = 0x3D,
    NATIVE_ARCADE_PLAYER_PLACEMENT_HOLD_ORDINARY = 48,
    NATIVE_ARCADE_PLAYER_PLACEMENT_HOLD_SPECIAL = 24,
};

/* Raw player fields reset by FUN_25B40, projection history at +$1E and the
 * wrapping placement counter at +$D2.  The low word of the current packed
 * projection remains NativeArcadePlayerLifecycle.fatal_selector_20. */
typedef struct NativeArcadePlayerPlacementState {
    int16_t projection_cross_1e;
    uint8_t orientation_ca;
    int16_t orientation_74[NATIVE_ARCADE_PLAYER_ORIENTATION_SAMPLES];
    int16_t orientation_84[NATIVE_ARCADE_PLAYER_ORIENTATION_SAMPLES];
    int16_t orientation_94[NATIVE_ARCADE_PLAYER_ORIENTATION_SAMPLES];
    uint16_t placement_counter_d2;
} NativeArcadePlayerPlacementState;

typedef enum NativeArcadePlayerPlacementTransition {
    NATIVE_ARCADE_PLAYER_PLACEMENT_INVALID = 0,
    NATIVE_ARCADE_PLAYER_PLACEMENT_PLACED,
    NATIVE_ARCADE_PLAYER_PLACEMENT_HOLDING,
    NATIVE_ARCADE_PLAYER_PLACEMENT_RELEASED,
    NATIVE_ARCADE_PLAYER_PLACEMENT_RETRIED,
    NATIVE_ARCADE_PLAYER_PLACEMENT_TRANSITION_COUNT,
} NativeArcadePlayerPlacementTransition;

typedef struct NativeArcadePlayerPlacementResult {
    uint8_t transition;
    uint8_t cue; /* raw sound command for PLACED/RETRIED, otherwise zero */
    uint8_t hold_bodies_remaining;
    bool target_valid;
    NativeArcadeRespawnTarget target;
} NativeArcadePlayerPlacementResult;

void native_arcade_player_placement_state_init(
    NativeArcadePlayerPlacementState *state);

bool native_arcade_player_placement_result_valid(
    const NativeArcadePlayerPlacementResult *result);

/*
 * FUN_25BAE mode 4 including FUN_2591A.  A selector TOTAL_FAILURE is a
 * successful decoded placement at (0,0,0), live layer FF.  A malformed
 * binding, occupancy or current floor is an infrastructure failure and leaves
 * body, lifecycle, progress, placement state and result byte-identical.
 *
 * The current overlay may be NULL only for an intentionally immutable course.
 * scroll_axis is the signed playfield/camera word consumed by FUN_1B9CC.
 */
bool native_arcade_player_place_mode4(
    NativeArcadeBody *body,
    NativeArcadePlayerLifecycle *lifecycle,
    NativeArcadeProgress *progress,
    NativeArcadePlayerPlacementState *state,
    const NativeCourseAsset *course,
    const NativeCourseCornerOverlay *current_overlay,
    const NativeArcadeRespawnTable *respawn_table,
    const NativeArcadeOccupancySnapshot *occupancy,
    int16_t scroll_axis,
    NativeArcadePlayerPlacementResult *result);

/*
 * One state-4 player body.  The raw 0x64/0x65 selector expands to the exact
 * 48/24-body hold.  At zero, a fresh occupancy snapshot tests the current
 * location with radius 0x70.  A free location releases to state 0; an occupied
 * one synchronously reruns mode 4 with the same saved progress quartet.
 */
bool native_arcade_player_placement_hold_body(
    NativeArcadeBody *body,
    NativeArcadePlayerLifecycle *lifecycle,
    NativeArcadeProgress *progress,
    NativeArcadePlayerPlacementState *state,
    const NativeCourseAsset *course,
    const NativeCourseCornerOverlay *current_overlay,
    const NativeArcadeRespawnTable *respawn_table,
    const NativeArcadeOccupancySnapshot *occupancy,
    int16_t scroll_axis,
    NativeArcadePlayerPlacementResult *result);

#endif
