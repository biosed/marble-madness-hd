#include "native_arcade_player_placement.h"

#include "native_arcade_dispatch_tables.h"

#include <limits.h>
#include <stddef.h>
#include <string.h>

enum {
    RAW_HOLD_ORDINARY = 0x64,
    RAW_HOLD_SPECIAL = 0x65,
    PLAN_OPERATION_MODE4 = 1,
    PLAN_OPERATION_HOLD = 2,
};

#define PLACEMENT_PLAN_SCHEMA UINT32_C(0x504C0004)

static bool bool_representation_valid(const bool *value);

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
        !bool_representation_valid(&lifecycle->recovery_active) ||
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

static bool snapshot_equal(
    const NativeCourseDynamicSnapshot *left,
    const NativeCourseDynamicSnapshot *right)
{
    size_t index;
    if (left->sidecar != right->sidecar ||
        left->sidecar_identity != right->sidecar_identity ||
        left->generation != right->generation ||
        left->previous_generation != right->previous_generation ||
        left->geometry_epoch != right->geometry_epoch ||
        left->previous_geometry_epoch != right->previous_geometry_epoch) {
        return false;
    }
    for (index = 0; index < NATIVE_COURSE_DYNAMIC_WORD_COUNT; ++index) {
        if (left->words[index] != right->words[index] ||
            left->previous_words[index] != right->previous_words[index]) {
            return false;
        }
    }
    return true;
}

static bool binding_values(
    const NativeCourseAsset *course,
    const NativeArcadeRuntime *runtime,
    const NativeCourseDynamicRuntime *dynamic_runtime,
    NativeCourseDynamicSnapshot *snapshot,
    const NativeArcadeRespawnTable **respawn_table)
{
    NativeCourseDynamicSnapshot next;
    if (snapshot == NULL || respawn_table == NULL ||
        !native_arcade_runtime_validate(
            runtime, course,
            NATIVE_ARCADE_RUNTIME_DYNAMIC | NATIVE_ARCADE_RUNTIME_RESPAWN) ||
        dynamic_runtime == NULL || runtime->dynamic == NULL ||
        runtime->tables == NULL ||
        runtime->tables->respawn == NULL ||
        dynamic_runtime->sidecar != runtime->dynamic ||
        dynamic_runtime->sidecar_identity != runtime->dynamic_identity ||
        !native_course_dynamic_snapshot(dynamic_runtime, &next) ||
        next.sidecar != runtime->dynamic ||
        next.sidecar_identity != runtime->dynamic_identity ||
        !native_course_dynamic_sidecar_targets_course(next.sidecar, course)) {
        return false;
    }
    *snapshot = next;
    *respawn_table = runtime->tables->respawn;
    return true;
}

static bool storage_ranges_overlap(
    const void *left, size_t left_size,
    const void *right, size_t right_size)
{
    const unsigned char *left_bytes = left;
    const unsigned char *right_bytes = right;
    size_t index;
    if (left == NULL || right == NULL || left_size == 0 || right_size == 0) {
        return false;
    }
    for (index = 0; index < left_size; ++index) {
        if (&left_bytes[index] == right_bytes) return true;
    }
    for (index = 0; index < right_size; ++index) {
        if (left_bytes == &right_bytes[index]) return true;
    }
    return false;
}

typedef struct AuthorityGraphCursor {
    NativeArcadePlayerPlacementPlan *capture;
    const NativeArcadePlayerPlacementPlan *match;
    const void *const *protected_pointers;
    const size_t *protected_sizes;
    size_t protected_count;
    size_t count;
} AuthorityGraphCursor;

static bool authority_graph_range(
    AuthorityGraphCursor *cursor,
    const void *array, size_t count, size_t element_size)
{
    size_t byte_count;
    if ((count == 0) != (array == NULL) || element_size == 0 ||
        count > SIZE_MAX / element_size ||
        cursor->count >= NATIVE_ARCADE_PLAYER_PLACEMENT_AUTHORITY_RANGES) {
        return false;
    }
    byte_count = count * element_size;
    if (cursor->capture != NULL) {
        size_t protected_index;
        for (protected_index = 0;
             protected_index < cursor->protected_count;
             ++protected_index) {
            if (storage_ranges_overlap(
                    cursor->protected_pointers[protected_index],
                    cursor->protected_sizes[protected_index],
                    array, byte_count)) {
                return false;
            }
        }
        cursor->capture->_authority_pointers[cursor->count] = array;
        cursor->capture->_authority_sizes[cursor->count] = byte_count;
    } else if (cursor->match == NULL ||
               cursor->count >= cursor->match->_authority_range_count ||
               cursor->match->_authority_pointers[cursor->count] != array ||
               cursor->match->_authority_sizes[cursor->count] != byte_count) {
        return false;
    }
    ++cursor->count;
    return true;
}

