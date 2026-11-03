#include "native_arcade_player_placement.h"

#include <limits.h>
#include <stddef.h>
#include <string.h>

enum {
    RAW_HOLD_ORDINARY = 0x64,
    RAW_HOLD_SPECIAL = 0x65,
    PLAN_OPERATION_MODE4 = 1,
    PLAN_OPERATION_HOLD = 2,
};

#define PLACEMENT_PLAN_SCHEMA UINT32_C(0x504C0002)

static const int16_t reset_orientation_74[
    NATIVE_ARCADE_PLAYER_ORIENTATION_SAMPLES] = {
    4096, 4096, 0, -4096, -8192, -4096, 0, 8192,
};
static const int16_t reset_orientation_84[
    NATIVE_ARCADE_PLAYER_ORIENTATION_SAMPLES] = {
    4096, -4096, -8192, -4096, 0, 4096, 8192, 0,
};

static int16_t signed_high_word(int32_t value)
{
    uint16_t bits = (uint16_t)((uint32_t)value >> 16);
    return bits <= (uint16_t)INT16_MAX
               ? (int16_t)bits
               : (int16_t)((int32_t)bits - INT32_C(0x10000));
}

static int16_t signed_word(uint16_t bits)
{
    return bits <= (uint16_t)INT16_MAX
               ? (int16_t)bits
               : (int16_t)((int32_t)bits - INT32_C(0x10000));
}

static int32_t arithmetic_half(int32_t value)
{
    if (value >= 0) return value / 2;
    return -((-value + 1) / 2);
}

static uint32_t packed_projection(int16_t cross, int16_t progress)
{
    return (uint32_t)(uint16_t)cross << 16 |
           (uint32_t)(uint16_t)progress;
}

static void unpack_projection(uint32_t packed,
                              int16_t *cross,
                              int16_t *progress)
{
    *cross = signed_word((uint16_t)(packed >> 16));
    *progress = signed_word((uint16_t)packed);
}

static bool body_equal(const NativeArcadeBody *left,
                       const NativeArcadeBody *right)
{
    return left->velocity_x == right->velocity_x &&
           left->velocity_y == right->velocity_y &&
           left->velocity_z == right->velocity_z &&
           left->x == right->x && left->y == right->y &&
           left->z == right->z && left->previous_x == right->previous_x &&
           left->previous_y == right->previous_y &&
           left->previous_z == right->previous_z &&
           left->last_ground_z == right->last_ground_z &&
           left->active == right->active && left->index == right->index &&
           left->state == right->state && left->layer == right->layer &&
           left->support == right->support &&
           left->counter_56 == right->counter_56 &&
           left->counter_57 == right->counter_57 &&
           left->surface_tag == right->surface_tag;
}

static bool lifecycle_equal(const NativeArcadePlayerLifecycle *left,
                            const NativeArcadePlayerLifecycle *right)
{
    return left->fatal_selector_20 == right->fatal_selector_20 &&
           left->hold_22 == right->hold_22 &&
           left->hold_26 == right->hold_26 &&
           left->animation == right->animation &&
           left->animation_cursor == right->animation_cursor &&
           left->animation_tick == right->animation_tick &&
           left->animation_rate == right->animation_rate &&
           left->recovery_active == right->recovery_active;
}

static bool progress_equal(const NativeArcadeProgress *left,
                           const NativeArcadeProgress *right)
{
    return left->live_layer == right->live_layer &&
           left->saved_layer == right->saved_layer &&
           left->saved_cell_x == right->saved_cell_x &&
           left->saved_cell_y == right->saved_cell_y &&
           left->saved_z_q16 == right->saved_z_q16;
}

static bool placement_state_equal(
    const NativeArcadePlayerPlacementState *left,
    const NativeArcadePlayerPlacementState *right)
{
    size_t index;
    if (left->projection_cross_1e != right->projection_cross_1e ||
        left->orientation_ca != right->orientation_ca ||
        left->placement_counter_d2 != right->placement_counter_d2) {
        return false;
    }
    for (index = 0; index < NATIVE_ARCADE_PLAYER_ORIENTATION_SAMPLES;
         ++index) {
        if (left->orientation_74[index] != right->orientation_74[index] ||
            left->orientation_84[index] != right->orientation_84[index] ||
            left->orientation_94[index] != right->orientation_94[index]) {
            return false;
        }
    }
    return true;
}

