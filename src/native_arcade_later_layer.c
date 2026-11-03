#include "native_arcade_later_layer.h"

#include <limits.h>
#include <string.h>

enum {
    AERIAL_OBJECT_FIRST_LAYER = 30,
    AERIAL_OBJECT_LAST_LAYER = 35,
};

static const int16_t aerial_base_timers[24] = {
    0, 40, 80, 120, 160, 200, 40, 80, 0, 160, 120, 200,
    20, 60, 100, 140, 180, 220, 60, 100, 20, 180, 140, 220,
};

static const int16_t aerial_variant_timers[4][12] = {
    {60, 60, 60, 60, 60, 60, 60, 60, 60, 60, 60, 60},
    {60, 60, 60, 60, 60, 60, 60, 60, 60, 60, 60, 60},
    {20, 20, 100, 100, 40, 40, 60, 60, 100, 100, 80, 80},
    {20, 40, 60, 40, 60, 80, 60, 80, 20, 80, 20, 40},
};

static const int8_t aerial_cell_x[36] = {
    0x45, 0x46, 0x47, 0x45, 0x46, 0x47,
    0x45, 0x46, 0x47, 0x45, 0x46, 0x47,
    0x45, 0x46, 0x47, 0x45, 0x46, 0x47,
    0x45, 0x46, 0x47, 0x45, 0x46, 0x47,
    0x4c, 0x4d, 0x4e, 0x4c, 0x4d, 0x4e,
    0x4c, 0x4d, 0x4e, 0x4c, 0x4d, 0x4e,
};

static const int8_t aerial_cell_y[36] = {
    0x37, 0x37, 0x37, 0x38, 0x38, 0x38,
    0x39, 0x39, 0x39, 0x3a, 0x3a, 0x3a,
    0x3f, 0x3f, 0x3f, 0x40, 0x40, 0x40,
    0x41, 0x41, 0x41, 0x42, 0x42, 0x42,
    0x4a, 0x4a, 0x4a, 0x4b, 0x4b, 0x4b,
    0x4c, 0x4c, 0x4c, 0x4d, 0x4d, 0x4d,
};

static const int16_t aerial_height[36] = {
    0x3fac, 0x3fac, 0x3fac, 0x3fac, 0x3fac, 0x3fac,
    0x3fac, 0x3fac, 0x3fac, 0x3fac, 0x3fac, 0x3fac,
    0x3f98, 0x3f98, 0x3f98, 0x3f98, 0x3f98, 0x3f98,
    0x3f98, 0x3f98, 0x3f98, 0x3f98, 0x3f98, 0x3f98,
    0x3f98, 0x3f98, 0x3f98, 0x3f98, 0x3f98, 0x3f98,
    0x3f98, 0x3f98, 0x3f98, 0x3f98, 0x3f98, 0x3f98,
};

static const uint8_t aerial_object_tags[6] = {
    0x0b, 0x0b, 0x0d, 0x0b, 0x0b, 0x0d,
};

static const uint8_t aerial_object_commands[6] = {
    0x47, 0x49, 0x4b, 0x4d, 0x4f, 0x51,
};

typedef struct NativeArcadeLaterLayerPlanPrivate {
    const NativeArcadeLaterLayerPlan *self;
    const NativeArcadeLaterLayerState *state_slot;
    const NativeArcadeLaterLayerEventBuffer *event_slot;
    const NativeArcadeLaterLayerResult *result_slot;
    uint64_t magic;
    uint64_t state_snapshot_identity;
    uint64_t event_snapshot_identity;
    NativeArcadeLaterLayerState next_state;
    NativeArcadeLaterLayerEventBuffer next_events;
    NativeArcadeLaterLayerResult result_before;
    NativeArcadeLaterLayerResult next_result;
    uint8_t prepared;
    uint8_t reserved[7];
    uint64_t seal;
} NativeArcadeLaterLayerPlanPrivate;

static const uint64_t later_layer_plan_magic =
    UINT64_C(0x4c41594552313396);

_Static_assert(sizeof(NativeArcadeLaterLayerRecord) == 16,
               "Aerial record must preserve the decoded 16-byte stride");
_Static_assert(sizeof(NativeArcadeLaterLayerResult) == 16,
               "result must have a padding-free object representation");
