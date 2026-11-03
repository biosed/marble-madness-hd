#include "native_arcade_stream.h"

#include <limits.h>
#include <stddef.h>
#include <string.h>

enum {
    STREAM_LOW_OUTER = 24,
    STREAM_LOW_INNER = 56,
    STREAM_LOW_DEAD = 72,
    STREAM_LOW_STOP = 88,
    STREAM_HIGH_STOP = 152,
    STREAM_HIGH_DEAD = 168,
    STREAM_HIGH_INNER = 184,
    STREAM_HIGH_OUTER = 216,
    STREAM_PHASE_MASK = 511,
};

static int32_t bits_to_i32(uint32_t bits)
{
    if (bits <= (uint32_t)INT32_MAX) {
        return (int32_t)bits;
    }
    return -1 - (int32_t)(UINT32_MAX - bits);
}

static int16_t bits_to_i16(uint16_t bits)
{
    if (bits <= (uint16_t)INT16_MAX) {
        return (int16_t)bits;
    }
    return (int16_t)((int32_t)bits - INT32_C(0x10000));
}

static int8_t bits_to_i8(uint8_t bits)
{
    if (bits <= (uint8_t)INT8_MAX) {
        return (int8_t)bits;
    }
    return (int8_t)((int16_t)bits - INT16_C(0x100));
}

static int32_t arithmetic_shift_right_i32(int32_t value, unsigned shift)
{
    uint32_t bits;

    if (shift == 0) {
        return value;
    }
    if (shift >= 32) {
        return value < 0 ? -1 : 0;
    }
    bits = (uint32_t)value >> shift;
    if (value < 0) {
        bits |= UINT32_MAX << (32 - shift);
    }
    return bits_to_i32(bits);
}

static int16_t wrap_i16(int32_t value)
{
    return bits_to_i16((uint16_t)(uint32_t)value);
}

static int32_t abs_68010_i32(int32_t value)
{
    uint32_t bits = (uint32_t)value;

    if (value < 0) {
        bits = UINT32_C(0) - bits;
    }
    return bits_to_i32(bits);
}

static bool speed_valid(int8_t speed)
{
    return speed == 0 || speed == 1 || speed == 2 || speed == 4;
}

static bool controller_valid(const NativeArcadeStreamController *controller)
{
    if (controller == NULL || controller->phase > STREAM_PHASE_MASK ||
        controller->direction < -1 || controller->direction > 1 ||
        !speed_valid(controller->speed)) {
        return false;
    }
    return !controller->active || controller->direction != 0;
}

NativeArcadeStreamSpec native_arcade_stream_practice_spec(void)
{
    const NativeArcadeStreamSpec spec = {
        -16144, 360, NATIVE_ARCADE_STREAM_RAW_Z_ORIGIN,
        NATIVE_ARCADE_STREAM_SELECT_MIN,
    };
    return spec;
}

NativeArcadeStreamSpec native_arcade_stream_beginner_spec(void)
{
    const NativeArcadeStreamSpec spec = {
        -16152, 920, NATIVE_ARCADE_STREAM_RAW_Z_ORIGIN,
        NATIVE_ARCADE_STREAM_SELECT_MIN,
    };
    return spec;
}

bool native_arcade_stream_spec_valid(const NativeArcadeStreamSpec *spec)
{
    int32_t axis_max;

    if (spec == NULL ||
        (spec->selector != NATIVE_ARCADE_STREAM_SELECT_MIN &&
         spec->selector != NATIVE_ARCADE_STREAM_SELECT_MAX)) {
        return false;
    }
    axis_max = (int32_t)spec->axis_min + (int32_t)spec->axis_span;
    return axis_max <= INT16_MAX;
}

int16_t native_arcade_stream_axis_max(const NativeArcadeStreamSpec *spec)
{
    if (!native_arcade_stream_spec_valid(spec)) {
        return 0;
    }
    return (int16_t)((int32_t)spec->axis_min + (int32_t)spec->axis_span);
}