static bool lifecycle_placement_input_valid(
    const NativeArcadeBody *body,
    const NativeArcadePlayerLifecycle *lifecycle)
{
    NativeArcadeBody ordinary;

    if (body == NULL || lifecycle == NULL ||
        body->active == NATIVE_ARCADE_BODY_ABSENT) {
        return false;
    }
    if (native_arcade_player_lifecycle_valid(body, lifecycle)) return true;

    /* The enclosing Slinky transaction owns the state-7 pairing proof. */
    if (body->state != NATIVE_ARCADE_MARBLE_SWALLOWED ||
        lifecycle->recovery_active) {
        return false;
    }
    ordinary = *body;
    ordinary.state = NATIVE_ARCADE_MARBLE_NORMAL;
    return native_arcade_player_lifecycle_valid(&ordinary, lifecycle);
}

static bool binding_values(
    const NativeCourseAsset *course,
    const NativeArcadeRuntime *runtime,
    const NativeCourseCornerOverlay *overlay,
    const NativeArcadeRespawnTable **respawn_table)
{
    if (respawn_table == NULL || overlay == NULL ||
        !native_arcade_runtime_validate(
            runtime, course,
            NATIVE_ARCADE_RUNTIME_DYNAMIC | NATIVE_ARCADE_RUNTIME_RESPAWN) ||
        runtime->dynamic == NULL || runtime->tables == NULL ||
        runtime->tables->respawn == NULL ||
        overlay->validate_current == NULL ||
        overlay->identity != runtime->dynamic_identity ||
        !overlay->validate_current(overlay, course)) {
        return false;
    }
    *respawn_table = runtime->tables->respawn;
    return true;
}

static int16_t cell_centre_word(uint8_t cell)
{
    return (int16_t)((uint16_t)cell * UINT16_C(8) + UINT16_C(4));
}

static int32_t word_position(int16_t word)
{
    uint32_t bits = (uint32_t)(uint16_t)word << 16;
    return bits <= (uint32_t)INT32_MAX
               ? (int32_t)bits
               : -(int32_t)(UINT32_MAX - bits) - 1;
}

bool native_arcade_player_placement_target_matches_table(
    const NativeArcadeRespawnTable *table,
    const NativeArcadeRespawnTarget *target)
{
    uint32_t records;
    const uint8_t *record;
    int16_t word_x;
    int16_t word_y;

    if (target == NULL || !native_arcade_respawn_descriptor_valid(table)) {
        return false;
    }
    if (target->source == NATIVE_ARCADE_RESPAWN_TOTAL_FAILURE) {
        return target->record_index == -1 && target->word_x == 0 &&
               target->word_y == 0 && target->position_x == 0 &&
               target->position_y == 0 && target->layer == UINT8_C(0xFF);
    }
    if ((target->source != NATIVE_ARCADE_RESPAWN_NEAREST &&
         target->source != NATIVE_ARCADE_RESPAWN_FALLBACK) ||
        target->record_index < 0) {
        return false;
    }
    records = table->byte_count / NATIVE_ARCADE_RESPAWN_RECORD_BYTES - 1;
    if ((uint32_t)target->record_index >= records) return false;
    record = table->bytes +
             (size_t)target->record_index * NATIVE_ARCADE_RESPAWN_RECORD_BYTES;
    word_x = cell_centre_word(record[0]);
    word_y = cell_centre_word(record[1]);
    return target->word_x == word_x && target->word_y == word_y &&
           target->position_x == word_position(word_x) &&
           target->position_y == word_position(word_y) &&
           target->layer == record[2];
}

bool native_arcade_player_placement_result_valid(
    const NativeArcadeRespawnTable *table,
    const NativeArcadePlayerPlacementResult *result)
{
    if (!native_arcade_respawn_descriptor_valid(table) || result == NULL ||
        result->transition <= NATIVE_ARCADE_PLAYER_PLACEMENT_INVALID ||
        result->transition >= NATIVE_ARCADE_PLAYER_PLACEMENT_TRANSITION_COUNT) {
        return false;
    }
    if (result->transition == NATIVE_ARCADE_PLAYER_PLACEMENT_PLACED ||
        result->transition == NATIVE_ARCADE_PLAYER_PLACEMENT_RETRIED) {
        return result->target_valid &&
               native_arcade_player_placement_target_matches_table(
                   table, &result->target) &&
               (result->cue == NATIVE_ARCADE_PLAYER_PLACEMENT_CUE_SPECIAL ||
                result->cue == NATIVE_ARCADE_PLAYER_PLACEMENT_CUE_ORDINARY) &&
               result->hold_bodies_remaining == 0;
    }
    if (result->target_valid || result->cue != 0) return false;
    if (result->transition == NATIVE_ARCADE_PLAYER_PLACEMENT_HOLDING) {
        return result->hold_bodies_remaining > 0 &&
               result->hold_bodies_remaining <
                   NATIVE_ARCADE_PLAYER_PLACEMENT_HOLD_ORDINARY;
    }
    return result->transition == NATIVE_ARCADE_PLAYER_PLACEMENT_RELEASED &&
           result->hold_bodies_remaining == 0;
}