_Static_assert(sizeof(NativeArcadeLaterLayerPlanPrivate) <=
                   sizeof(NativeArcadeLaterLayerPlan),
               "opaque later-layer plan storage is too small");
_Static_assert(_Alignof(NativeArcadeLaterLayerPlanPrivate) <=
                   _Alignof(NativeArcadeLaterLayerPlan),
               "opaque later-layer plan storage is under-aligned");
_Static_assert(offsetof(NativeArcadeLaterLayerPlanPrivate, seal) +
                       sizeof(uint64_t) ==
                   sizeof(NativeArcadeLaterLayerPlanPrivate),
               "plan seal must be the final private field");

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

static uint64_t hash_bytes(uint64_t hash, const uint8_t *bytes, size_t count)
{
    size_t index;
    for (index = 0; index < count; ++index) {
        hash = hash_byte(hash, bytes[index]);
    }
    return hash;
}

static uint64_t state_identity(const NativeArcadeLaterLayerState *state)
{
    uint64_t hash = UINT64_C(14695981039346656037);
    size_t index;
    hash = hash_u16(hash, state->rng);
    hash = hash_u16(hash, state->layer_timer);
    hash = hash_byte(hash, state->cue_latch);
    hash = hash_byte(hash, state->aerial_active);
    hash = hash_byte(hash, state->aerial_variant);
    hash = hash_byte(hash, state->reserved);
    for (index = 0; index < NATIVE_ARCADE_LATER_LAYER_AERIAL_RECORDS;
         ++index) {
        const NativeArcadeLaterLayerRecord *record = &state->records[index];
        hash = hash_byte(hash, record->index);
        hash = hash_byte(hash, record->retained_1);
        hash = hash_u16(hash, (uint16_t)record->timer);
        hash = hash_byte(hash, (uint8_t)record->cell_x);
        hash = hash_byte(hash, (uint8_t)record->cell_y);
        hash = hash_u16(hash, (uint16_t)record->height);
        hash = hash_bytes(hash, record->retained_tail,
                          sizeof(record->retained_tail));
    }
    hash = hash_bytes(hash, state->registry, sizeof(state->registry));
    for (index = 0; index < NATIVE_ARCADE_LATER_LAYER_DESCRIPTOR_COUNT;
         ++index) {
        hash = hash_byte(hash, state->descriptors[index].kind);
        hash = hash_byte(hash, state->descriptors[index].record_index);
    }
    for (index = 0; index < NATIVE_ARCADE_LATER_LAYER_SCRIPT_SLOTS;
         ++index) {
        const NativeArcadeLaterLayerScriptSlot *slot = &state->scripts[index];
        hash = hash_byte(hash, slot->active);
        hash = hash_byte(hash, slot->state);
        hash = hash_byte(hash, slot->layer);
        hash = hash_byte(hash, slot->tag);
        hash = hash_byte(hash, slot->counter_1c);
        hash = hash_byte(hash, slot->counter_22);
        hash = hash_byte(hash, slot->counter_23);
        hash = hash_byte(hash, slot->reserved);
        hash = hash_u32(hash, slot->script_pc);
        hash = hash_u32(hash, slot->animation_pc_a);
        hash = hash_u32(hash, slot->animation_pc_b);
        hash = hash_u32(hash, slot->pose);
        hash = hash_bytes(hash, slot->retained, sizeof(slot->retained));
    }
    hash = hash_u16(hash, (uint16_t)state->grid.x_q3);
    hash = hash_u16(hash, (uint16_t)state->grid.y_q3);
    hash = hash_u16(hash, (uint16_t)state->grid.retained_height);
    hash = hash_u16(hash, (uint16_t)state->grid.cell_x);
    hash = hash_u16(hash, (uint16_t)state->grid.cell_y);
    hash = hash_u16(hash, (uint16_t)state->grid.remainder_x);
    hash = hash_u16(hash, (uint16_t)state->grid.remainder_y);
    hash = hash_u16(hash, state->grid.x_before_y);
    for (index = 0; index < 4; ++index) {
        hash = hash_u32(hash, state->grid.retained_corner_cache[index]);
    }
    return hash;
}