int16_t native_arcade_stream_q8_to_high(int32_t native_q8)
{
    return wrap_i16(arithmetic_shift_right_i32(native_q8, 3));
}

int16_t native_arcade_stream_native_z_q8_to_raw_high(
    int32_t native_z_q8, int16_t raw_origin_high)
{
    int32_t high = arithmetic_shift_right_i32(native_z_q8, 3);
    return wrap_i16((int32_t)raw_origin_high + high);
}

int32_t native_arcade_stream_raw_z_high_to_native_q8(
    int16_t raw_z_high, int16_t raw_origin_high)
{
    int16_t delta = wrap_i16((int32_t)raw_z_high - raw_origin_high);
    return (int32_t)delta * 8;
}

int16_t native_arcade_stream_high_to_cell(int16_t high)
{
    return (int16_t)arithmetic_shift_right_i32((int32_t)high, 3);
}

uint8_t native_arcade_stream_high_to_subcell(int16_t high)
{
    return (uint8_t)((uint16_t)high & UINT16_C(7));
}

bool native_arcade_stream_player_eligible(
    const NativeArcadeStreamPlayer *player)
{
    bool allowed_state;

    if (player == NULL || !player->present || player->active_byte != 1) {
        return false;
    }
    allowed_state = player->state_byte == 0 || player->state_byte == 1 ||
                    player->state_byte == 3 || player->state_byte == 4 ||
                    player->state_byte == 5;
    if (!allowed_state) {
        return false;
    }
    return player->mode_byte != 2 || player->conditional_long > 0;
}

NativeArcadeStreamProjection native_arcade_stream_project_player(
    const NativeArcadeStreamPlayer *player, int16_t axis)
{
    NativeArcadeStreamProjection projection = {0, 0, false};
    int16_t projected_z;
    int32_t xy_sum;
    bool special_z;

    if (player == NULL || !player->present) {
        return projection;
    }
    special_z = (player->projection_byte == UINT8_C(0x2f) ||
                 player->projection_byte == UINT8_C(0x30) ||
                 player->projection_byte == UINT8_C(0x31)) &&
                (((uint16_t)player->x_high & UINT16_C(1)) != 0) &&
                abs_68010_i32(player->velocity_x_q19) > INT32_C(0x4000);
    projected_z = special_z
                      ? wrap_i16((int32_t)player->z_high + 2)
                      : player->z_high;
    xy_sum = (int32_t)player->x_high + (int32_t)player->y_high;
    projection.cross_axis = wrap_i16((int32_t)player->y_high -
                                     (int32_t)player->x_high + 0x88);
    projection.progress = wrap_i16((int32_t)axis + projected_z + 0x54 -
                                   arithmetic_shift_right_i32(xy_sum, 1));
    projection.valid = true;
    return projection;
}

void native_arcade_stream_power_on(NativeArcadeStreamController *controller)
{
    if (controller == NULL) {
        return;
    }
    memset(controller, 0, sizeof(*controller));
}

bool native_arcade_stream_setup(
    NativeArcadeStreamController *controller,
    const NativeArcadeStreamSpec *spec,
    int16_t initial_axis,
    NativeArcadeStreamSetupCounter counter_mode)
{
    uint32_t counter;
    int8_t direction;
    int16_t fallback_target;

    if (controller == NULL || !native_arcade_stream_spec_valid(spec) ||
        initial_axis < spec->axis_min ||
        initial_axis > native_arcade_stream_axis_max(spec) ||
        (counter_mode != NATIVE_ARCADE_STREAM_CLEAR_COUNTER &&
         counter_mode != NATIVE_ARCADE_STREAM_CARRY_COUNTER)) {
        return false;
    }
    counter = controller->submitted_frame_counter;
    direction = controller->direction;
    fallback_target = controller->fallback_target;
    memset(controller, 0, sizeof(*controller));
    controller->axis = initial_axis;
    controller->direction = direction;
    controller->fallback_target = fallback_target;
    if (counter_mode == NATIVE_ARCADE_STREAM_CARRY_COUNTER) {
        controller->submitted_frame_counter = counter;
    }
    return true;
}

