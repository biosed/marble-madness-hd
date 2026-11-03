#include "native_arcade_player_placement.h"

#include <limits.h>
#include <string.h>

enum {
    RAW_HOLD_ORDINARY = 0x64,
    RAW_HOLD_SPECIAL = 0x65,
};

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

    /* The Slinky transaction owns the state-7 pairing.  Mode 4 itself may be
     * called synchronously on that already-validated state without making
     * state 7 a generally valid lifecycle input. */
    if (body->state != NATIVE_ARCADE_MARBLE_SWALLOWED ||
        lifecycle->recovery_active) {
        return false;
    }
    ordinary = *body;
    ordinary.state = NATIVE_ARCADE_MARBLE_NORMAL;
    return native_arcade_player_lifecycle_valid(&ordinary, lifecycle);
}

static bool overlay_current_for_course(
    const NativeCourseAsset *course,
    const NativeCourseCornerOverlay *overlay)
{
    return course != NULL &&
           (overlay == NULL ||
            (overlay->validate_current != NULL &&
             overlay->validate_current(overlay, course)));
}

static bool placement_result_target_valid(
    const NativeArcadeRespawnTarget *target)
{
    if (target->source == NATIVE_ARCADE_RESPAWN_TOTAL_FAILURE) {
        return target->record_index == -1 && target->word_x == 0 &&
               target->word_y == 0 && target->position_x == 0 &&
               target->position_y == 0 && target->layer == UINT8_C(0xFF);
    }
    return (target->source == NATIVE_ARCADE_RESPAWN_NEAREST ||
            target->source == NATIVE_ARCADE_RESPAWN_FALLBACK) &&
           target->record_index >= 0;
}