void native_arcade_player_placement_state_init(
    NativeArcadePlayerPlacementState *state)
{
    if (state != NULL) memset(state, 0, sizeof(*state));
}

void native_arcade_player_placement_plan_init(
    NativeArcadePlayerPlacementPlan *plan)
{
    if (plan != NULL) memset(plan, 0, sizeof(*plan));
}

static uint64_t hash_byte(uint64_t hash, uint8_t value)
{
    return (hash ^ value) * UINT64_C(1099511628211);
}

static uint64_t hash_u16(uint64_t hash, uint16_t value)
{
    hash = hash_byte(hash, (uint8_t)value);
    return hash_byte(hash, (uint8_t)(value >> 8));
}

static uint64_t hash_u32(uint64_t hash, uint32_t value)
{
    hash = hash_u16(hash, (uint16_t)value);
    return hash_u16(hash, (uint16_t)(value >> 16));
}

static uint64_t hash_u64(uint64_t hash, uint64_t value)
{
    hash = hash_u32(hash, (uint32_t)value);
    return hash_u32(hash, (uint32_t)(value >> 32));
}

static uint64_t hash_bytes(uint64_t hash, const void *value, size_t size)
{
    const unsigned char *bytes = value;
    size_t index;
    for (index = 0; index < size; ++index) {
        hash = hash_byte(hash, bytes[index]);
    }
    return hash;
}

static uint64_t hash_body(uint64_t hash, const NativeArcadeBody *body)
{
    hash = hash_u32(hash, (uint32_t)body->velocity_x);
    hash = hash_u32(hash, (uint32_t)body->velocity_y);
    hash = hash_u32(hash, (uint32_t)body->velocity_z);
    hash = hash_u32(hash, (uint32_t)body->x);
    hash = hash_u32(hash, (uint32_t)body->y);
    hash = hash_u32(hash, (uint32_t)body->z);
    hash = hash_u32(hash, (uint32_t)body->previous_x);
    hash = hash_u32(hash, (uint32_t)body->previous_y);
    hash = hash_u32(hash, (uint32_t)body->previous_z);
    hash = hash_u32(hash, (uint32_t)body->last_ground_z);
    hash = hash_byte(hash, body->active);
    hash = hash_byte(hash, body->index);
    hash = hash_byte(hash, body->state);
    hash = hash_byte(hash, body->layer);
    hash = hash_byte(hash, body->support);
    hash = hash_byte(hash, (uint8_t)body->counter_56);
    hash = hash_byte(hash, (uint8_t)body->counter_57);
    return hash_byte(hash, body->surface_tag);
}

static uint64_t hash_lifecycle(
    uint64_t hash, const NativeArcadePlayerLifecycle *lifecycle)
{
    hash = hash_u16(hash, (uint16_t)lifecycle->fatal_selector_20);
    hash = hash_u32(hash, lifecycle->hold_22);
    hash = hash_u32(hash, lifecycle->hold_26);
    hash = hash_byte(hash, lifecycle->animation);
    hash = hash_byte(hash, lifecycle->animation_cursor);
    hash = hash_byte(hash, lifecycle->animation_tick);
    hash = hash_byte(hash, lifecycle->animation_rate);
    return hash_byte(hash, lifecycle->recovery_active ? 1 : 0);
}

static uint64_t hash_progress(
    uint64_t hash, const NativeArcadeProgress *progress)
{
    hash = hash_byte(hash, progress->live_layer);
    hash = hash_byte(hash, progress->saved_layer);
    hash = hash_u16(hash, (uint16_t)progress->saved_cell_x);
    hash = hash_u16(hash, (uint16_t)progress->saved_cell_y);
    return hash_u32(hash, (uint32_t)progress->saved_z_q16);
}

static uint64_t hash_placement_state(
    uint64_t hash, const NativeArcadePlayerPlacementState *state)
{
    size_t index;
    hash = hash_u16(hash, (uint16_t)state->projection_cross_1e);
    hash = hash_byte(hash, state->orientation_ca);
    for (index = 0; index < NATIVE_ARCADE_PLAYER_ORIENTATION_SAMPLES;
         ++index) {
        hash = hash_u16(hash, (uint16_t)state->orientation_74[index]);
        hash = hash_u16(hash, (uint16_t)state->orientation_84[index]);
        hash = hash_u16(hash, (uint16_t)state->orientation_94[index]);
    }
    return hash_u16(hash, state->placement_counter_d2);
}