void native_arcade_stream_inject_submitted_frame_counter(
    NativeArcadeStreamController *controller, uint32_t counter)
{
    if (controller != NULL) {
        controller->submitted_frame_counter = counter;
    }
}

void native_arcade_stream_refresh_projections(
    NativeArcadeStreamController *controller,
    const NativeArcadeStreamPlayer players[NATIVE_ARCADE_STREAM_PLAYER_COUNT])
{
    size_t i;

    if (controller == NULL || players == NULL) {
        return;
    }
    for (i = 0; i < NATIVE_ARCADE_STREAM_PLAYER_COUNT; ++i) {
        controller->prior[i] =
            native_arcade_stream_project_player(&players[i], controller->axis);
    }
}

void native_arcade_stream_acknowledge_dirty(
    NativeArcadeStreamController *controller)
{
    if (controller != NULL) {
        controller->playfield_dirty = false;
    }
}

static bool select_progress(
    const NativeArcadeStreamController *controller,
    const NativeArcadeStreamSpec *spec,
    const NativeArcadeStreamPlayer players[NATIVE_ARCADE_STREAM_PLAYER_COUNT],
    int16_t *progress,
    int8_t *selected_player)
{
    bool found = false;
    size_t i;

    for (i = 0; i < NATIVE_ARCADE_STREAM_PLAYER_COUNT; ++i) {
        int16_t candidate;
        if (!native_arcade_stream_player_eligible(&players[i]) ||
            !controller->prior[i].valid) {
            continue;
        }
        candidate = controller->prior[i].progress;
        if (!found ||
            (spec->selector == NATIVE_ARCADE_STREAM_SELECT_MIN &&
             candidate < *progress) ||
            (spec->selector == NATIVE_ARCADE_STREAM_SELECT_MAX &&
             candidate > *progress)) {
            *progress = candidate;
            *selected_player = (int8_t)i;
            found = true;
        }
    }
    return found;
}

int16_t native_arcade_stream_sector(int16_t axis, int16_t axis_min)
{
    int32_t delta = (int32_t)axis - (int32_t)axis_min;
    int32_t shifted = arithmetic_shift_right_i32(delta, 4);
    int8_t sector = bits_to_i8((uint8_t)(uint32_t)shifted);
    return (int16_t)sector;
}

static void fill_output(
    NativeArcadeStreamOutput *output,
    const NativeArcadeStreamPlayer players[NATIVE_ARCADE_STREAM_PLAYER_COUNT],
    int16_t axis,
    const NativeArcadeStreamSpec *spec)
{
    size_t i;

    memset(output, 0, sizeof(*output));
    for (i = 0; i < NATIVE_ARCADE_STREAM_PLAYER_COUNT; ++i) {
        if (!players[i].present) {
            continue;
        }
        output->player_cell_x[i] =
            native_arcade_stream_high_to_cell(players[i].x_high);
        output->player_cell_y[i] =
            native_arcade_stream_high_to_cell(players[i].y_high);
        output->player_subcell_x[i] =
            native_arcade_stream_high_to_subcell(players[i].x_high);
        output->player_subcell_y[i] =
            native_arcade_stream_high_to_subcell(players[i].y_high);
        output->player_position_valid[i] = players[i].active_byte == 1;
    }
    output->stream_position = native_arcade_stream_sector(axis, spec->axis_min);
    output->stream_position_valid = true;
}