static bool course_authority_graph(
    AuthorityGraphCursor *cursor, const NativeCourseAsset *course)
{
    const NativeCourseExtension *extension;
    if (!authority_graph_range(cursor, course, 1, sizeof(*course))) {
        return false;
    }
    extension = course->extension;
    if (!authority_graph_range(cursor, course->name, course->name_length,
                               sizeof(course->name[0])) ||
        !authority_graph_range(cursor, course->types, course->type_count,
                               sizeof(course->types[0])) ||
        !authority_graph_range(cursor, course->patches, course->patch_count,
                               sizeof(course->patches[0])) ||
        !authority_graph_range(cursor, course->height_deltas_q,
                               course->height_delta_count,
                               sizeof(course->height_deltas_q[0])) ||
        !authority_graph_range(cursor, course->cell_corner_deltas_q,
                               course->cell_corner_delta_count,
                               sizeof(course->cell_corner_deltas_q[0])) ||
        !authority_graph_range(cursor, course->cells, course->cell_count,
                               sizeof(course->cells[0])) ||
        !authority_graph_range(cursor, course->walls, course->wall_count,
                               sizeof(course->walls[0])) ||
        !authority_graph_range(cursor, course->anchors, course->anchor_count,
                               sizeof(course->anchors[0])) ||
        !authority_graph_range(cursor, course->route, course->route_count,
                               sizeof(course->route[0]))) {
        return false;
    }
    if (extension == NULL) return true;
    return authority_graph_range(cursor, extension, 1, sizeof(*extension)) &&
           authority_graph_range(cursor, extension->cell_corner_deltas_q32,
                                 extension->cell_corner_delta_q32_count,
                                 sizeof(extension->cell_corner_deltas_q32[0])) &&
           authority_graph_range(cursor, extension->render_triangle_masks,
                                 extension->render_triangle_mask_count,
                                 sizeof(extension->render_triangle_masks[0])) &&
           authority_graph_range(cursor, extension->patch_extensions,
                                 extension->patch_extension_count,
                                 sizeof(extension->patch_extensions[0])) &&
           authority_graph_range(cursor, extension->wall_collision_boxes,
                                 extension->wall_collision_box_count,
                                 sizeof(extension->wall_collision_boxes[0]));
}

static bool dynamic_authority_graph(
    AuthorityGraphCursor *cursor,
    const NativeCourseDynamicSidecar *sidecar)
{
    size_t program_index;
    if (!authority_graph_range(cursor, sidecar, 1, sizeof(*sidecar))) {
        return false;
    }
    if (!authority_graph_range(cursor, sidecar->programs,
                               sidecar->program_count,
                               sizeof(sidecar->programs[0])) ||
        !authority_graph_range(cursor, sidecar->bindings,
                               sidecar->binding_count,
                               sizeof(sidecar->bindings[0])) ||
        !authority_graph_range(cursor, sidecar->variants,
                               sidecar->variant_count,
                               sizeof(sidecar->variants[0]))) {
        return false;
    }
    for (program_index = 0; program_index < sidecar->program_count;
         ++program_index) {
        const NativeCourseDynamicProgram *program =
            &sidecar->programs[program_index];
        size_t state_index;
        if (!authority_graph_range(cursor, program->states,
                                   program->state_count,
                                   sizeof(program->states[0])) ||
            !authority_graph_range(cursor, program->steps,
                                   program->step_count,
                                   sizeof(program->steps[0]))) {
            return false;
        }
        for (state_index = 0; state_index < program->state_count;
             ++state_index) {
            const NativeCourseDynamicStatePatch *state =
                &program->states[state_index];
            size_t span_index;
            if (!authority_graph_range(cursor, state->spans,
                                       state->span_count,
                                       sizeof(state->spans[0]))) {
                return false;
            }
            for (span_index = 0; span_index < state->span_count;
                 ++span_index) {
                const NativeCourseDynamicWordSpan *span =
                    &state->spans[span_index];
                if (!authority_graph_range(cursor, span->words,
                                           span->word_count,
                                           sizeof(span->words[0]))) {
                    return false;
                }
            }
        }
    }
    return true;
}

static bool runtime_authority_graph(
    AuthorityGraphCursor *cursor,
    const NativeArcadeRuntime *runtime,
    const NativeCourseDynamicRuntime *dynamic_runtime)
{
    const NativeArcadeRaceTables *tables;
    const NativeArcadeRegionTable *region;
    const NativeArcadeRespawnTable *respawn;
    const NativeArcadeDispatcherTable *dispatcher;
    if (!authority_graph_range(cursor, runtime, 1, sizeof(*runtime)) ||
        !authority_graph_range(cursor, dynamic_runtime, 1,
                               sizeof(*dynamic_runtime))) {
        return false;
    }
    tables = runtime->tables;
    if (!authority_graph_range(cursor, tables, 1, sizeof(*tables))) {
        return false;
    }
    region = tables->region;
    respawn = tables->respawn;
    dispatcher = tables->dispatcher;
    return authority_graph_range(cursor, region, 1, sizeof(*region)) &&
           authority_graph_range(cursor, region->bytes, region->byte_count,
                                 sizeof(region->bytes[0])) &&
           authority_graph_range(cursor, respawn, 1, sizeof(*respawn)) &&
           authority_graph_range(cursor, respawn->bytes,
                                 respawn->byte_count,
                                 sizeof(respawn->bytes[0])) &&
           authority_graph_range(cursor, dispatcher, 1, sizeof(*dispatcher)) &&
           authority_graph_range(cursor, dispatcher->records,
                                 dispatcher->record_count,
                                 sizeof(dispatcher->records[0])) &&
           dynamic_authority_graph(cursor, runtime->dynamic);
}

static bool authority_graph(
    AuthorityGraphCursor *cursor,
    const NativeCourseAsset *course,
    const NativeArcadeRuntime *runtime,
    const NativeCourseDynamicRuntime *dynamic_runtime)
{
    if (!course_authority_graph(cursor, course) ||
        !runtime_authority_graph(cursor, runtime, dynamic_runtime)) {
        return false;
    }
    if (cursor->capture != NULL) {
        cursor->capture->_authority_range_count = (uint8_t)cursor->count;
        return true;
    }
    return cursor->match != NULL &&
           cursor->count == cursor->match->_authority_range_count;
}

enum {
    CERTIFIED_PLAN_SLOT = 0,
    CERTIFIED_BODY_SLOT,
    CERTIFIED_LIFECYCLE_SLOT,
    CERTIFIED_PROGRESS_SLOT,
    CERTIFIED_PLACEMENT_STATE_SLOT,
    CERTIFIED_OCCUPANCY_SLOT,
    CERTIFIED_RESULT_SLOT,
    CERTIFIED_LAYER_CONTEXT_SLOT,
    CERTIFIED_SLOT_COUNT,
};