bool native_arcade_player_placement_result_valid(
    const NativeArcadePlayerPlacementResult *result)
{
    if (result == NULL ||
        result->transition <= NATIVE_ARCADE_PLAYER_PLACEMENT_INVALID ||
        result->transition >= NATIVE_ARCADE_PLAYER_PLACEMENT_TRANSITION_COUNT) {
        return false;
    }
    if (result->transition == NATIVE_ARCADE_PLAYER_PLACEMENT_PLACED ||
        result->transition == NATIVE_ARCADE_PLAYER_PLACEMENT_RETRIED) {
        return result->target_valid &&
               placement_result_target_valid(&result->target) &&
               (result->cue ==
                    NATIVE_ARCADE_PLAYER_PLACEMENT_CUE_SPECIAL ||
                result->cue ==
                    NATIVE_ARCADE_PLAYER_PLACEMENT_CUE_ORDINARY) &&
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
    int16_t cross;
    int16_t progress;
    uint32_t current;
    uint32_t next;
    int32_t sum = (int32_t)x + (int32_t)y;
    uint16_t cross_bits = (uint16_t)y - (uint16_t)x + UINT16_C(0x88);
    uint16_t progress_bits = (uint16_t)scroll_axis + (uint16_t)z +
                             UINT16_C(0x54) -
                             (uint16_t)arithmetic_half(sum);

    cross = signed_word(cross_bits);
    progress = signed_word(progress_bits);
    current = packed_projection(state->projection_cross_1e,
                                lifecycle->fatal_selector_20);
    next = packed_projection(cross, progress);

    if (next != current && next != 0) {
        lifecycle->hold_26 = lifecycle->hold_22;
        lifecycle->hold_22 = current;
        unpack_projection(next, &state->projection_cross_1e,
                          &lifecycle->fatal_selector_20);
    }
}

static bool target_floor(
    const NativeCourseAsset *course,
    const NativeCourseCornerOverlay *current_overlay,
    const NativeArcadeRespawnTarget *target,
    int32_t *floor_z)
{
    if (!overlay_current_for_course(course, current_overlay) ||
        floor_z == NULL) {
        return false;
    }
    /* The ROM's exhausted selector leaves the terrain-cache position at zero.
     * Its negative transformed neighborhood takes the zero-fill path, so this
     * result is independent of course corners and dynamic words. */
    if (target->source == NATIVE_ARCADE_RESPAWN_TOTAL_FAILURE) {
        *floor_z = 0;
        return true;
    }
    return native_course_arcade_floor_z(
        course, current_overlay, target->word_x, target->word_y, floor_z);
}

static bool place_on_copies(
    NativeArcadeBody *body,
    NativeArcadePlayerLifecycle *lifecycle,
    NativeArcadeProgress *progress,
    NativeArcadePlayerPlacementState *state,
    const NativeCourseAsset *course,
    const NativeCourseCornerOverlay *current_overlay,
    const NativeArcadeRespawnTable *respawn_table,
    const NativeArcadeRespawnOccupancy *occupancy,
    int16_t scroll_axis,
    NativeArcadePlayerPlacementTransition transition,
    NativeArcadePlayerPlacementResult *result)
{
    NativeArcadeRespawnQuery query;
    NativeArcadeRespawnTarget target;
    int32_t floor_z;
    uint8_t cue;

    query.saved_cell_x = progress->saved_cell_x;
    query.saved_cell_y = progress->saved_cell_y;
    query.saved_layer = progress->saved_layer;
    if (!native_arcade_respawn_select(
            respawn_table->bytes, respawn_table->byte_count,
            &query, occupancy, &target) ||
        !placement_result_target_valid(&target) ||
        !target_floor(course, current_overlay, &target, &floor_z)) {
        return false;
    }

    /* The floor is proved before either raw layer byte is changed. */
    body->x = target.position_x;
    body->y = target.position_y;
    body->z = floor_z;
    native_arcade_progress_place(progress, target.layer);
    body->layer = target.layer;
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
    cue = body->counter_57 == RAW_HOLD_SPECIAL
              ? NATIVE_ARCADE_PLAYER_PLACEMENT_CUE_SPECIAL
              : NATIVE_ARCADE_PLAYER_PLACEMENT_CUE_ORDINARY;
    lifecycle->animation = NATIVE_ARCADE_PLAYER_ANIMATION_NONE;
    lifecycle->animation_cursor = 0;
    lifecycle->recovery_active = false;
    body->state = NATIVE_ARCADE_MARBLE_RESPAWNING;
    state->placement_counter_d2 =
        (uint16_t)(state->placement_counter_d2 + UINT16_C(1));

    memset(result, 0, sizeof(*result));
    result->transition = (uint8_t)transition;
    result->cue = cue;
    result->target_valid = true;
    result->target = target;
    return native_arcade_player_lifecycle_valid(body, lifecycle) &&
           native_arcade_player_placement_result_valid(result);
}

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
    NativeArcadePlayerPlacementResult *result)
{
    NativeArcadeBody next_body;
    NativeArcadePlayerLifecycle next_lifecycle;
    NativeArcadeProgress next_progress;
    NativeArcadePlayerPlacementState next_state;
    NativeArcadePlayerPlacementResult next_result;
    NativeArcadeRespawnOccupancy respawn_occupancy;

    if (body == NULL || lifecycle == NULL || progress == NULL ||
        state == NULL || result == NULL ||
        body->layer != progress->live_layer ||
        !lifecycle_placement_input_valid(body, lifecycle) ||
        !native_arcade_respawn_descriptor_valid(respawn_table) ||
        !native_arcade_occupancy_respawn_view(
            occupancy, body->index, &respawn_occupancy)) {
        return false;
    }
    next_body = *body;
    next_lifecycle = *lifecycle;
    next_progress = *progress;
    next_state = *state;
    if (!place_on_copies(
            &next_body, &next_lifecycle, &next_progress, &next_state,
            course, current_overlay, respawn_table, &respawn_occupancy,
            scroll_axis, NATIVE_ARCADE_PLAYER_PLACEMENT_PLACED,
            &next_result)) {
        return false;
    }
    *body = next_body;
    *lifecycle = next_lifecycle;
    *progress = next_progress;
    *state = next_state;
    *result = next_result;
    return true;
}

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
    NativeArcadePlayerPlacementResult *result)
{
    NativeArcadeBody next_body;
    NativeArcadePlayerLifecycle next_lifecycle;
    NativeArcadeProgress next_progress;
    NativeArcadePlayerPlacementState next_state;
    NativeArcadePlayerPlacementResult next_result;
    NativeArcadeRespawnOccupancy respawn_occupancy;
    unsigned remaining;

    if (body == NULL || lifecycle == NULL || progress == NULL ||
        state == NULL || result == NULL || course == NULL ||
        body->layer != progress->live_layer ||
        !native_arcade_player_lifecycle_valid(body, lifecycle) ||
        body->active == NATIVE_ARCADE_BODY_ABSENT ||
        body->state != NATIVE_ARCADE_MARBLE_RESPAWNING ||
        body->velocity_x != 0 || body->velocity_y != 0 ||
        body->velocity_z != 0 || body->counter_56 != 0 ||
        body->support != NATIVE_ARCADE_SUPPORT_GROUNDED ||
        body->surface_tag != 0 ||
        !native_arcade_respawn_descriptor_valid(respawn_table) ||
        !overlay_current_for_course(course, current_overlay) ||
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

    next_body = *body;
    next_lifecycle = *lifecycle;
    next_progress = *progress;
    next_state = *state;
    memset(&next_result, 0, sizeof(next_result));
    if (remaining != 0) --remaining;
    next_body.counter_57 = (int8_t)remaining;
    if (remaining != 0) {
        next_result.transition = NATIVE_ARCADE_PLAYER_PLACEMENT_HOLDING;
        next_result.hold_bodies_remaining = (uint8_t)remaining;
    } else if (native_arcade_respawn_occupied(
                   &respawn_occupancy,
                   signed_high_word(next_body.x),
                   signed_high_word(next_body.y),
                   NATIVE_ARCADE_RESPAWN_HOLD_END_RADIUS)) {
        next_body.counter_57 = RAW_HOLD_SPECIAL;
        if (!place_on_copies(
                &next_body, &next_lifecycle, &next_progress, &next_state,
                course, current_overlay, respawn_table, &respawn_occupancy,
                scroll_axis, NATIVE_ARCADE_PLAYER_PLACEMENT_RETRIED,
                &next_result)) {
            return false;
        }
    } else {
        next_body.velocity_x = 0;
        next_body.velocity_y = 0;
        next_body.state = NATIVE_ARCADE_MARBLE_NORMAL;
        next_result.transition = NATIVE_ARCADE_PLAYER_PLACEMENT_RELEASED;
    }

    if (!native_arcade_player_lifecycle_valid(&next_body, &next_lifecycle) ||
        !native_arcade_player_placement_result_valid(&next_result)) {
        return false;
    }
    *body = next_body;
    *lifecycle = next_lifecycle;
    *progress = next_progress;
    *state = next_state;
    *result = next_result;
    return true;
}