static int16_t synthesize_fallback(const NativeArcadeStreamController *next)
{
    if (next->direction > 0) {
        if (next->speed == 4) return STREAM_LOW_OUTER;
        if (next->speed == 2) return STREAM_LOW_INNER;
        return STREAM_LOW_DEAD;
    }
    if (next->speed == 4) return STREAM_HIGH_OUTER;
    if (next->speed == 2) return STREAM_HIGH_INNER;
    return STREAM_HIGH_DEAD;
}

bool native_arcade_stream_prepare(
    const NativeArcadeStreamController *controller,
    const NativeArcadeStreamSpec *spec,
    const NativeArcadeStreamPlayer players[NATIVE_ARCADE_STREAM_PLAYER_COUNT],
    NativeArcadeStreamPlan *plan)
{
    bool real_progress;
    bool positive;
    int8_t candidate_direction;
    int16_t progress = 0;
    int16_t old_axis;
    uint16_t old_phase;
    int8_t selected_player = -1;
    int32_t axis_candidate;
    uint16_t phase_candidate;

    if (plan == NULL) {
        return false;
    }
    memset(plan, 0, sizeof(*plan));
    plan->selected_player = -1;
    if (!controller_valid(controller) ||
        !native_arcade_stream_spec_valid(spec) || players == NULL) {
        return false;
    }
    plan->source = *controller;
    plan->next = *controller;
    plan->prepared = true;
    fill_output(&plan->output, players, controller->axis, spec);

    if (!controller->active &&
        (controller->submitted_frame_counter & UINT32_C(7)) != 0) {
        return true;
    }
    plan->polled = true;
    real_progress = select_progress(
        controller, spec, players, &progress, &selected_player);
    if (real_progress) {
        plan->next.fallback_target = 0;
    } else {
        if (!controller->active) {
            return true;
        }
        plan->used_fallback = true;
        if (plan->next.fallback_target == 0) {
            plan->next.fallback_target = synthesize_fallback(&plan->next);
        }
        progress = plan->next.fallback_target;
    }
    plan->selected_progress = progress;
    plan->selected_player = selected_player;

    if (progress < STREAM_LOW_DEAD ||
        (plan->next.active && plan->next.direction == 1)) {
        positive = true;
        candidate_direction = 1;
        if (progress < STREAM_LOW_OUTER) {
            plan->next.speed = 4;
        } else if (progress < STREAM_LOW_INNER) {
            plan->next.speed = 2;
        } else if (progress > STREAM_LOW_DEAD) {
            plan->next.speed = 1;
        }
    } else if (progress > STREAM_HIGH_DEAD ||
               (plan->next.active && plan->next.direction == -1)) {
        positive = false;
        candidate_direction = -1;
        if (progress > STREAM_HIGH_OUTER) {
            plan->next.speed = 4;
        } else if (progress > STREAM_HIGH_INNER) {
            plan->next.speed = 2;
        } else if (progress < STREAM_HIGH_DEAD) {
            plan->next.speed = 1;
        }
    } else {
        return true;
    }

    plan->movement_attempted = true;
    if (plan->next.speed == 0) {
        return true;
    }
    old_axis = plan->next.axis;
    old_phase = plan->next.phase;
    if (positive) {
        axis_candidate = (int32_t)old_axis + plan->next.speed;
        phase_candidate = (uint16_t)(((uint32_t)old_phase +
                                      (uint8_t)plan->next.speed) &
                                     STREAM_PHASE_MASK);
    } else {
        axis_candidate = (int32_t)old_axis - plan->next.speed;
        phase_candidate = (uint16_t)(((uint32_t)old_phase + 512U -
                                      (uint8_t)plan->next.speed) &
                                     STREAM_PHASE_MASK);
    }
    plan->next.axis = wrap_i16(axis_candidate);
    plan->next.phase = phase_candidate;
    if (plan->next.axis < spec->axis_min ||
        plan->next.axis > native_arcade_stream_axis_max(spec)) {
        plan->next.axis = old_axis;
        plan->next.phase = old_phase;
        plan->next.active = false;
        plan->bound_rejected = true;
    } else {
        plan->movement_accepted = true;
        plan->next.direction = candidate_direction;
        plan->next.active = true;
        plan->phase_boundary_crossed =
            (old_phase >> 3) != (phase_candidate >> 3);
        if (plan->phase_boundary_crossed) {
            plan->next.playfield_dirty = true;
        }
        if (!real_progress) {
            plan->next.fallback_target = wrap_i16(
                (int32_t)plan->next.fallback_target +
                (positive ? plan->next.speed : -plan->next.speed));
        }
        if ((positive && progress > STREAM_LOW_STOP) ||
            (!positive && progress < STREAM_HIGH_STOP)) {
            plan->next.active = false;
        }
    }
    fill_output(&plan->output, players, plan->next.axis, spec);
    return true;
}