static uint64_t event_identity(
    const NativeArcadeLaterLayerEventBuffer *events)
{
    uint64_t hash = UINT64_C(14695981039346656037);
    hash = hash_u64(hash, events->last_sequence);
    hash = hash_byte(hash, events->capacity);
    hash = hash_byte(hash, events->count);
    hash = hash_bytes(hash, events->reserved, sizeof(events->reserved));
    hash = hash_u64(hash, events->event.sequence);
    hash = hash_byte(hash, events->event.command);
    return hash_bytes(hash, events->event.reserved,
                      sizeof(events->event.reserved));
}

static bool all_zero(const uint8_t *bytes, size_t count)
{
    size_t index;
    for (index = 0; index < count; ++index) {
        if (bytes[index] != 0) return false;
    }
    return true;
}

static bool registry_valid(const NativeArcadeLaterLayerState *state)
{
    uint8_t seen[NATIVE_ARCADE_LATER_LAYER_DESCRIPTOR_COUNT] = {0};
    bool ended = false;
    size_t index;
    for (index = 0; index < NATIVE_ARCADE_LATER_LAYER_REGISTRY_BYTES;
         ++index) {
        uint8_t tag = state->registry[index];
        if (tag == UINT8_MAX) {
            ended = true;
        } else {
            if (ended || seen[tag] != 0) return false;
            seen[tag] = 1;
        }
    }
    return true;
}

static bool state_shape_valid(const NativeArcadeLaterLayerState *state)
{
    size_t index;
    if (state == NULL || state->aerial_active > 1 ||
        state->aerial_variant > 3 || state->reserved != 0 ||
        state->grid.x_before_y > 1 || !registry_valid(state)) {
        return false;
    }
    for (index = 0; index < NATIVE_ARCADE_LATER_LAYER_SCRIPT_SLOTS;
         ++index) {
        if (state->scripts[index].active > 1 ||
            state->scripts[index].reserved != 0) {
            return false;
        }
    }
    if (state->aerial_active != 0) {
        for (index = 0; index < NATIVE_ARCADE_LATER_LAYER_AERIAL_RECORDS;
             ++index) {
            if (state->records[index].index != index) return false;
        }
    }
    return true;
}

bool native_arcade_later_layer_state_valid(
    const NativeArcadeLaterLayerState *state)
{
    return state_shape_valid(state) && state->identity != 0 &&
           state->identity == state_identity(state);
}

bool native_arcade_later_layer_state_reseal(
    NativeArcadeLaterLayerState *state)
{
    uint64_t identity;
    if (!state_shape_valid(state)) return false;
    identity = state_identity(state);
    if (identity == 0) return false;
    state->identity = identity;
    return true;
}

void native_arcade_later_layer_state_init(
    NativeArcadeLaterLayerState *state)
{
    if (state == NULL) return;
    memset(state, 0, sizeof(*state));
    memset(state->registry, UINT8_MAX, sizeof(state->registry));
    (void)native_arcade_later_layer_state_reseal(state);
}

bool native_arcade_later_layer_event_buffer_valid(
    const NativeArcadeLaterLayerEventBuffer *events)
{
    if (events == NULL || events->capacity > 1 ||
        events->count > events->capacity ||
        !all_zero(events->reserved, sizeof(events->reserved)) ||
        !all_zero(events->event.reserved,
                  sizeof(events->event.reserved))) {
        return false;
    }
    if (events->count == 0) {
        if (events->event.sequence != 0 || events->event.command != 0) {
            return false;
        }
    } else if (events->event.sequence == 0 ||
               events->event.sequence != events->last_sequence) {
        return false;
    }
    return events->identity != 0 &&
           events->identity == event_identity(events);
}

void native_arcade_later_layer_event_buffer_init(
    NativeArcadeLaterLayerEventBuffer *events,
    uint8_t capacity,
    uint64_t last_sequence)
{
    if (events == NULL) return;
    memset(events, 0, sizeof(*events));
    events->capacity = capacity;
    events->last_sequence = last_sequence;
    events->identity = event_identity(events);
}

void native_arcade_later_layer_plan_init(NativeArcadeLaterLayerPlan *plan)
{
    if (plan != NULL) memset(plan, 0, sizeof(*plan));
}

