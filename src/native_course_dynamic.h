#ifndef MARBLE_NATIVE_COURSE_DYNAMIC_H
#define MARBLE_NATIVE_COURSE_DYNAMIC_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "native_course.h"

/* The arcade table at $40076e contains 112 globally persistent words. */
enum {
    NATIVE_COURSE_DYNAMIC_WORD_COUNT = 112,
    /* L3 needs a baseline publisher in addition to its 25 object slots. */
    NATIVE_COURSE_DYNAMIC_MAX_OWNERS = 32,
    NATIVE_COURSE_DYNAMIC_TICKS_PER_BODY = 4,
};

typedef enum NativeCourseDynamicActivation {
    NATIVE_COURSE_DYNAMIC_SETUP_OWNER = 0,
    NATIVE_COURSE_DYNAMIC_STREAMED_OWNER = 1,
    /* Spawn during setup and thereafter react only to residency edges. */
    NATIVE_COURSE_DYNAMIC_SETUP_STREAMED_OWNER = 2,
} NativeCourseDynamicActivation;

typedef enum NativeCourseDynamicStepOp {
    NATIVE_COURSE_DYNAMIC_HOLD = 0,
    NATIVE_COURSE_DYNAMIC_TRIGGER_ONCE = 1,
    NATIVE_COURSE_DYNAMIC_ANIMATE = 2,
    NATIVE_COURSE_DYNAMIC_JUMP = 3,
    NATIVE_COURSE_DYNAMIC_DELETE = 4,
} NativeCourseDynamicStepOp;

typedef enum NativeCourseDynamicStepFlag {
    /* Queue the animation's start state once before advancing away from it. */
    NATIVE_COURSE_DYNAMIC_REPEAT_START = UINT8_C(1) << 0,
} NativeCourseDynamicStepFlag;

typedef enum NativeCourseDynamicProgramFlag {
    /* Re-publish the current state after every active object update. */
    NATIVE_COURSE_DYNAMIC_PUBLISH_CURRENT = UINT16_C(1) << 0,
} NativeCourseDynamicProgramFlag;

typedef struct NativeCourseDynamicWordSpan {
    uint16_t first_word;
    uint16_t word_count;
    const uint16_t *words;
} NativeCourseDynamicWordSpan;

typedef struct NativeCourseDynamicStatePatch {
    const NativeCourseDynamicWordSpan *spans;
    size_t span_count;
} NativeCourseDynamicStatePatch;

typedef struct NativeCourseDynamicStep {
    uint8_t op;
    uint8_t flags;
    uint16_t duration_bodies;
    int16_t first_state;
    int16_t last_state;
    uint16_t rate_bodies;
    uint16_t target_step;
} NativeCourseDynamicStep;

typedef struct NativeCourseDynamicProgram {
    uint32_t id;
    uint16_t activation;
    uint16_t initial_state;
    uint16_t flags;
    uint16_t reserved;
    /* Inclusive bounds in the arcade's signed camera-stream sector domain. */
    int16_t stream_min;
    int16_t stream_max;
    int16_t trigger_x;
    int16_t trigger_y;
    uint16_t trigger_width;
    uint16_t trigger_height;
    const NativeCourseDynamicStatePatch *states;
    size_t state_count;
    const NativeCourseDynamicStep *steps;
    size_t step_count;
} NativeCourseDynamicProgram;

/*
 * Native corner indices are 00,10,01,11.  decode_lane records the arcade
 * vertex output lane independently (P00=1, P10=0, P11=3, P01=2).
 */
typedef struct NativeCourseDynamicCornerBinding {
    uint32_t patch_id;
    uint32_t cell_index;
    uint16_t word_index;
    uint8_t corner_index;
    uint8_t decode_lane;
    uint32_t variant_offset;
    uint16_t variant_count;
    uint16_t reserved;
} NativeCourseDynamicCornerBinding;

typedef struct NativeCourseDynamicCornerVariant {
    uint16_t raw_word;
    uint16_t reserved;
    int32_t delta_q;
} NativeCourseDynamicCornerVariant;

typedef struct NativeCourseDynamicSidecar {
    /* Must equal native_course_dynamic_sidecar_hash(this). */
    uint64_t identity;
    uint64_t asset_content_hash;
    uint32_t course_id;
    uint16_t asset_version_major;
    uint16_t asset_version_minor;
    const NativeCourseDynamicProgram *programs;
    size_t program_count;
    const NativeCourseDynamicCornerBinding *bindings;
    size_t binding_count;
    const NativeCourseDynamicCornerVariant *variants;
    size_t variant_count;
} NativeCourseDynamicSidecar;

typedef struct NativeCourseDynamicInput {
    int16_t player_x[2];
    int16_t player_y[2];
    /* Signed camera-stream sector; valid bounds are inclusive at both ends. */
    int16_t stream_position;
    bool player_position_valid[2];
    bool stream_position_valid;
} NativeCourseDynamicInput;