static uint64_t hash_target(
    uint64_t hash, const NativeArcadeRespawnTarget *target)
{
    hash = hash_u32(hash, (uint32_t)target->source);
    hash = hash_u32(hash, (uint32_t)target->record_index);
    hash = hash_u16(hash, (uint16_t)target->word_x);
    hash = hash_u16(hash, (uint16_t)target->word_y);
    hash = hash_u32(hash, (uint32_t)target->position_x);
    hash = hash_u32(hash, (uint32_t)target->position_y);
    return hash_byte(hash, target->layer);
}

static uint64_t plan_seal(const NativeArcadePlayerPlacementPlan *plan)
{
    uint64_t hash = UINT64_C(14695981039346656037);
    hash = hash_u32(hash, UINT32_C(0x504C414E));
    hash = hash_u32(hash, plan->_schema);
    hash = hash_byte(hash, plan->_operation);
    hash = hash_byte(hash, plan->_transition);
    hash = hash_byte(hash, plan->_requires_layer_side_effect ? 1 : 0);
    hash = hash_byte(hash, plan->_target_valid ? 1 : 0);
    hash = hash_byte(hash, plan->_busy ? 1 : 0);
    hash = hash_u16(hash, (uint16_t)plan->_scroll_axis);
    hash = hash_bytes(hash, &plan->_course, sizeof(plan->_course));
    hash = hash_bytes(hash, &plan->_runtime, sizeof(plan->_runtime));
    hash = hash_bytes(hash, &plan->_respawn_table,
                      sizeof(plan->_respawn_table));
    hash = hash_bytes(hash, &plan->_overlay.context,
                      sizeof(plan->_overlay.context));
    hash = hash_bytes(hash, &plan->_overlay.lookup,
                      sizeof(plan->_overlay.lookup));
    hash = hash_u64(hash, plan->_overlay.identity);
    hash = hash_u64(hash, plan->_overlay.generation);
    hash = hash_bytes(hash, &plan->_overlay.validate_current,
                      sizeof(plan->_overlay.validate_current));
    hash = hash_body(hash, &plan->_before_body);
    hash = hash_lifecycle(hash, &plan->_before_lifecycle);
    hash = hash_progress(hash, &plan->_before_progress);
    hash = hash_placement_state(hash, &plan->_before_state);
    hash = hash_body(hash, &plan->_prepared_body);
    hash = hash_lifecycle(hash, &plan->_prepared_lifecycle);
    hash = hash_progress(hash, &plan->_prepared_progress);
    hash = hash_placement_state(hash, &plan->_prepared_state);
    return hash_target(hash, &plan->_target);
}

static bool plan_valid(const NativeArcadePlayerPlacementPlan *plan,
                       bool expected_busy)
{
    const NativeArcadeRespawnTable *table;
    bool placement;
    if (plan == NULL || plan->_schema != PLACEMENT_PLAN_SCHEMA ||
        plan->_seal == 0 || plan->_seal != plan_seal(plan) ||
        plan->_busy != expected_busy ||
        (plan->_operation != PLAN_OPERATION_MODE4 &&
         plan->_operation != PLAN_OPERATION_HOLD) ||
        plan->_transition <= NATIVE_ARCADE_PLAYER_PLACEMENT_INVALID ||
        plan->_transition >= NATIVE_ARCADE_PLAYER_PLACEMENT_TRANSITION_COUNT ||
        !binding_values(plan->_course, plan->_runtime, &plan->_overlay,
                        &table) ||
        table != plan->_respawn_table) {
        return false;
    }
    placement =
        plan->_transition == NATIVE_ARCADE_PLAYER_PLACEMENT_PLACED ||
        plan->_transition == NATIVE_ARCADE_PLAYER_PLACEMENT_RETRIED;
    if ((plan->_transition == NATIVE_ARCADE_PLAYER_PLACEMENT_PLACED &&
         plan->_operation != PLAN_OPERATION_MODE4) ||
        (plan->_transition == NATIVE_ARCADE_PLAYER_PLACEMENT_RETRIED &&
         plan->_operation != PLAN_OPERATION_HOLD)) {
        return false;
    }
    if (placement != plan->_requires_layer_side_effect ||
        placement != plan->_target_valid) {
        return false;
    }
    if (placement &&
        !native_arcade_player_placement_target_matches_table(
            table, &plan->_target)) {
        return false;
    }
    if (!placement &&
        (plan->_operation != PLAN_OPERATION_HOLD ||
         (plan->_transition != NATIVE_ARCADE_PLAYER_PLACEMENT_HOLDING &&
          plan->_transition != NATIVE_ARCADE_PLAYER_PLACEMENT_RELEASED))) {
        return false;
    }
    if (plan->_transition == NATIVE_ARCADE_PLAYER_PLACEMENT_HOLDING &&
        (plan->_prepared_body.state != NATIVE_ARCADE_MARBLE_RESPAWNING ||
         plan->_prepared_body.counter_57 <= 0 ||
         plan->_prepared_body.counter_57 >=
             NATIVE_ARCADE_PLAYER_PLACEMENT_HOLD_ORDINARY)) {
        return false;
    }
    if (plan->_transition == NATIVE_ARCADE_PLAYER_PLACEMENT_RELEASED &&
        (plan->_prepared_body.state != NATIVE_ARCADE_MARBLE_NORMAL ||
         plan->_prepared_body.counter_57 != 0)) {
        return false;
    }
    if (plan->_prepared_body.layer != plan->_prepared_progress.live_layer ||
        plan->_prepared_state.placement_counter_d2 !=
            plan->_before_state.placement_counter_d2) {
        return false;
    }
    if (placement &&
        (plan->_prepared_body.x != plan->_target.position_x ||
         plan->_prepared_body.y != plan->_target.position_y ||
         plan->_prepared_body.layer != plan->_target.layer ||
         plan->_prepared_body.velocity_x != 0 ||
         plan->_prepared_body.velocity_y != 0 ||
         plan->_prepared_body.velocity_z != 0 ||
         plan->_prepared_body.counter_56 != 0 ||
         plan->_prepared_body.support != NATIVE_ARCADE_SUPPORT_GROUNDED ||
         plan->_prepared_body.surface_tag != 0 ||
         plan->_prepared_lifecycle.animation !=
             plan->_before_lifecycle.animation ||
         plan->_prepared_lifecycle.animation_cursor !=
             plan->_before_lifecycle.animation_cursor ||
         plan->_prepared_lifecycle.animation_tick !=
             plan->_before_lifecycle.animation_tick ||
         plan->_prepared_lifecycle.animation_rate !=
             plan->_before_lifecycle.animation_rate ||
         plan->_prepared_lifecycle.recovery_active !=
             plan->_before_lifecycle.recovery_active)) {
        return false;
    }
    return true;
}