static bool projection_equal(const NativeArcadeStreamProjection *left,
                             const NativeArcadeStreamProjection *right)
{
    return left->cross_axis == right->cross_axis &&
           left->progress == right->progress && left->valid == right->valid;
}

static bool controller_equal(const NativeArcadeStreamController *left,
                             const NativeArcadeStreamController *right)
{
    size_t i;

    if (left->axis != right->axis || left->phase != right->phase ||
        left->fallback_target != right->fallback_target ||
        left->submitted_frame_counter != right->submitted_frame_counter ||
        left->direction != right->direction || left->speed != right->speed ||
        left->active != right->active ||
        left->playfield_dirty != right->playfield_dirty) {
        return false;
    }
    for (i = 0; i < NATIVE_ARCADE_STREAM_PLAYER_COUNT; ++i) {
        if (!projection_equal(&left->prior[i], &right->prior[i])) {
            return false;
        }
    }
    return true;
}

bool native_arcade_stream_commit(
    NativeArcadeStreamController *controller,
    const NativeArcadeStreamPlan *plan)
{
    if (controller == NULL || plan == NULL || !plan->prepared ||
        !controller_equal(controller, &plan->source) ||
        !controller_valid(&plan->next)) {
        return false;
    }
    *controller = plan->next;
    return true;
}

static uint64_t hash_u8(uint64_t hash, uint8_t value)
{
    hash ^= value;
    return hash * UINT64_C(1099511628211);
}

static uint64_t hash_u16(uint64_t hash, uint16_t value)
{
    hash = hash_u8(hash, (uint8_t)value);
    return hash_u8(hash, (uint8_t)(value >> 8));
}

static uint64_t hash_u32(uint64_t hash, uint32_t value)
{
    hash = hash_u16(hash, (uint16_t)value);
    return hash_u16(hash, (uint16_t)(value >> 16));
}

uint64_t native_arcade_stream_state_hash(
    const NativeArcadeStreamController *controller)
{
    uint64_t hash = UINT64_C(14695981039346656037);
    size_t i;

    if (controller == NULL) {
        return 0;
    }
    hash = hash_u16(hash, (uint16_t)controller->axis);
    hash = hash_u16(hash, controller->phase);
    hash = hash_u16(hash, (uint16_t)controller->fallback_target);
    hash = hash_u32(hash, controller->submitted_frame_counter);
    hash = hash_u8(hash, (uint8_t)controller->direction);
    hash = hash_u8(hash, (uint8_t)controller->speed);
    hash = hash_u8(hash, controller->active ? 1U : 0U);
    hash = hash_u8(hash, controller->playfield_dirty ? 1U : 0U);
    for (i = 0; i < NATIVE_ARCADE_STREAM_PLAYER_COUNT; ++i) {
        hash = hash_u16(hash, (uint16_t)controller->prior[i].cross_axis);
        hash = hash_u16(hash, (uint16_t)controller->prior[i].progress);
        hash = hash_u8(hash, controller->prior[i].valid ? 1U : 0U);
    }
    return hash;
}