typedef struct NativeCourseDynamicOwnerRuntime {
    uint16_t step_index;
    uint16_t current_state;
    uint16_t pending_state;
    uint16_t applied_state;
    uint32_t step_body_count;
    int16_t animation_next_state;
    int16_t animation_direction;
    bool active;
    bool step_started;
    bool pending_valid;
    bool applied_valid;
    bool stream_resident;
    bool stream_request_valid;
    bool stream_requested;
} NativeCourseDynamicOwnerRuntime;

typedef struct NativeCourseDynamicRuntime {
    /* Pointer is operational only; deterministic identity is sidecar_identity. */
    const NativeCourseDynamicSidecar *sidecar;
    uint64_t sidecar_identity;
    uint16_t words[NATIVE_COURSE_DYNAMIC_WORD_COUNT];
    uint16_t previous_words[NATIVE_COURSE_DYNAMIC_WORD_COUNT];
    NativeCourseDynamicOwnerRuntime owners[NATIVE_COURSE_DYNAMIC_MAX_OWNERS];
    size_t owner_count;
    /*
     * generation counts owner publications.  geometry_epoch advances once per
     * drain only when the final resolved binding geometry changes.  The
     * resolved-layout key is (sidecar_identity, geometry_epoch): changing a
     * sidecar alone does not invent an epoch change.  These global counters,
     * like words, must be carried together across any retaining level setup.
     */
    uint64_t generation;
    uint64_t previous_generation;
    uint64_t geometry_epoch;
    uint64_t previous_geometry_epoch;
    uint64_t body_count;
    uint8_t tick_phase;
    NativeCourseDynamicInput input;
} NativeCourseDynamicRuntime;

/*
 * Owned immutable copy for one transaction. The sidecar pointer addresses
 * validated immutable data only; both word arrays are copied, so overlay lookup
 * never aliases a mutable NativeCourseDynamicRuntime.
 */
typedef struct NativeCourseDynamicSnapshot {
    const NativeCourseDynamicSidecar *sidecar;
    uint64_t sidecar_identity;
    uint64_t generation;
    uint64_t previous_generation;
    uint64_t geometry_epoch;
    uint64_t previous_geometry_epoch;
    uint16_t words[NATIVE_COURSE_DYNAMIC_WORD_COUNT];
    uint16_t previous_words[NATIVE_COURSE_DYNAMIC_WORD_COUNT];
} NativeCourseDynamicSnapshot;

/* Power-on equivalent: the only API that clears the global word table. */
void native_course_dynamic_power_on(NativeCourseDynamicRuntime *runtime);

/*
 * Bind/reset per-race owners while retaining all 112 global words.  Setup
 * owners queue and immediately drain their initial state, matching stage
 * setup; streamed owners remain inactive until their window is entered.
 */
bool native_course_dynamic_setup(
    NativeCourseDynamicRuntime *runtime,
    const NativeCourseAsset *asset,
    const NativeCourseDynamicSidecar *sidecar,
    NativeCourseDynamicInput setup_input);

void native_course_dynamic_set_input(
    NativeCourseDynamicRuntime *runtime, NativeCourseDynamicInput input);

/* Returns true exactly when this 120 Hz tick executed one arcade object body. */
bool native_course_dynamic_tick_120hz(NativeCourseDynamicRuntime *runtime);

/* Explicit residency request, processed after the next prior-patch drain. */
bool native_course_dynamic_stream_owner(
    NativeCourseDynamicRuntime *runtime, size_t owner_index, bool streamed_in);

bool native_course_dynamic_validate_sidecar(
    const NativeCourseDynamicSidecar *sidecar);
/* Full read-only binding check, including every target patch/cell. */
bool native_course_dynamic_sidecar_targets_course(
    const NativeCourseDynamicSidecar *sidecar,
    const NativeCourseAsset *asset);
uint64_t native_course_dynamic_sidecar_hash(
    const NativeCourseDynamicSidecar *sidecar);
uint64_t native_course_dynamic_state_hash(
    const NativeCourseDynamicRuntime *runtime);

/*
 * Current/previous resolved-corner views for physics and moving support.
 * Their generation fields expose the corresponding geometry epochs, not the
 * owner-publication generation.
 */
NativeCourseCornerOverlay native_course_dynamic_overlay_current(
    const NativeCourseDynamicRuntime *runtime);
NativeCourseCornerOverlay native_course_dynamic_overlay_previous(
    const NativeCourseDynamicRuntime *runtime);

/* Failure leaves snapshot untouched. Snapshot overlays borrow only snapshot. */
bool native_course_dynamic_snapshot(
    const NativeCourseDynamicRuntime *runtime,
    NativeCourseDynamicSnapshot *snapshot);
bool native_course_dynamic_snapshot_valid(
    const NativeCourseDynamicSnapshot *snapshot);
NativeCourseCornerOverlay native_course_dynamic_snapshot_overlay_current(
    const NativeCourseDynamicSnapshot *snapshot);
NativeCourseCornerOverlay native_course_dynamic_snapshot_overlay_previous(
    const NativeCourseDynamicSnapshot *snapshot);

#endif