bool native_arcade_player_placement_plan_view(
    const NativeArcadePlayerPlacementPlan *plan,
    NativeArcadePlayerPlacementPreparedView *view)
{
    NativeArcadePlayerPlacementPreparedView next;
    if (view == NULL || !plan_valid(plan, false)) return false;
    next.body = &plan->_prepared_body;
    next.lifecycle = &plan->_prepared_lifecycle;
    next.progress = &plan->_prepared_progress;
    next.state = &plan->_prepared_state;
    next.target = plan->_target_valid ? &plan->_target : NULL;
    next.transition = plan->_transition;
    next.target_valid = plan->_target_valid;
    next.requires_layer_side_effect = plan->_requires_layer_side_effect;
    *view = next;
    return true;
}

static void reset_orientation(NativeArcadePlayerPlacementState *state)
{
    size_t index;
    state->orientation_ca = 0;
    for (index = 0; index < NATIVE_ARCADE_PLAYER_ORIENTATION_SAMPLES;
         ++index) {
        state->orientation_74[index] = reset_orientation_74[index];
        state->orientation_84[index] = reset_orientation_84[index];
        state->orientation_94[index] = 0;
    }
}

static void refresh_projection(
    const NativeArcadeBody *body,
    int16_t scroll_axis,
    NativeArcadePlayerLifecycle *lifecycle,
    NativeArcadePlayerPlacementState *state)
{
    int16_t x = signed_high_word(body->x);
    int16_t y = signed_high_word(body->y);
    int16_t z = signed_high_word(body->z);
    int32_t sum = (int32_t)x + (int32_t)y;
    uint16_t cross_bits = (uint16_t)y - (uint16_t)x + UINT16_C(0x88);
    uint16_t progress_bits = (uint16_t)scroll_axis + (uint16_t)z +
                             UINT16_C(0x54) -
                             (uint16_t)arithmetic_half(sum);
    uint32_t current = packed_projection(state->projection_cross_1e,
                                         lifecycle->fatal_selector_20);
    uint32_t next = packed_projection(signed_word(cross_bits),
                                      signed_word(progress_bits));
    if (next != current && next != 0) {
        lifecycle->hold_26 = lifecycle->hold_22;
        lifecycle->hold_22 = current;
        unpack_projection(next, &state->projection_cross_1e,
                          &lifecycle->fatal_selector_20);
    }
}

static bool target_floor(
    const NativeCourseAsset *course,
    const NativeCourseCornerOverlay *overlay,
    const NativeArcadeRespawnTarget *target,
    int32_t *floor_z)
{
    if (floor_z == NULL) return false;
    /* Selector exhaustion reaches the ROM terrain-cache zero-fill path. */
    if (target->source == NATIVE_ARCADE_RESPAWN_TOTAL_FAILURE) {
        *floor_z = 0;
        return true;
    }
    return native_course_arcade_floor_z(
        course, overlay, target->word_x, target->word_y, floor_z);
}