static bool input_valid(const NativeArcadeLaterLayerInput *input)
{
    size_t index;
    if (input == NULL ||
        input->race < NATIVE_ARCADE_LATER_RACE_INTERMEDIATE ||
        input->race > NATIVE_ARCADE_LATER_RACE_ULTIMATE ||
        input->muted > 1 || input->player_count == 0 ||
        input->player_count > NATIVE_ARCADE_LATER_LAYER_PLAYER_SLOTS ||
        !all_zero(input->reserved, sizeof(input->reserved))) {
        return false;
    }
    for (index = 0; index < NATIVE_ARCADE_LATER_LAYER_PLAYER_SLOTS;
         ++index) {
        if (input->players[index].active > 1 ||
            !all_zero(input->players[index].reserved,
                      sizeof(input->players[index].reserved)) ||
            (index >= input->player_count &&
             (input->players[index].active != 0 ||
              input->players[index].live_layer != 0))) {
            return false;
        }
    }
    return true;
}

static bool aerial_scripts_valid(const NativeArcadeLaterLayerState *state)
{
    uint8_t counts[6] = {0};
    size_t index;
    for (index = 0; index < NATIVE_ARCADE_LATER_LAYER_SCRIPT_SLOTS;
         ++index) {
        const NativeArcadeLaterLayerScriptSlot *slot = &state->scripts[index];
        if (slot->active != 0 &&
            slot->layer >= AERIAL_OBJECT_FIRST_LAYER &&
            slot->layer <= AERIAL_OBJECT_LAST_LAYER) {
            size_t object_index =
                (size_t)(slot->layer - AERIAL_OBJECT_FIRST_LAYER);
            if (slot->tag != aerial_object_tags[object_index] ||
                (slot->state != 2 && slot->state != 4) ||
                counts[object_index] != 0) {
                return false;
            }
            counts[object_index] = 1;
        }
    }
    for (index = 0; index < 6; ++index) {
        if (counts[index] != 1) return false;
    }
    return true;
}

