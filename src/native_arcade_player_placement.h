#ifndef MARBLE_NATIVE_ARCADE_PLAYER_PLACEMENT_H
#define MARBLE_NATIVE_ARCADE_PLAYER_PLACEMENT_H

#include "native_arcade_occupancy.h"
#include "native_arcade_player_lifecycle.h"
#include "native_arcade_runtime.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * Dormant value owner for exact player placement mode 4 and its state-4
 * hold. It reads no ROM and calls no game, renderer or audio code. Placement
 * is split around FUN_13966: prepare owns every proved prefix field, and
 * finalize invokes a separately owned layer-side-effect callback before it
 * can publish the cue/$5A/state-4/$D2 tail.
 */
enum {
    NATIVE_ARCADE_PLAYER_ORIENTATION_SAMPLES = 8,
    NATIVE_ARCADE_PLAYER_PLACEMENT_CUE_SPECIAL = 0x3C,
    NATIVE_ARCADE_PLAYER_PLACEMENT_CUE_ORDINARY = 0x3D,
    NATIVE_ARCADE_PLAYER_PLACEMENT_HOLD_ORDINARY = 48,
    NATIVE_ARCADE_PLAYER_PLACEMENT_HOLD_SPECIAL = 24,
    /* A bound Practice/Beginner graph currently needs fewer than 48 ranges. */
    NATIVE_ARCADE_PLAYER_PLACEMENT_AUTHORITY_RANGES = 64,
};

/* Raw player fields reset by FUN_25B40, projection history at +$1E and the
 * wrapping placement counter at +$D2. The low word of the current packed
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

typedef struct NativeArcadePlayerPlacementPreparedView {
    const NativeArcadeBody *body;
    const NativeArcadePlayerLifecycle *lifecycle;
    const NativeArcadeProgress *progress;
    const NativeArcadePlayerPlacementState *state;
    const NativeArcadeRespawnTarget *target;
    uint8_t transition;
    bool target_valid;
    bool requires_layer_side_effect;
    uint8_t runtime_race;
    uint64_t runtime_identity;
    uint64_t tables_identity;
} NativeArcadePlayerPlacementPreparedView;

/*
 * The callback runs synchronously on caller-owned transaction scratch. The
 * prepared view is read-only placement state plus sealed runtime race/table
 * evidence after projection refresh and before cue/$5A/state-4/$D2. Returning
 * false vetoes publication. Any external scratch changes are the caller's
 * transaction responsibility.
 */
typedef bool (*NativeArcadePlayerPlacementLayerSideEffect)(
    void *context,
    const NativeArcadePlayerPlacementPreparedView *prepared);

/*
 * Checked, sealed pending plan. Members are exposed for stack allocation and
 * independent audit, but callers must treat every underscore member as
 * private. Semantic value mutation invalidates the seal; operational pointers
 * are revalidated against the one-time certified authority graph, stored
 * binding identities and fresh snapshot.
 */
typedef struct NativeArcadePlayerPlacementPlan {
    uint64_t _seal;
    uint32_t _schema;
    uint8_t _operation;
    uint8_t _transition;
    bool _bound;
    bool _pending;
    bool _requires_layer_side_effect;
    bool _target_valid;
    bool _busy;
    uint8_t _runtime_race;
    uint8_t _authority_range_count;
    int16_t _scroll_axis;
    const NativeCourseAsset *_course;
    const NativeArcadeRuntime *_runtime;
    const NativeCourseDynamicRuntime *_dynamic_runtime;
    const NativeArcadeRespawnTable *_respawn_table;
    NativeArcadeBody *_body_slot;
    NativeArcadePlayerLifecycle *_lifecycle_slot;
    NativeArcadeProgress *_progress_slot;
    NativeArcadePlayerPlacementState *_placement_state_slot;
    const NativeArcadeOccupancySnapshot *_occupancy_slot;
    NativeArcadePlayerPlacementResult *_result_slot;
    void *_layer_context_slot;
    size_t _layer_context_size;
    const struct NativeArcadePlayerPlacementPlan *_certified_plan_slot;
    const NativeArcadeBody *_certified_body_slot;
    const NativeArcadePlayerLifecycle *_certified_lifecycle_slot;
    const NativeArcadeProgress *_certified_progress_slot;
    const NativeArcadePlayerPlacementState *_certified_placement_state_slot;
    const NativeArcadeOccupancySnapshot *_certified_occupancy_slot;
    const NativeArcadePlayerPlacementResult *_certified_result_slot;
    const void *_certified_layer_context_slot;
    size_t _certified_layer_context_size;
    uint32_t _course_id;
    uint16_t _course_version_major;
    uint16_t _course_version_minor;
    uint64_t _course_content_hash;
    uint64_t _runtime_identity;
    uint64_t _dynamic_identity;
    uint64_t _tables_identity;
    uint64_t _respawn_identity;
    uint32_t _respawn_byte_count;
    const void *_authority_pointers[
        NATIVE_ARCADE_PLAYER_PLACEMENT_AUTHORITY_RANGES];
    size_t _authority_sizes[
        NATIVE_ARCADE_PLAYER_PLACEMENT_AUTHORITY_RANGES];
    NativeCourseDynamicSnapshot _snapshot;
    NativeArcadeBody _before_body;
    NativeArcadePlayerLifecycle _before_lifecycle;
    NativeArcadeProgress _before_progress;
    NativeArcadePlayerPlacementState _before_state;
    NativeArcadeBody _prepared_body;
    NativeArcadePlayerLifecycle _prepared_lifecycle;
    NativeArcadeProgress _prepared_progress;
    NativeArcadePlayerPlacementState _prepared_state;
    NativeArcadeRespawnTarget _target;
} NativeArcadePlayerPlacementPlan;