static void certified_storage(
    const NativeArcadePlayerPlacementPlan *plan,
    const void *pointers[CERTIFIED_SLOT_COUNT],
    size_t sizes[CERTIFIED_SLOT_COUNT])
{
    pointers[CERTIFIED_PLAN_SLOT] = plan->_certified_plan_slot;
    pointers[CERTIFIED_BODY_SLOT] = plan->_certified_body_slot;
    pointers[CERTIFIED_LIFECYCLE_SLOT] = plan->_certified_lifecycle_slot;
    pointers[CERTIFIED_PROGRESS_SLOT] = plan->_certified_progress_slot;
    pointers[CERTIFIED_PLACEMENT_STATE_SLOT] =
        plan->_certified_placement_state_slot;
    pointers[CERTIFIED_OCCUPANCY_SLOT] = plan->_certified_occupancy_slot;
    pointers[CERTIFIED_RESULT_SLOT] = plan->_certified_result_slot;
    pointers[CERTIFIED_LAYER_CONTEXT_SLOT] =
        plan->_certified_layer_context_slot;
    sizes[CERTIFIED_PLAN_SLOT] = sizeof(*plan);
    sizes[CERTIFIED_BODY_SLOT] = sizeof(*plan->_body_slot);
    sizes[CERTIFIED_LIFECYCLE_SLOT] = sizeof(*plan->_lifecycle_slot);
    sizes[CERTIFIED_PROGRESS_SLOT] = sizeof(*plan->_progress_slot);
    sizes[CERTIFIED_PLACEMENT_STATE_SLOT] =
        sizeof(*plan->_placement_state_slot);
    sizes[CERTIFIED_OCCUPANCY_SLOT] = sizeof(*plan->_occupancy_slot);
    sizes[CERTIFIED_RESULT_SLOT] = sizeof(*plan->_result_slot);
    sizes[CERTIFIED_LAYER_CONTEXT_SLOT] =
        plan->_certified_layer_context_size;
}

static bool certified_slot_identities_valid(
    const NativeArcadePlayerPlacementPlan *plan,
    const NativeArcadePlayerPlacementPlan *storage_slot)
{
    return storage_slot == plan->_certified_plan_slot &&
           plan->_body_slot == plan->_certified_body_slot &&
           plan->_lifecycle_slot == plan->_certified_lifecycle_slot &&
           plan->_progress_slot == plan->_certified_progress_slot &&
           plan->_placement_state_slot ==
               plan->_certified_placement_state_slot &&
           plan->_occupancy_slot == plan->_certified_occupancy_slot &&
           plan->_result_slot == plan->_certified_result_slot &&
           plan->_layer_context_slot ==
               plan->_certified_layer_context_slot &&
           plan->_layer_context_size ==
               plan->_certified_layer_context_size;
}

static bool storage_set_disjoint(
    const void *const *pointers, const size_t *sizes, size_t count)
{
    size_t left;
    size_t right;
    for (left = 0; left < count; ++left) {
        if (pointers[left] == NULL || sizes[left] == 0) return false;
        for (right = left + 1; right < count; ++right) {
            if (storage_ranges_overlap(
                    pointers[left], sizes[left],
                    pointers[right], sizes[right])) {
                return false;
            }
        }
    }
    return true;
}

static bool certified_storage_disjoint(
    const NativeArcadePlayerPlacementPlan *plan,
    const NativeArcadePlayerPlacementPlan *storage_slot)
{
    const void *pointers[CERTIFIED_SLOT_COUNT];
    size_t sizes[CERTIFIED_SLOT_COUNT];
    if (!certified_slot_identities_valid(plan, storage_slot)) return false;
    certified_storage(plan, pointers, sizes);
    return storage_set_disjoint(pointers, sizes, CERTIFIED_SLOT_COUNT);
}