static bool ranges_overlap(const void *left, size_t left_size,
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

static bool prepare_storage_disjoint(
    const NativeArcadeLaterLayerPlan *plan,
    const NativeArcadeLaterLayerState *state,
    const NativeArcadeLaterLayerEventBuffer *events,
    const NativeArcadeLaterLayerInput *input,
    const NativeArcadeLaterLayerResult *result)
{
    return !ranges_overlap(plan, sizeof(*plan), state, sizeof(*state)) &&
           !ranges_overlap(plan, sizeof(*plan), events, sizeof(*events)) &&
           !ranges_overlap(plan, sizeof(*plan), input, sizeof(*input)) &&
           !ranges_overlap(plan, sizeof(*plan), result, sizeof(*result)) &&
           !ranges_overlap(state, sizeof(*state), events, sizeof(*events)) &&
           !ranges_overlap(state, sizeof(*state), input, sizeof(*input)) &&
           !ranges_overlap(state, sizeof(*state), result, sizeof(*result)) &&
           !ranges_overlap(events, sizeof(*events), input, sizeof(*input)) &&
           !ranges_overlap(events, sizeof(*events), result, sizeof(*result)) &&
           !ranges_overlap(input, sizeof(*input), result, sizeof(*result));
}

static bool commit_storage_disjoint(
    const NativeArcadeLaterLayerPlan *plan,
    const NativeArcadeLaterLayerState *state,
    const NativeArcadeLaterLayerEventBuffer *events,
    const NativeArcadeLaterLayerResult *result)
{
    return !ranges_overlap(plan, sizeof(*plan), state, sizeof(*state)) &&
           !ranges_overlap(plan, sizeof(*plan), events, sizeof(*events)) &&
           !ranges_overlap(plan, sizeof(*plan), result, sizeof(*result)) &&
           !ranges_overlap(state, sizeof(*state), events, sizeof(*events)) &&
           !ranges_overlap(state, sizeof(*state), result, sizeof(*result)) &&
           !ranges_overlap(events, sizeof(*events), result, sizeof(*result));
}

static uint16_t rng_step(uint16_t seed)
{
    uint8_t mixed = (uint8_t)((seed >> 8) ^ (seed & UINT16_C(0x00ff)));
    uint16_t bit;
    if (mixed == 0) mixed = UINT8_C(0x40);
    bit = (mixed & UINT8_C(0x40)) != 0 ? UINT16_C(1) : UINT16_C(0);
    return (uint16_t)((uint16_t)(seed << 1) | bit);
}

static void grid_from_record(NativeArcadeLaterLayerGridScratch *grid,
                             const NativeArcadeLaterLayerRecord *record)
{
    grid->x_q3 = (int16_t)((int16_t)record->cell_x * 8);
    grid->y_q3 = (int16_t)((int16_t)record->cell_y * 8);
    grid->remainder_x = (int16_t)((uint16_t)grid->x_q3 & UINT16_C(7));
    grid->remainder_y = (int16_t)((uint16_t)grid->y_q3 & UINT16_C(7));
    grid->cell_x = record->cell_x;
    grid->cell_y = record->cell_y;
    grid->x_before_y =
        grid->remainder_y >= grid->remainder_x ? UINT16_C(1) : UINT16_C(0);
}

static void activate_aerial(NativeArcadeLaterLayerState *state,
                            NativeArcadeLaterLayerResult *result)
{
    size_t index;
    state->rng = rng_step(rng_step(rng_step(state->rng)));
    state->aerial_variant = (uint8_t)(state->rng & UINT16_C(3));
    for (index = 0; index < NATIVE_ARCADE_LATER_LAYER_AERIAL_RECORDS;
         ++index) {
        NativeArcadeLaterLayerRecord *record = &state->records[index];
        record->index = (uint8_t)index;
        record->timer = index < 24
                            ? aerial_base_timers[index]
                            : aerial_variant_timers[state->aerial_variant]
                                                   [index - 24];
        record->cell_x = aerial_cell_x[index];
        record->cell_y = aerial_cell_y[index];
        grid_from_record(&state->grid, record);
        record->height = aerial_height[index];
    }
    state->aerial_active = 1;
    result->rng_advanced = 1;
    result->aerial_activated = 1;
}

static void registry_remove(NativeArcadeLaterLayerState *state,
                            uint8_t kind, uint8_t record_index)
{
    size_t position;
    for (position = 0;
         position < NATIVE_ARCADE_LATER_LAYER_REGISTRY_BYTES &&
         state->registry[position] != UINT8_MAX;
         ++position) {
        uint8_t tag = state->registry[position];
        if (state->descriptors[tag].kind == kind &&
            state->descriptors[tag].record_index == record_index) {
            size_t next = position + 1;
            state->descriptors[tag].kind = 0;
            while (next < NATIVE_ARCADE_LATER_LAYER_REGISTRY_BYTES &&
                   state->registry[next] != UINT8_MAX) {
                state->registry[next - 1] = state->registry[next];
                ++next;
            }
            state->registry[next - 1] = UINT8_MAX;
            return;
        }
    }
}

static void teardown_aerial(NativeArcadeLaterLayerState *state,
                            NativeArcadeLaterLayerResult *result)
{
    size_t index;
    for (index = 0; index < NATIVE_ARCADE_LATER_LAYER_AERIAL_RECORDS;
         ++index) {
        NativeArcadeLaterLayerRecord *record = &state->records[index];
        if (record->timer == -1) {
            registry_remove(state, UINT8_C(0x29), (uint8_t)index);
        }
        record->timer = 0;
        record->cell_x = 0;
        record->cell_y = 0;
        record->height = 0;
    }
    state->aerial_active = 0;
    result->aerial_torn_down = 1;
}

static bool aerial_players_active(const NativeArcadeLaterLayerInput *input)
{
    size_t index;
    for (index = 0; index < input->player_count; ++index) {
        if (input->players[index].active != 0 &&
            (input->players[index].live_layer == 4 ||
             input->players[index].live_layer == 5)) {
            return true;
        }
    }
    return false;
}

static void transition_script(NativeArcadeLaterLayerScriptSlot *slot)
{
    if (slot->tag == UINT8_C(0x0b)) {
        slot->script_pc = UINT32_C(0x1d772);
        slot->animation_pc_a = UINT32_C(0x21fc2);
        slot->animation_pc_b = UINT32_C(0x21fc2);
    } else {
        slot->script_pc = UINT32_C(0x1d7b8);
        slot->animation_pc_a = UINT32_C(0x22052);
        slot->animation_pc_b = UINT32_C(0x22052);
    }
    slot->counter_1c = 1;
    slot->counter_22 = 0;
    slot->counter_23 = 2;
    slot->state = 2;
}

static bool apply_core(NativeArcadeLaterLayerState *state,
                       NativeArcadeLaterLayerEventBuffer *events,
                       const NativeArcadeLaterLayerInput *input,
                       NativeArcadeLaterLayerResult *result)
{
    bool command_present = false;
    uint8_t command = 0;
    size_t index;
    memset(result, 0, sizeof(*result));
    result->race = input->race;
    result->target_layer = input->target_layer;

    if (input->race == NATIVE_ARCADE_LATER_RACE_SILLY) {
        if (input->target_layer == 5 &&
            (state->cue_latch & UINT8_C(1)) == 0) {
            command_present = true;
            command = UINT8_C(0x15);
            state->cue_latch |= UINT8_C(1);
        } else if (input->target_layer == 6 &&
                   (state->cue_latch & UINT8_C(2)) == 0) {
            command_present = true;
            command = UINT8_C(0x16);
            state->cue_latch |= UINT8_C(2);
        }
    } else if (input->race == NATIVE_ARCADE_LATER_RACE_AERIAL) {
        bool players_active;
        if (input->target_layer == 20 &&
            (state->cue_latch & UINT8_C(1)) == 0) {
            command_present = true;
            command = UINT8_C(0x0f);
            state->cue_latch |= UINT8_C(1);
        } else if ((input->target_layer == 7 || input->target_layer == 6) &&
                   (state->cue_latch & UINT8_C(2)) == 0) {
            command_present = true;
            command = UINT8_C(0x12);
            state->cue_latch |= UINT8_C(2);
            state->layer_timer = 60;
        }

        players_active = aerial_players_active(input);
        if (state->aerial_active == 0 && players_active) {
            activate_aerial(state, result);
        } else if (state->aerial_active != 0 && !players_active) {
            teardown_aerial(state, result);
        }

        if (input->target_layer >= AERIAL_OBJECT_FIRST_LAYER &&
            input->target_layer <= AERIAL_OBJECT_LAST_LAYER) {
            size_t object_index =
                (size_t)(input->target_layer - AERIAL_OBJECT_FIRST_LAYER);
            for (index = 0;
                 index < NATIVE_ARCADE_LATER_LAYER_SCRIPT_SLOTS; ++index) {
                NativeArcadeLaterLayerScriptSlot *slot =
                    &state->scripts[index];
                if (slot->active != 0 && slot->state == 4 &&
                    slot->layer == input->target_layer) {
                    if (command_present) return false;
                    command_present = true;
                    command = aerial_object_commands[object_index];
                    transition_script(slot);
                    result->script_transitioned = 1;
                }
            }
        }
    }

    if (command_present) {
        if (events->count >= events->capacity ||
            events->last_sequence == UINT64_MAX) {
            return false;
        }
        events->last_sequence += 1;
        events->count = (uint8_t)(events->count + 1);
        events->event.sequence = events->last_sequence;
        events->event.command = input->muted != 0 ? 0 : command;
        result->event_sequence = events->last_sequence;
        result->emitted = 1;
        result->raw_command = events->event.command;
    }
    return true;
}

static bool plan_is_zero(const NativeArcadeLaterLayerPlan *plan)
{
    return plan != NULL && all_zero(plan->opaque, sizeof(plan->opaque));
}

static uint64_t plan_seal(const NativeArcadeLaterLayerPlanPrivate *values)
{
    const uint8_t *bytes = (const uint8_t *)(const void *)values;
    uint64_t hash = UINT64_C(14695981039346656037);
    size_t index;
    for (index = 0; index < offsetof(NativeArcadeLaterLayerPlanPrivate, seal);
         ++index) {
        hash = hash_byte(hash, bytes[index]);
    }
    return hash;
}

static bool plan_tail_zero(const NativeArcadeLaterLayerPlan *plan)
{
    return all_zero(plan->opaque + sizeof(NativeArcadeLaterLayerPlanPrivate),
                    sizeof(*plan) -
                        sizeof(NativeArcadeLaterLayerPlanPrivate));
}

static bool plan_valid(const NativeArcadeLaterLayerPlan *plan,
                       NativeArcadeLaterLayerPlanPrivate *validated)
{
    NativeArcadeLaterLayerPlanPrivate current;
    if (plan == NULL || validated == NULL) return false;
    memcpy(&current, plan->opaque, sizeof(current));
    if (current.seal == 0 || current.seal != plan_seal(&current) ||
        !plan_tail_zero(plan) || current.self != plan ||
        current.state_slot == NULL || current.event_slot == NULL ||
        current.result_slot == NULL || current.magic != later_layer_plan_magic ||
        current.prepared != 1 ||
        !all_zero(current.reserved, sizeof(current.reserved)) ||
        !native_arcade_later_layer_state_valid(&current.next_state) ||
        !native_arcade_later_layer_event_buffer_valid(&current.next_events) ||
        current.next_result.emitted > 1 ||
        current.next_result.rng_advanced > 1 ||
        current.next_result.aerial_activated > 1 ||
        current.next_result.aerial_torn_down > 1 ||
        current.next_result.script_transitioned > 1) {
        return false;
    }
    *validated = current;
    return true;
}

bool native_arcade_later_layer_prepare(
    NativeArcadeLaterLayerPlan *plan,
    const NativeArcadeLaterLayerState *state,
    const NativeArcadeLaterLayerEventBuffer *events,
    const NativeArcadeLaterLayerInput *input,
    NativeArcadeLaterLayerResult *result)
{
    NativeArcadeLaterLayerPlan next_plan;
    NativeArcadeLaterLayerPlanPrivate values;
    if (plan == NULL || state == NULL || events == NULL || input == NULL ||
        result == NULL ||
        !prepare_storage_disjoint(plan, state, events, input, result)) {
        return false;
    }
    if (!plan_is_zero(plan) ||
        !native_arcade_later_layer_state_valid(state) ||
        !native_arcade_later_layer_event_buffer_valid(events) ||
        !input_valid(input) ||
        (input->race == NATIVE_ARCADE_LATER_RACE_AERIAL &&
         !aerial_scripts_valid(state))) {
        return false;
    }
    memset(&next_plan, 0, sizeof(next_plan));
    memset(&values, 0, sizeof(values));
    values.self = plan;
    values.state_slot = state;
    values.event_slot = events;
    values.result_slot = result;
    values.magic = later_layer_plan_magic;
    values.state_snapshot_identity = state_identity(state);
    values.event_snapshot_identity = event_identity(events);
    values.next_state = *state;
    values.next_events = *events;
    values.result_before = *result;
    if (!apply_core(&values.next_state, &values.next_events, input,
                    &values.next_result)) {
        return false;
    }
    values.next_state.identity = state_identity(&values.next_state);
    values.next_events.identity = event_identity(&values.next_events);
    if (values.next_state.identity == 0 || values.next_events.identity == 0) {
        return false;
    }
    values.prepared = 1;
    values.seal = plan_seal(&values);
    memcpy(next_plan.opaque, &values, sizeof(values));
    *plan = next_plan;
    return true;
}

bool native_arcade_later_layer_commit(
    NativeArcadeLaterLayerPlan *plan,
    NativeArcadeLaterLayerState *state,
    NativeArcadeLaterLayerEventBuffer *events,
    NativeArcadeLaterLayerResult *result)
{
    NativeArcadeLaterLayerPlanPrivate prepared;
    NativeArcadeLaterLayerState next_state;
    NativeArcadeLaterLayerEventBuffer next_events;
    NativeArcadeLaterLayerResult next_result;
    if (plan == NULL || state == NULL || events == NULL || result == NULL ||
        !commit_storage_disjoint(plan, state, events, result) ||
        !plan_valid(plan, &prepared) || prepared.state_slot != state ||
        prepared.event_slot != events || prepared.result_slot != result ||
        !native_arcade_later_layer_state_valid(state) ||
        !native_arcade_later_layer_event_buffer_valid(events) ||
        state_identity(state) != prepared.state_snapshot_identity ||
        event_identity(events) != prepared.event_snapshot_identity ||
        memcmp(result, &prepared.result_before, sizeof(*result)) != 0) {
        return false;
    }
    next_state = prepared.next_state;
    next_events = prepared.next_events;
    next_result = prepared.next_result;
    *state = next_state;
    *events = next_events;
    *result = next_result;
    memset(plan, 0, sizeof(*plan));
    return true;
}