static bool prepare_placement_prefix(
    NativeArcadeBody *body,
    NativeArcadePlayerLifecycle *lifecycle,
    NativeArcadeProgress *progress,
    NativeArcadePlayerPlacementState *state,
    const NativeCourseAsset *course,
    const NativeCourseCornerOverlay *overlay,
    const NativeArcadeRespawnTable *table,
    const NativeArcadeRespawnOccupancy *occupancy,
    int16_t scroll_axis,
    NativeArcadeRespawnTarget *target)
{
    NativeArcadeRespawnQuery query;
    NativeArcadeRespawnTarget next_target;
    int32_t floor_z;

    query.saved_cell_x = progress->saved_cell_x;
    query.saved_cell_y = progress->saved_cell_y;
    query.saved_layer = progress->saved_layer;
    if (!native_arcade_respawn_select(
            table->bytes, table->byte_count, &query, occupancy, &next_target) ||
        !native_arcade_player_placement_target_matches_table(
            table, &next_target) ||
        !target_floor(course, overlay, &next_target, &floor_z)) {
        return false;
    }

    body->x = next_target.position_x;
    body->y = next_target.position_y;
    body->z = floor_z;
    native_arcade_progress_place(progress, next_target.layer);
    body->layer = next_target.layer;
    body->velocity_x = 0;
    body->velocity_y = 0;
    body->velocity_z = 0;
    body->counter_56 = 0;
    body->support = NATIVE_ARCADE_SUPPORT_GROUNDED;
    body->surface_tag = 0;
    if (body->state == NATIVE_ARCADE_MARBLE_STATE_6) {
        body->active = NATIVE_ARCADE_BODY_STATE_3;
    }
    lifecycle->hold_22 = 0;
    lifecycle->hold_26 = 0;
    reset_orientation(state);
    refresh_projection(body, scroll_axis, lifecycle, state);
    *target = next_target;
    return true;
}

static void fill_plan_binding(
    NativeArcadePlayerPlacementPlan *plan,
    uint8_t operation,
    uint8_t transition,
    bool requires_layer_side_effect,
    const NativeCourseAsset *course,
    const NativeArcadeRuntime *runtime,
    const NativeArcadeRespawnTable *table,
    const NativeCourseCornerOverlay *overlay,
    int16_t scroll_axis)
{
    plan->_schema = PLACEMENT_PLAN_SCHEMA;
    plan->_operation = operation;
    plan->_transition = transition;
    plan->_requires_layer_side_effect = requires_layer_side_effect;
    plan->_target_valid = requires_layer_side_effect;
    plan->_scroll_axis = scroll_axis;
    plan->_course = course;
    plan->_runtime = runtime;
    plan->_respawn_table = table;
    plan->_overlay = *overlay;
    plan->_seal = plan_seal(plan);
}

bool native_arcade_player_place_mode4_prepare(
    const NativeArcadeBody *body,
    const NativeArcadePlayerLifecycle *lifecycle,
    const NativeArcadeProgress *progress,
    const NativeArcadePlayerPlacementState *state,
    const NativeCourseAsset *course,
    const NativeArcadeRuntime *runtime,
    const NativeCourseCornerOverlay *current_overlay,
    const NativeArcadeOccupancySnapshot *occupancy,
    int16_t scroll_axis,
    NativeArcadePlayerPlacementPlan *plan)
{
    const NativeArcadeRespawnTable *table;
    NativeArcadeRespawnOccupancy respawn_occupancy;
    NativeArcadePlayerPlacementPlan next;

    if (body == NULL || lifecycle == NULL || progress == NULL ||
        state == NULL || plan == NULL || body->layer != progress->live_layer ||
        !lifecycle_placement_input_valid(body, lifecycle) ||
        !binding_values(course, runtime, current_overlay, &table) ||
        !native_arcade_occupancy_respawn_view(
            occupancy, body->index, &respawn_occupancy)) {
        return false;
    }
    memset(&next, 0, sizeof(next));
    next._before_body = *body;
    next._before_lifecycle = *lifecycle;
    next._before_progress = *progress;
    next._before_state = *state;
    next._prepared_body = *body;
    next._prepared_lifecycle = *lifecycle;
    next._prepared_progress = *progress;
    next._prepared_state = *state;
    if (!prepare_placement_prefix(
            &next._prepared_body, &next._prepared_lifecycle,
            &next._prepared_progress, &next._prepared_state,
            course, current_overlay, table, &respawn_occupancy,
            scroll_axis, &next._target)) {
        return false;
    }
    fill_plan_binding(
        &next, PLAN_OPERATION_MODE4,
        NATIVE_ARCADE_PLAYER_PLACEMENT_PLACED, true,
        course, runtime, table, current_overlay, scroll_axis);
    if (!plan_valid(&next, false)) return false;
    *plan = next;
    return true;
}