void native_arcade_player_placement_state_init(
    NativeArcadePlayerPlacementState *state);
void native_arcade_player_placement_plan_init(
    NativeArcadePlayerPlacementPlan *plan);

/*
 * One-time immutable-authority certification for a player-owned plan slot.
 * Validation covers the complete course/runtime/table/dynamic pointer graph
 * and proves every retained descriptor/backing range disjoint from plan and
 * every fixed public player/result/occupancy/callback-scratch slot. All fixed
 * slots are mutually disjoint as well. Failure leaves plan, slots and all
 * authorities unchanged. A valid idle capability may be rebound; a pending,
 * busy, stale or forged capability may not. The bound plan is reused across
 * prepare/finalize bodies; successful finalization consumes only the pending
 * operation, not this authority capability.
 */
bool native_arcade_player_placement_plan_bind(
    NativeArcadePlayerPlacementPlan *plan,
    const NativeCourseAsset *course,
    const NativeArcadeRuntime *runtime,
    const NativeCourseDynamicRuntime *dynamic_runtime,
    NativeArcadeBody *body_slot,
    NativeArcadePlayerLifecycle *lifecycle_slot,
    NativeArcadeProgress *progress_slot,
    NativeArcadePlayerPlacementState *placement_state_slot,
    const NativeArcadeOccupancySnapshot *occupancy_slot,
    NativeArcadePlayerPlacementResult *result_slot,
    void *layer_context_slot,
    size_t layer_context_size);

/* Placement/retry targets are rechecked against this bound table. */
bool native_arcade_player_placement_result_valid(
    const NativeArcadeRespawnTable *table,
    const NativeArcadePlayerPlacementResult *result);

/* Exact table record identity, including bounds, word/position/layer fields. */
bool native_arcade_player_placement_target_matches_table(
    const NativeArcadeRespawnTable *table,
    const NativeArcadeRespawnTarget *target);

/* False for a malformed, consumed, busy or externally modified plan. */
bool native_arcade_player_placement_plan_view(
    const NativeArcadePlayerPlacementPlan *plan,
    NativeArcadePlayerPlacementPreparedView *view);

/*
 * FUN_25BAE mode-4 prefix through projection refresh. Runtime validation is
 * The supplied authority tuple must equal plan_bind's certified tuple. The
 * canonical respawn table and current snapshot are derived internally from
 * that binding. Failure leaves every public input and plan unchanged.
 */
bool native_arcade_player_place_mode4_prepare(
    const NativeArcadeBody *body,
    const NativeArcadePlayerLifecycle *lifecycle,
    const NativeArcadeProgress *progress,
    const NativeArcadePlayerPlacementState *state,
    const NativeCourseAsset *course,
    const NativeArcadeRuntime *runtime,
    const NativeCourseDynamicRuntime *dynamic_runtime,
    const NativeArcadeOccupancySnapshot *occupancy,
    int16_t scroll_axis,
    NativeArcadePlayerPlacementPlan *plan);

/*
 * One state-4 player body. HOLDING/RELEASED plans need no callback. An occupied
 * zero-body retry prepares mode 4 and requires the same callback boundary as
 * initial placement; it cannot publish its tail through another API.
 */
bool native_arcade_player_placement_hold_prepare(
    const NativeArcadeBody *body,
    const NativeArcadePlayerLifecycle *lifecycle,
    const NativeArcadeProgress *progress,
    const NativeArcadePlayerPlacementState *state,
    const NativeCourseAsset *course,
    const NativeArcadeRuntime *runtime,
    const NativeCourseDynamicRuntime *dynamic_runtime,
    const NativeArcadeOccupancySnapshot *occupancy,
    int16_t scroll_axis,
    NativeArcadePlayerPlacementPlan *plan);

/*
 * Revalidates the sealed plan, unchanged disjoint public storage, runtime and a
 * fresh field-equal dynamic snapshot. Placement/retry requires a non-NULL
 * callback; hold/release rejects one. No body/progress/state/result value is
 * published until the callback has returned true and the exact tail validates.
 * Success consumes the plan.
 */
bool native_arcade_player_placement_finalize(
    NativeArcadePlayerPlacementPlan *plan,
    NativeArcadeBody *body,
    NativeArcadePlayerLifecycle *lifecycle,
    NativeArcadeProgress *progress,
    NativeArcadePlayerPlacementState *state,
    NativeArcadePlayerPlacementLayerSideEffect layer_side_effect,
    void *layer_side_effect_context,
    NativeArcadePlayerPlacementResult *result);

#endif