static bool prepare_slots_match(
    const NativeArcadePlayerPlacementPlan *plan,
    const NativeArcadeBody *body,
    const NativeArcadePlayerLifecycle *lifecycle,
    const NativeArcadeProgress *progress,
    const NativeArcadePlayerPlacementState *state,
    const NativeArcadeOccupancySnapshot *occupancy)
{
    return body == plan->_body_slot &&
           lifecycle == plan->_lifecycle_slot &&
           progress == plan->_progress_slot &&
           state == plan->_placement_state_slot &&
           occupancy == plan->_occupancy_slot;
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
        !bool_representation_valid(&result->target_valid) ||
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

static uint64_t hash_snapshot(
    uint64_t hash, const NativeCourseDynamicSnapshot *snapshot)
{
    size_t index;
    hash = hash_u64(hash, snapshot->sidecar_identity);
    hash = hash_u64(hash, snapshot->generation);
    hash = hash_u64(hash, snapshot->previous_generation);
    hash = hash_u64(hash, snapshot->geometry_epoch);
    hash = hash_u64(hash, snapshot->previous_geometry_epoch);
    for (index = 0; index < NATIVE_COURSE_DYNAMIC_WORD_COUNT; ++index) {
        hash = hash_u16(hash, snapshot->words[index]);
        hash = hash_u16(hash, snapshot->previous_words[index]);
    }
    return hash;
}

static uint64_t plan_seal(const NativeArcadePlayerPlacementPlan *plan)
{
    uint64_t hash = UINT64_C(14695981039346656037);
    if (plan->_authority_range_count >
        NATIVE_ARCADE_PLAYER_PLACEMENT_AUTHORITY_RANGES) {
        return 0;
    }
    hash = hash_u32(hash, UINT32_C(0x504C414E));
    hash = hash_u32(hash, plan->_schema);
    hash = hash_byte(hash, plan->_operation);
    hash = hash_byte(hash, plan->_transition);
    hash = hash_byte(hash, plan->_bound ? 1 : 0);
    hash = hash_byte(hash, plan->_pending ? 1 : 0);
    hash = hash_byte(hash, plan->_requires_layer_side_effect ? 1 : 0);
    hash = hash_byte(hash, plan->_target_valid ? 1 : 0);
    hash = hash_byte(hash, plan->_busy ? 1 : 0);
    hash = hash_byte(hash, plan->_runtime_race);
    hash = hash_byte(hash, plan->_authority_range_count);
    hash = hash_u16(hash, (uint16_t)plan->_scroll_axis);
    hash = hash_u32(hash, plan->_course_id);
    hash = hash_u16(hash, plan->_course_version_major);
    hash = hash_u16(hash, plan->_course_version_minor);
    hash = hash_u64(hash, plan->_course_content_hash);
    hash = hash_u64(hash, plan->_runtime_identity);
    hash = hash_u64(hash, plan->_dynamic_identity);
    hash = hash_u64(hash, plan->_tables_identity);
    hash = hash_u64(hash, plan->_respawn_identity);
    hash = hash_u32(hash, plan->_respawn_byte_count);
    hash = hash_u64(hash, (uint64_t)plan->_layer_context_size);
    hash = hash_u64(hash, (uint64_t)plan->_certified_layer_context_size);
    for (size_t index = 0; index < plan->_authority_range_count; ++index) {
        hash = hash_u64(hash, (uint64_t)plan->_authority_sizes[index]);
    }
    hash = hash_snapshot(hash, &plan->_snapshot);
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

static bool plan_boolean_representations_valid(
    const NativeArcadePlayerPlacementPlan *plan);

static bool authority_binding_valid(
    const NativeArcadePlayerPlacementPlan *plan,
    const NativeCourseAsset *course,
    const NativeArcadeRuntime *runtime,
    const NativeCourseDynamicRuntime *dynamic_runtime,
    const NativeArcadeRespawnTable **respawn_table)
{
    AuthorityGraphCursor cursor = {
        .match = plan,
    };
    const NativeArcadeRespawnTable *table;
    if (plan == NULL || !plan_boolean_representations_valid(plan) ||
        course == NULL || runtime == NULL ||
        dynamic_runtime == NULL || respawn_table == NULL ||
        plan->_schema != PLACEMENT_PLAN_SCHEMA || !plan->_bound ||
        plan->_seal == 0 || plan->_seal != plan_seal(plan) ||
        plan->_course != course || plan->_runtime != runtime ||
        plan->_dynamic_runtime != dynamic_runtime ||
        runtime->tables == NULL || runtime->dynamic == NULL ||
        !authority_graph(&cursor, course, runtime, dynamic_runtime)) {
        return false;
    }
    if (runtime->tables->respawn == NULL) return false;
    table = runtime->tables->respawn;
    if (runtime->race != plan->_runtime_race ||
        runtime->race > NATIVE_ARCADE_RACE_BEGINNER ||
        runtime->identity != plan->_runtime_identity ||
        runtime->course_id != plan->_course_id ||
        runtime->course_version_major != plan->_course_version_major ||
        runtime->course_version_minor != plan->_course_version_minor ||
        runtime->course_content_hash != plan->_course_content_hash ||
        runtime->dynamic_identity != plan->_dynamic_identity ||
        runtime->tables_identity != plan->_tables_identity ||
        runtime->dynamic != dynamic_runtime->sidecar ||
        runtime->dynamic_identity != dynamic_runtime->sidecar_identity ||
        runtime->tables->identity != plan->_tables_identity ||
        runtime->tables->race != plan->_runtime_race ||
        table != plan->_respawn_table ||
        table->identity != plan->_respawn_identity ||
        table->byte_count != plan->_respawn_byte_count ||
        course->course_id != plan->_course_id ||
        course->version_major != plan->_course_version_major ||
        course->version_minor != plan->_course_version_minor ||
        course->content_hash != plan->_course_content_hash ||
        dynamic_runtime->owner_count != runtime->dynamic->program_count ||
        dynamic_runtime->tick_phase >=
            NATIVE_COURSE_DYNAMIC_TICKS_PER_BODY) {
        return false;
    }
    *respawn_table = table;
    return true;
}

static bool bound_snapshot(
    const NativeCourseDynamicRuntime *runtime,
    NativeCourseDynamicSnapshot *snapshot)
{
    if (runtime == NULL || snapshot == NULL || runtime->sidecar == NULL ||
        runtime->sidecar_identity == 0 ||
        runtime->sidecar_identity != runtime->sidecar->identity ||
        runtime->owner_count != runtime->sidecar->program_count ||
        runtime->tick_phase >= NATIVE_COURSE_DYNAMIC_TICKS_PER_BODY) {
        return false;
    }
    snapshot->sidecar = runtime->sidecar;
    snapshot->sidecar_identity = runtime->sidecar_identity;
    snapshot->generation = runtime->generation;
    snapshot->previous_generation = runtime->previous_generation;
    snapshot->geometry_epoch = runtime->geometry_epoch;
    snapshot->previous_geometry_epoch = runtime->previous_geometry_epoch;
    memcpy(snapshot->words, runtime->words, sizeof(snapshot->words));
    memcpy(snapshot->previous_words, runtime->previous_words,
           sizeof(snapshot->previous_words));
    return true;
}

static bool plan_zero_initialized(
    const NativeArcadePlayerPlacementPlan *plan)
{
    const unsigned char *bytes = (const unsigned char *)plan;
    size_t index;
    for (index = 0; index < sizeof(*plan); ++index) {
        if (bytes[index] != 0) return false;
    }
    return true;
}

static bool bool_representation_valid(const bool *value)
{
    bool false_value = false;
    bool true_value = true;
    unsigned char bytes[sizeof(bool)];
    unsigned char false_bytes[sizeof(bool)];
    unsigned char true_bytes[sizeof(bool)];
    memcpy(bytes, value, sizeof(bytes));
    memcpy(false_bytes, &false_value, sizeof(false_bytes));
    memcpy(true_bytes, &true_value, sizeof(true_bytes));
    return memcmp(bytes, false_bytes, sizeof(bytes)) == 0 ||
           memcmp(bytes, true_bytes, sizeof(bytes)) == 0;
}

static bool occupancy_boolean_representations_valid(
    const NativeArcadeOccupancySnapshot *occupancy)
{
    size_t index;
    for (index = 0; index < NATIVE_ARCADE_OCCUPANCY_PLAYER_SLOTS; ++index) {
        if (!bool_representation_valid(
                &occupancy->players[index].present)) {
            return false;
        }
    }
    for (index = 0; index < NATIVE_ARCADE_OCCUPANCY_STEELIE_SLOTS; ++index) {
        if (!bool_representation_valid(
                &occupancy->steelies[index].present)) {
            return false;
        }
    }
    for (index = 0; index < NATIVE_ARCADE_OCCUPANCY_SLINKY_SLOTS; ++index) {
        if (!bool_representation_valid(
                &occupancy->slinkies[index].present)) {
            return false;
        }
    }
    return true;
}

static bool plan_boolean_representations_valid(
    const NativeArcadePlayerPlacementPlan *plan)
{
    return bool_representation_valid(&plan->_bound) &&
           bool_representation_valid(&plan->_pending) &&
           bool_representation_valid(&plan->_requires_layer_side_effect) &&
           bool_representation_valid(&plan->_target_valid) &&
           bool_representation_valid(&plan->_busy) &&
           bool_representation_valid(
               &plan->_before_lifecycle.recovery_active) &&
           bool_representation_valid(
               &plan->_prepared_lifecycle.recovery_active);
}

static bool idle_capability_valid(
    const NativeArcadePlayerPlacementPlan *plan)
{
    const NativeArcadeRespawnTable *table;
    return plan != NULL && plan_boolean_representations_valid(plan) &&
           plan->_bound && !plan->_pending && !plan->_busy &&
           authority_binding_valid(
               plan, plan->_course, plan->_runtime,
               plan->_dynamic_runtime, &table) &&
           certified_storage_disjoint(plan, plan) &&
           table == plan->_respawn_table;
}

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
    size_t layer_context_size)
{
    NativeArcadePlayerPlacementPlan next;
    NativeCourseDynamicSnapshot snapshot;
    const NativeArcadeRespawnTable *table;
    AuthorityGraphCursor cursor;
    const void *protected_pointers[CERTIFIED_SLOT_COUNT];
    size_t protected_sizes[CERTIFIED_SLOT_COUNT];
    if (plan == NULL ||
        (!plan_zero_initialized(plan) && !idle_capability_valid(plan)) ||
        course == NULL || runtime == NULL || dynamic_runtime == NULL ||
        body_slot == NULL || lifecycle_slot == NULL ||
        progress_slot == NULL || placement_state_slot == NULL ||
        occupancy_slot == NULL || result_slot == NULL ||
        layer_context_slot == NULL || layer_context_size == 0) {
        return false;
    }
    memset(&next, 0, sizeof(next));
    next._schema = PLACEMENT_PLAN_SCHEMA;
    next._bound = true;
    next._course = course;
    next._runtime = runtime;
    next._dynamic_runtime = dynamic_runtime;
    next._body_slot = body_slot;
    next._lifecycle_slot = lifecycle_slot;
    next._progress_slot = progress_slot;
    next._placement_state_slot = placement_state_slot;
    next._occupancy_slot = occupancy_slot;
    next._result_slot = result_slot;
    next._layer_context_slot = layer_context_slot;
    next._layer_context_size = layer_context_size;
    next._certified_plan_slot = plan;
    next._certified_body_slot = body_slot;
    next._certified_lifecycle_slot = lifecycle_slot;
    next._certified_progress_slot = progress_slot;
    next._certified_placement_state_slot = placement_state_slot;
    next._certified_occupancy_slot = occupancy_slot;
    next._certified_result_slot = result_slot;
    next._certified_layer_context_slot = layer_context_slot;
    next._certified_layer_context_size = layer_context_size;
    next._runtime_race = runtime->race;
    next._course_id = course->course_id;
    next._course_version_major = course->version_major;
    next._course_version_minor = course->version_minor;
    next._course_content_hash = course->content_hash;
    next._runtime_identity = runtime->identity;
    next._dynamic_identity = runtime->dynamic_identity;
    next._tables_identity = runtime->tables_identity;
    certified_storage(&next, protected_pointers, protected_sizes);
    /* The capability is published into plan, not this local working copy. */
    protected_pointers[CERTIFIED_PLAN_SLOT] = plan;
    if (!storage_set_disjoint(
            protected_pointers, protected_sizes, CERTIFIED_SLOT_COUNT) ||
        !binding_values(
            course, runtime, dynamic_runtime, &snapshot, &table)) {
        return false;
    }
    next._respawn_table = table;
    next._respawn_identity = table->identity;
    next._respawn_byte_count = table->byte_count;
    cursor = (AuthorityGraphCursor){
        .capture = &next,
        .protected_pointers = protected_pointers,
        .protected_sizes = protected_sizes,
        .protected_count = CERTIFIED_SLOT_COUNT,
    };
    if (!authority_graph(&cursor, course, runtime, dynamic_runtime)) {
        return false;
    }
    next._seal = plan_seal(&next);
    *plan = next;
    return true;
}

static bool plan_valid(const NativeArcadePlayerPlacementPlan *plan,
                       const NativeArcadePlayerPlacementPlan *storage_slot,
                       bool expected_busy)
{
    const NativeArcadeRespawnTable *table;
    NativeCourseDynamicSnapshot fresh_snapshot;
    bool placement;
    if (plan == NULL || !plan_boolean_representations_valid(plan) ||
        plan->_schema != PLACEMENT_PLAN_SCHEMA ||
        !plan->_bound || !plan->_pending ||
        plan->_seal == 0 || plan->_seal != plan_seal(plan) ||
        plan->_busy != expected_busy ||
        (plan->_operation != PLAN_OPERATION_MODE4 &&
         plan->_operation != PLAN_OPERATION_HOLD) ||
        plan->_transition <= NATIVE_ARCADE_PLAYER_PLACEMENT_INVALID ||
        plan->_transition >= NATIVE_ARCADE_PLAYER_PLACEMENT_TRANSITION_COUNT ||
        !certified_storage_disjoint(plan, storage_slot) ||
        !authority_binding_valid(
            plan, plan->_course, plan->_runtime,
            plan->_dynamic_runtime, &table) ||
        !bound_snapshot(plan->_dynamic_runtime, &fresh_snapshot) ||
        table != plan->_respawn_table ||
        plan->_course->course_id != plan->_course_id ||
        plan->_course->version_major != plan->_course_version_major ||
        plan->_course->version_minor != plan->_course_version_minor ||
        plan->_course->content_hash != plan->_course_content_hash ||
        plan->_runtime->identity != plan->_runtime_identity ||
        plan->_runtime->dynamic_identity != plan->_dynamic_identity ||
        plan->_runtime->tables_identity != plan->_tables_identity ||
        table->identity != plan->_respawn_identity ||
        table->byte_count != plan->_respawn_byte_count ||
        plan->_snapshot.sidecar != plan->_runtime->dynamic ||
        !snapshot_equal(&fresh_snapshot, &plan->_snapshot)) {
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

static bool certified_slot_identities_equal(
    const NativeArcadePlayerPlacementPlan *left,
    const NativeArcadePlayerPlacementPlan *right)
{
    return left->_body_slot == right->_body_slot &&
           left->_lifecycle_slot == right->_lifecycle_slot &&
           left->_progress_slot == right->_progress_slot &&
           left->_placement_state_slot == right->_placement_state_slot &&
           left->_occupancy_slot == right->_occupancy_slot &&
           left->_result_slot == right->_result_slot &&
           left->_layer_context_slot == right->_layer_context_slot &&
           left->_layer_context_size == right->_layer_context_size &&
           left->_certified_plan_slot == right->_certified_plan_slot &&
           left->_certified_body_slot == right->_certified_body_slot &&
           left->_certified_lifecycle_slot ==
               right->_certified_lifecycle_slot &&
           left->_certified_progress_slot ==
               right->_certified_progress_slot &&
           left->_certified_placement_state_slot ==
               right->_certified_placement_state_slot &&
           left->_certified_occupancy_slot ==
               right->_certified_occupancy_slot &&
           left->_certified_result_slot ==
               right->_certified_result_slot &&
           left->_certified_layer_context_slot ==
               right->_certified_layer_context_slot &&
           left->_certified_layer_context_size ==
               right->_certified_layer_context_size;
}

bool native_arcade_player_placement_plan_view(
    const NativeArcadePlayerPlacementPlan *plan,
    NativeArcadePlayerPlacementPreparedView *view)
{
    NativeArcadePlayerPlacementPreparedView next;
    if (view == NULL || !plan_valid(plan, plan, false)) return false;
    next.body = &plan->_prepared_body;
    next.lifecycle = &plan->_prepared_lifecycle;
    next.progress = &plan->_prepared_progress;
    next.state = &plan->_prepared_state;
    next.target = plan->_target_valid ? &plan->_target : NULL;
    next.transition = plan->_transition;
    next.target_valid = plan->_target_valid;
    next.requires_layer_side_effect = plan->_requires_layer_side_effect;
    next.runtime_race = plan->_runtime_race;
    next.runtime_identity = plan->_runtime_identity;
    next.tables_identity = plan->_tables_identity;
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

typedef struct PlacementOverlayContext {
    const NativeCourseDynamicSnapshot *snapshot;
    const NativeCourseAsset *course;
} PlacementOverlayContext;

static NativeCourseCornerOverlayResult placement_overlay_lookup(
    const void *context, uint32_t patch_id, uint32_t cell_index,
    uint8_t corner_index, int32_t *delta_q)
{
    const PlacementOverlayContext *binding = context;
    const NativeCourseDynamicSnapshot *snapshot;
    const NativeCourseDynamicSidecar *sidecar;
    size_t binding_index;
    if (binding == NULL || binding->snapshot == NULL || delta_q == NULL) {
        return NATIVE_COURSE_CORNER_UNRESOLVED;
    }
    snapshot = binding->snapshot;
    sidecar = snapshot->sidecar;
    for (binding_index = 0; binding_index < sidecar->binding_count;
         ++binding_index) {
        const NativeCourseDynamicCornerBinding *corner =
            &sidecar->bindings[binding_index];
        size_t variant_index;
        if (corner->patch_id != patch_id ||
            corner->cell_index != cell_index ||
            corner->corner_index != corner_index) {
            continue;
        }
        for (variant_index = 0; variant_index < corner->variant_count;
             ++variant_index) {
            const NativeCourseDynamicCornerVariant *variant =
                &sidecar->variants[corner->variant_offset + variant_index];
            if (variant->raw_word == snapshot->words[corner->word_index]) {
                *delta_q = variant->delta_q;
                return NATIVE_COURSE_CORNER_VALUE;
            }
        }
        return NATIVE_COURSE_CORNER_UNRESOLVED;
    }
    return NATIVE_COURSE_CORNER_UNBOUND;
}

static bool placement_overlay_validate(
    const NativeCourseCornerOverlay *overlay,
    const NativeCourseAsset *course)
{
    const PlacementOverlayContext *binding;
    const NativeCourseDynamicSnapshot *snapshot;
    const NativeCourseDynamicSidecar *sidecar;
    if (overlay == NULL || overlay->context == NULL ||
        overlay->lookup != placement_overlay_lookup ||
        overlay->validate_current != placement_overlay_validate) {
        return false;
    }
    binding = overlay->context;
    snapshot = binding->snapshot;
    if (course == NULL || course != binding->course || snapshot == NULL ||
        snapshot->sidecar == NULL) {
        return false;
    }
    sidecar = snapshot->sidecar;
    return overlay->identity == snapshot->sidecar_identity &&
           overlay->generation == snapshot->geometry_epoch &&
           snapshot->sidecar_identity == sidecar->identity &&
           course->content_hash == sidecar->asset_content_hash &&
           course->course_id == sidecar->course_id &&
           course->version_major == sidecar->asset_version_major &&
           course->version_minor == sidecar->asset_version_minor;
}

static NativeCourseCornerOverlay placement_overlay_current(
    const NativeCourseDynamicSnapshot *snapshot,
    const NativeCourseAsset *course,
    PlacementOverlayContext *context)
{
    NativeCourseCornerOverlay overlay;
    context->snapshot = snapshot;
    context->course = course;
    overlay.context = context;
    overlay.lookup = placement_overlay_lookup;
    overlay.identity = snapshot->sidecar_identity;
    overlay.generation = snapshot->geometry_epoch;
    overlay.validate_current = placement_overlay_validate;
    return overlay;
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
    const NativeCourseDynamicRuntime *dynamic_runtime,
    const NativeArcadeRespawnTable *table,
    int16_t scroll_axis)
{
    plan->_schema = PLACEMENT_PLAN_SCHEMA;
    plan->_bound = true;
    plan->_pending = true;
    plan->_operation = operation;
    plan->_transition = transition;
    plan->_requires_layer_side_effect = requires_layer_side_effect;
    plan->_target_valid = requires_layer_side_effect;
    plan->_busy = false;
    plan->_scroll_axis = scroll_axis;
    plan->_course = course;
    plan->_runtime = runtime;
    plan->_dynamic_runtime = dynamic_runtime;
    plan->_respawn_table = table;
    plan->_course_id = course->course_id;
    plan->_course_version_major = course->version_major;
    plan->_course_version_minor = course->version_minor;
    plan->_course_content_hash = course->content_hash;
    plan->_runtime_identity = runtime->identity;
    plan->_dynamic_identity = runtime->dynamic_identity;
    plan->_tables_identity = runtime->tables_identity;
    plan->_respawn_identity = table->identity;
    plan->_respawn_byte_count = table->byte_count;
    plan->_seal = plan_seal(plan);
}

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
    NativeArcadePlayerPlacementPlan *plan)
{
    const NativeArcadeRespawnTable *table;
    NativeArcadeRespawnOccupancy respawn_occupancy;
    NativeArcadePlayerPlacementPlan next;
    NativeCourseDynamicSnapshot snapshot;
    PlacementOverlayContext overlay_context;
    NativeCourseCornerOverlay current_overlay;

    if (body == NULL || lifecycle == NULL || progress == NULL ||
        state == NULL || course == NULL || runtime == NULL ||
        dynamic_runtime == NULL || occupancy == NULL || plan == NULL ||
        !plan_boolean_representations_valid(plan) ||
        plan->_busy || plan->_pending ||
        !prepare_slots_match(
            plan, body, lifecycle, progress, state, occupancy) ||
        !bool_representation_valid(&lifecycle->recovery_active) ||
        !occupancy_boolean_representations_valid(occupancy) ||
        body->layer != progress->live_layer ||
        !lifecycle_placement_input_valid(body, lifecycle) ||
        !authority_binding_valid(
            plan, course, runtime, dynamic_runtime, &table) ||
        !bound_snapshot(dynamic_runtime, &snapshot) ||
        !native_arcade_occupancy_respawn_view(
            occupancy, body->index, &respawn_occupancy)) {
        return false;
    }
    next = *plan;
    next._snapshot = snapshot;
    current_overlay = placement_overlay_current(
        &next._snapshot, course, &overlay_context);
    next._before_body = *body;
    next._before_lifecycle = *lifecycle;
    next._before_progress = *progress;
    next._before_state = *state;
    next._prepared_body = *body;
    next._prepared_lifecycle = *lifecycle;
    next._prepared_progress = *progress;
    next._prepared_state = *state;
    memset(&next._target, 0, sizeof(next._target));
    if (!prepare_placement_prefix(
            &next._prepared_body, &next._prepared_lifecycle,
            &next._prepared_progress, &next._prepared_state,
            course, &current_overlay, table, &respawn_occupancy,
            scroll_axis, &next._target)) {
        return false;
    }
    fill_plan_binding(
        &next, PLAN_OPERATION_MODE4,
        NATIVE_ARCADE_PLAYER_PLACEMENT_PLACED, true,
        course, runtime, dynamic_runtime, table, scroll_axis);
    if (!plan_valid(&next, plan, false)) return false;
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
    const NativeCourseDynamicRuntime *dynamic_runtime,
    const NativeArcadeOccupancySnapshot *occupancy,
    int16_t scroll_axis,
    NativeArcadePlayerPlacementPlan *plan)
{
    const NativeArcadeRespawnTable *table;
    NativeArcadeRespawnOccupancy respawn_occupancy;
    NativeArcadePlayerPlacementPlan next;
    NativeCourseDynamicSnapshot snapshot;
    PlacementOverlayContext overlay_context;
    NativeCourseCornerOverlay current_overlay;
    unsigned remaining;
    uint8_t transition;
    bool placement = false;

    if (body == NULL || lifecycle == NULL || progress == NULL ||
        state == NULL || course == NULL || runtime == NULL ||
        dynamic_runtime == NULL || occupancy == NULL || plan == NULL ||
        !plan_boolean_representations_valid(plan) ||
        plan->_busy || plan->_pending ||
        !prepare_slots_match(
            plan, body, lifecycle, progress, state, occupancy) ||
        !bool_representation_valid(&lifecycle->recovery_active) ||
        !occupancy_boolean_representations_valid(occupancy) ||
        body->layer != progress->live_layer ||
        !native_arcade_player_lifecycle_valid(body, lifecycle) ||
        body->active == NATIVE_ARCADE_BODY_ABSENT ||
        body->state != NATIVE_ARCADE_MARBLE_RESPAWNING ||
        body->velocity_x != 0 || body->velocity_y != 0 ||
        body->velocity_z != 0 || body->counter_56 != 0 ||
        body->support != NATIVE_ARCADE_SUPPORT_GROUNDED ||
        body->surface_tag != 0 ||
        !authority_binding_valid(
            plan, course, runtime, dynamic_runtime, &table) ||
        !bound_snapshot(dynamic_runtime, &snapshot) ||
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

    next = *plan;
    next._snapshot = snapshot;
    current_overlay = placement_overlay_current(
        &next._snapshot, course, &overlay_context);
    next._before_body = *body;
    next._before_lifecycle = *lifecycle;
    next._before_progress = *progress;
    next._before_state = *state;
    next._prepared_body = *body;
    next._prepared_lifecycle = *lifecycle;
    next._prepared_progress = *progress;
    next._prepared_state = *state;
    memset(&next._target, 0, sizeof(next._target));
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
                course, &current_overlay, table, &respawn_occupancy,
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
                      course, runtime, dynamic_runtime, table, scroll_axis);
    if (!plan_valid(&next, plan, false)) return false;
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

static bool output_storage_disjoint(
    const NativeArcadePlayerPlacementPlan *plan,
    const NativeArcadeBody *body,
    const NativeArcadePlayerLifecycle *lifecycle,
    const NativeArcadeProgress *progress,
    const NativeArcadePlayerPlacementState *state,
    const NativeArcadePlayerPlacementResult *result)
{
    const void *pointers[] = {
        plan, body, lifecycle, progress, state, result,
    };
    const size_t sizes[] = {
        sizeof(*plan), sizeof(*body), sizeof(*lifecycle),
        sizeof(*progress), sizeof(*state), sizeof(*result),
    };
    size_t left;
    size_t right;
    for (left = 0; left < sizeof(pointers) / sizeof(pointers[0]); ++left) {
        for (right = left + 1;
             right < sizeof(pointers) / sizeof(pointers[0]); ++right) {
            if (storage_ranges_overlap(
                    pointers[left], sizes[left],
                    pointers[right], sizes[right])) {
                return false;
            }
        }
    }
    return true;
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

static void consume_pending_operation(
    NativeArcadePlayerPlacementPlan *plan)
{
    plan->_operation = 0;
    plan->_transition = 0;
    plan->_pending = false;
    plan->_requires_layer_side_effect = false;
    plan->_target_valid = false;
    plan->_busy = false;
    plan->_scroll_axis = 0;
    memset(&plan->_snapshot, 0, sizeof(plan->_snapshot));
    memset(&plan->_before_body, 0, sizeof(plan->_before_body));
    memset(&plan->_before_lifecycle, 0, sizeof(plan->_before_lifecycle));
    memset(&plan->_before_progress, 0, sizeof(plan->_before_progress));
    memset(&plan->_before_state, 0, sizeof(plan->_before_state));
    memset(&plan->_prepared_body, 0, sizeof(plan->_prepared_body));
    memset(&plan->_prepared_lifecycle, 0,
           sizeof(plan->_prepared_lifecycle));
    memset(&plan->_prepared_progress, 0, sizeof(plan->_prepared_progress));
    memset(&plan->_prepared_state, 0, sizeof(plan->_prepared_state));
    memset(&plan->_target, 0, sizeof(plan->_target));
    plan->_seal = plan_seal(plan);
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
    NativeArcadePlayerPlacementResult result_before;
    bool callback_ok;
    bool plan_untouched;
    bool inputs_untouched;

    if (plan == NULL || body == NULL || lifecycle == NULL ||
        progress == NULL || state == NULL || result == NULL ||
        !output_storage_disjoint(
            plan, body, lifecycle, progress, state, result) ||
        body != plan->_body_slot ||
        lifecycle != plan->_lifecycle_slot ||
        progress != plan->_progress_slot ||
        state != plan->_placement_state_slot ||
        result != plan->_result_slot ||
        !plan_valid(plan, plan, false) ||
        !bool_representation_valid(&lifecycle->recovery_active) ||
        !public_inputs_match_plan(plan, body, lifecycle, progress, state) ||
        (plan->_requires_layer_side_effect && layer_side_effect == NULL) ||
        (plan->_requires_layer_side_effect &&
         layer_side_effect_context != plan->_layer_context_slot) ||
        (!plan->_requires_layer_side_effect &&
         (layer_side_effect != NULL || layer_side_effect_context != NULL))) {
        return false;
    }

    if (plan->_requires_layer_side_effect) {
        result_before = *result;
        pending = *plan;
        view.body = &plan->_prepared_body;
        view.lifecycle = &plan->_prepared_lifecycle;
        view.progress = &plan->_prepared_progress;
        view.state = &plan->_prepared_state;
        view.target = &plan->_target;
        view.transition = plan->_transition;
        view.target_valid = true;
        view.requires_layer_side_effect = true;
        view.runtime_race = plan->_runtime_race;
        view.runtime_identity = plan->_runtime_identity;
        view.tables_identity = plan->_tables_identity;
        plan->_busy = true;
        plan->_seal = plan_seal(plan);
        callback_ok = layer_side_effect(layer_side_effect_context, &view);
        plan_untouched = plan_valid(plan, plan, true) &&
                         certified_slot_identities_equal(plan, &pending);
        inputs_untouched = public_inputs_match_plan(
            &pending, body, lifecycle, progress, state);
        *plan = pending;
        if (!inputs_untouched) {
            restore_public_inputs(&pending, body, lifecycle, progress, state);
        }
        if (!callback_ok || !plan_untouched || !inputs_untouched ||
            !plan_valid(plan, plan, false)) {
            *result = result_before;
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
        if (plan->_requires_layer_side_effect) {
            *result = result_before;
        }
        return false;
    }
    *body = next_body;
    *lifecycle = next_lifecycle;
    *progress = next_progress;
    *state = next_state;
    *result = next_result;
    consume_pending_operation(plan);
    return true;
}