bool native_arcade_player_placement_hold_prepare(
    const NativeArcadeBody *body,
    const NativeArcadePlayerLifecycle *lifecycle,
    const NativeArcadeProgress *progress,
    const NativeArcadePlayerPlacementState *state,
    const NativeCourseAsset *course,
    const NativeArcadeRuntime *runtime,
    const NativeCourseCornerOverlay *current_overlay,
    const NativeArcadeOccupancySnapshot *occupancy,
    int16_t scroll_axis,
    NativeArcadePlayerPlacementPlan *plan)
{
    const NativeArcadeRespawnTable *table;
    NativeArcadeRespawnOccupancy respawn_occupancy;
    NativeArcadePlayerPlacementPlan next;
    unsigned remaining;
    uint8_t transition;
    bool placement = false;

    if (body == NULL || lifecycle == NULL || progress == NULL ||
        state == NULL || plan == NULL || body->layer != progress->live_layer ||
        !native_arcade_player_lifecycle_valid(body, lifecycle) ||
        body->active == NATIVE_ARCADE_BODY_ABSENT ||
        body->state != NATIVE_ARCADE_MARBLE_RESPAWNING ||
        body->velocity_x != 0 || body->velocity_y != 0 ||
        body->velocity_z != 0 || body->counter_56 != 0 ||
        body->support != NATIVE_ARCADE_SUPPORT_GROUNDED ||
        body->surface_tag != 0 ||
        !binding_values(course, runtime, current_overlay, &table) ||
        !native_arcade_occupancy_respawn_view(
            occupancy, body->index, &respawn_occupancy)) {
        return false;
    }

    remaining = (uint8_t)body->counter_57;
    if (remaining == RAW_HOLD_ORDINARY) {
        remaining = NATIVE_ARCADE_PLAYER_PLACEMENT_HOLD_ORDINARY;
    } else if (remaining == RAW_HOLD_SPECIAL) {
        remaining = NATIVE_ARCADE_PLAYER_PLACEMENT_HOLD_SPECIAL;
    } else if (remaining > NATIVE_ARCADE_PLAYER_PLACEMENT_HOLD_ORDINARY) {
        return false;
    }

    memset(&next, 0, sizeof(next));
    next._before_body = *body;
    next._before_lifecycle = *lifecycle;
    next._before_progress = *progress;
    next._before_state = *state;
    next._prepared_body = *body;
    next._prepared_lifecycle = *lifecycle;
    next._prepared_progress = *progress;
    next._prepared_state = *state;
    if (remaining != 0) --remaining;
    next._prepared_body.counter_57 = (int8_t)remaining;
    if (remaining != 0) {
        transition = NATIVE_ARCADE_PLAYER_PLACEMENT_HOLDING;
    } else if (native_arcade_respawn_occupied(
                   &respawn_occupancy,
                   signed_high_word(next._prepared_body.x),
                   signed_high_word(next._prepared_body.y),
                   NATIVE_ARCADE_RESPAWN_HOLD_END_RADIUS)) {
        next._prepared_body.counter_57 = RAW_HOLD_SPECIAL;
        if (!prepare_placement_prefix(
                &next._prepared_body, &next._prepared_lifecycle,
                &next._prepared_progress, &next._prepared_state,
                course, current_overlay, table, &respawn_occupancy,
                scroll_axis, &next._target)) {
            return false;
        }
        transition = NATIVE_ARCADE_PLAYER_PLACEMENT_RETRIED;
        placement = true;
    } else {
        next._prepared_body.velocity_x = 0;
        next._prepared_body.velocity_y = 0;
        next._prepared_body.state = NATIVE_ARCADE_MARBLE_NORMAL;
        transition = NATIVE_ARCADE_PLAYER_PLACEMENT_RELEASED;
    }
    fill_plan_binding(&next, PLAN_OPERATION_HOLD, transition, placement,
                      course, runtime, table, current_overlay, scroll_axis);
    if (!plan_valid(&next, false)) return false;
    *plan = next;
    return true;
}

static bool public_inputs_match_plan(
    const NativeArcadePlayerPlacementPlan *plan,
    const NativeArcadeBody *body,
    const NativeArcadePlayerLifecycle *lifecycle,
    const NativeArcadeProgress *progress,
    const NativeArcadePlayerPlacementState *state)
{
    return body_equal(body, &plan->_before_body) &&
           lifecycle_equal(lifecycle, &plan->_before_lifecycle) &&
           progress_equal(progress, &plan->_before_progress) &&
           placement_state_equal(state, &plan->_before_state);
}

static void restore_public_inputs(
    const NativeArcadePlayerPlacementPlan *plan,
    NativeArcadeBody *body,
    NativeArcadePlayerLifecycle *lifecycle,
    NativeArcadeProgress *progress,
    NativeArcadePlayerPlacementState *state)
{
    *body = plan->_before_body;
    *lifecycle = plan->_before_lifecycle;
    *progress = plan->_before_progress;
    *state = plan->_before_state;
}

bool native_arcade_player_placement_finalize(
    NativeArcadePlayerPlacementPlan *plan,
    NativeArcadeBody *body,
    NativeArcadePlayerLifecycle *lifecycle,
    NativeArcadeProgress *progress,
    NativeArcadePlayerPlacementState *state,
    NativeArcadePlayerPlacementLayerSideEffect layer_side_effect,
    void *layer_side_effect_context,
    NativeArcadePlayerPlacementResult *result)
{
    NativeArcadePlayerPlacementPlan pending;
    NativeArcadePlayerPlacementPreparedView view;
    NativeArcadeBody next_body;
    NativeArcadePlayerLifecycle next_lifecycle;
    NativeArcadeProgress next_progress;
    NativeArcadePlayerPlacementState next_state;
    NativeArcadePlayerPlacementResult next_result;
    bool callback_ok;
    bool plan_untouched;
    bool inputs_untouched;

    if (body == NULL || lifecycle == NULL || progress == NULL ||
        state == NULL || result == NULL || !plan_valid(plan, false) ||
        !public_inputs_match_plan(plan, body, lifecycle, progress, state) ||
        (plan->_requires_layer_side_effect && layer_side_effect == NULL) ||
        (!plan->_requires_layer_side_effect && layer_side_effect != NULL)) {
        return false;
    }

    if (plan->_requires_layer_side_effect) {
        pending = *plan;
        view.body = &plan->_prepared_body;
        view.lifecycle = &plan->_prepared_lifecycle;
        view.progress = &plan->_prepared_progress;
        view.state = &plan->_prepared_state;
        view.target = &plan->_target;
        view.transition = plan->_transition;
        view.target_valid = true;
        view.requires_layer_side_effect = true;
        plan->_busy = true;
        plan->_seal = plan_seal(plan);
        callback_ok = layer_side_effect(layer_side_effect_context, &view);
        plan_untouched = plan_valid(plan, true);
        inputs_untouched = public_inputs_match_plan(
            &pending, body, lifecycle, progress, state);
        *plan = pending;
        if (!inputs_untouched) {
            restore_public_inputs(&pending, body, lifecycle, progress, state);
        }
        if (!callback_ok || !plan_untouched || !inputs_untouched ||
            !plan_valid(plan, false)) {
            return false;
        }
    }

    next_body = plan->_prepared_body;
    next_lifecycle = plan->_prepared_lifecycle;
    next_progress = plan->_prepared_progress;
    next_state = plan->_prepared_state;
    memset(&next_result, 0, sizeof(next_result));
    next_result.transition = plan->_transition;
    if (plan->_requires_layer_side_effect) {
        next_result.cue = next_body.counter_57 == RAW_HOLD_SPECIAL
                              ? NATIVE_ARCADE_PLAYER_PLACEMENT_CUE_SPECIAL
                              : NATIVE_ARCADE_PLAYER_PLACEMENT_CUE_ORDINARY;
        next_lifecycle.animation = NATIVE_ARCADE_PLAYER_ANIMATION_NONE;
        next_lifecycle.animation_cursor = 0;
        next_lifecycle.recovery_active = false;
        next_body.state = NATIVE_ARCADE_MARBLE_RESPAWNING;
        next_state.placement_counter_d2 =
            (uint16_t)(next_state.placement_counter_d2 + UINT16_C(1));
        next_result.target_valid = true;
        next_result.target = plan->_target;
    } else if (plan->_transition ==
               NATIVE_ARCADE_PLAYER_PLACEMENT_HOLDING) {
        next_result.hold_bodies_remaining =
            (uint8_t)next_body.counter_57;
    }

    if (!native_arcade_player_lifecycle_valid(&next_body, &next_lifecycle) ||
        !native_arcade_player_placement_result_valid(
            plan->_respawn_table, &next_result)) {
        return false;
    }
    *body = next_body;
    *lifecycle = next_lifecycle;
    *progress = next_progress;
    *state = next_state;
    *result = next_result;
    native_arcade_player_placement_plan_init(plan);
    return true;
}
