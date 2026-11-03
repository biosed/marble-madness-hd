#include "native_arcade_silly_type0f_pool.h"

#include <limits.h>
#include <string.h>

enum {
    TYPE0F_REGISTRY_FOREIGN_FIRST = 0x80,
    TYPE0F_REGISTRY_END = 0xff,
};

const NativeArcadeSillyType0fSource
    native_arcade_silly_type0f_sources[NATIVE_ARCADE_SILLY_TYPE0F_SOURCES] = {
        {0x39, 0x3f, NATIVE_ARCADE_SILLY_TYPE0F_COMMAND_SPAWN_0},
        {0x37, 0x3f, NATIVE_ARCADE_SILLY_TYPE0F_COMMAND_SPAWN_1},
        {0x31, 0x3a, NATIVE_ARCADE_SILLY_TYPE0F_COMMAND_SPAWN_2},
        {0x2f, 0x3a, NATIVE_ARCADE_SILLY_TYPE0F_COMMAND_SPAWN_3},
        {0x29, 0x3a, NATIVE_ARCADE_SILLY_TYPE0F_COMMAND_SPAWN_4},
};

const uint8_t native_arcade_silly_type0f_source_rom_bytes[30] = {
    0x39, 0x3f, 0x37, 0x3f, 0x31, 0x3a, 0x2f, 0x3a, 0x29, 0x3a,
    0x00, 0x00, 0x00, 0x54, 0x00, 0x00, 0x00, 0x55, 0x00, 0x00,
    0x00, 0x56, 0x00, 0x00, 0x00, 0x57, 0x00, 0x00, 0x00, 0x58,
};

const uint8_t native_arcade_silly_type0f_pointer_rom_bytes[40] = {
    0x00, 0x40, 0x19, 0xf8, 0x00, 0x40, 0x1a, 0x30,
    0x00, 0x40, 0x1a, 0x68, 0x00, 0x40, 0x1a, 0xa0,
    0x00, 0x40, 0x1a, 0xd8, 0x00, 0x40, 0x1b, 0x10,
    0x00, 0x40, 0x1b, 0x48, 0x00, 0x40, 0x1b, 0x80,
    0x00, 0x40, 0x1b, 0xb8, 0x00, 0x40, 0x1b, 0xf0,
};

const uint8_t native_arcade_silly_type0f_animation_rom_bytes[144] = {
    0x00, 0x02, 0x24, 0x52, 0x00, 0x02, 0x24, 0x5e,
    0xff, 0xff, 0xff, 0xff, 0x00, 0x02, 0x24, 0x6a,
    0x00, 0x02, 0x24, 0x76, 0xff, 0xff, 0xff, 0xff,
    0x00, 0x02, 0x24, 0x82, 0x00, 0x02, 0x24, 0x82,
    0x00, 0x02, 0x24, 0x82, 0x00, 0x02, 0x24, 0x82,
    0x00, 0x02, 0x24, 0x8e, 0x00, 0x02, 0x24, 0x9a,
    0x00, 0x02, 0x24, 0x8e, 0x00, 0x02, 0x24, 0x9a,
    0x00, 0x02, 0x24, 0x8e, 0x00, 0x02, 0x24, 0x9a,
    0x00, 0x02, 0x24, 0x8e, 0x00, 0x02, 0x24, 0x8e,
    0x00, 0x02, 0x24, 0x9a, 0x00, 0x02, 0x24, 0x9a,
    0x00, 0x02, 0x24, 0x8e, 0x00, 0x02, 0x24, 0x8e,
    0x00, 0x02, 0x24, 0x9a, 0x00, 0x02, 0x24, 0x9a,
    0x00, 0x02, 0x24, 0xa6, 0x00, 0x02, 0x24, 0xa6,
    0x00, 0x02, 0x24, 0xb2, 0x00, 0x02, 0x24, 0xb2,
    0x00, 0x02, 0x24, 0xbe, 0x00, 0x02, 0x24, 0xbe,
    0xff, 0xff, 0xff, 0xff, 0x00, 0x02, 0x24, 0x52,
    0x00, 0x02, 0x24, 0xa6, 0x00, 0x02, 0x24, 0xb2,
    0x00, 0x02, 0x24, 0xbe, 0xff, 0xff, 0xff, 0xff,
};

typedef struct NativeArcadeSillyType0fPlanPrivate {
    const NativeArcadeSillyType0fPlan *self;
    const NativeArcadeSillyType0fState *state_slot;
    const NativeArcadeSillyType0fPlayer *players_slot;
    const NativeArcadeSillyType0fEventBuffer *events_slot;
    const NativeArcadeSillyType0fInput *input_slot;
    const NativeArcadeSillyType0fResult *result_slot;
    uint64_t magic;
    NativeArcadeSillyType0fState state_before;
    NativeArcadeSillyType0fPlayer players_before[2];
    NativeArcadeSillyType0fEventBuffer events_before;
    NativeArcadeSillyType0fInput input_before;
    NativeArcadeSillyType0fResult result_before;
    NativeArcadeSillyType0fState next_state;
    NativeArcadeSillyType0fPlayer next_players[2];
    NativeArcadeSillyType0fEventBuffer next_events;
    NativeArcadeSillyType0fResult next_result;
    uint8_t prepared;
    uint8_t reserved[7];
    uint64_t seal;
} NativeArcadeSillyType0fPlanPrivate;

static const uint64_t type0f_plan_magic =
    UINT64_C(0x5459504530461938);

_Static_assert(sizeof(NativeArcadeSillyType0fAux) == 6,
               "auxiliary record must retain its six-byte stride");
_Static_assert(sizeof(NativeArcadeSillyType0fRecord) == 0x38,
               "type-0F record must retain its decoded 0x38-byte stride");
_Static_assert(sizeof(NativeArcadeSillyType0fResult) == 8,
               "result must have a padding-free object representation");
_Static_assert(sizeof(NativeArcadeSillyType0fPlanPrivate) <=
                   sizeof(NativeArcadeSillyType0fPlan),
               "opaque type-0F plan storage is too small");
_Static_assert(_Alignof(NativeArcadeSillyType0fPlanPrivate) <=
                   _Alignof(NativeArcadeSillyType0fPlan),
               "opaque type-0F plan storage is under-aligned");
_Static_assert(offsetof(NativeArcadeSillyType0fPlanPrivate, seal) +
                       sizeof(uint64_t) ==
                   sizeof(NativeArcadeSillyType0fPlanPrivate),
               "plan seal must be the final private field");

static uint64_t hash_byte(uint64_t hash, uint8_t value)
{
    return (hash ^ value) * UINT64_C(1099511628211);
}

static uint64_t hash_bytes(uint64_t hash, const void *data, size_t count)
{
    const uint8_t *bytes = data;
    size_t index;
    for (index = 0; index < count; ++index) {
        hash = hash_byte(hash, bytes[index]);
    }
    return hash;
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

static bool all_zero(const void *data, size_t count)
{
    const uint8_t *bytes = data;
    size_t index;
    for (index = 0; index < count; ++index) {
        if (bytes[index] != 0) return false;
    }
    return true;
}

static uint64_t state_identity(const NativeArcadeSillyType0fState *state)
{
    uint64_t hash = UINT64_C(14695981039346656037);
    hash = hash_u16(hash, state->rng);
    hash = hash_bytes(hash, state->registry, sizeof(state->registry));
    hash = hash_bytes(hash, state->reserved, sizeof(state->reserved));
    return hash_bytes(hash, state->records, sizeof(state->records));
}

static uint64_t event_identity(
    const NativeArcadeSillyType0fEventBuffer *events)
{
    uint64_t hash = UINT64_C(14695981039346656037);
    hash = hash_u64(hash, events->last_sequence);
    hash = hash_byte(hash, events->capacity);
    hash = hash_byte(hash, events->count);
    hash = hash_bytes(hash, events->reserved, sizeof(events->reserved));
    return hash_bytes(hash, events->items, sizeof(events->items));
}

static bool animation_cursor_valid(const NativeArcadeSillyType0fRecord *record)
{
    uint32_t cursor = record->animation_cursor;
    if ((cursor & UINT32_C(3)) != 2) return false;
    switch (record->state) {
    case NATIVE_ARCADE_SILLY_TYPE0F_STATE_INTRO:
        return cursor == UINT32_C(0x224ca) ||
               cursor == UINT32_C(0x224ce);
    case NATIVE_ARCADE_SILLY_TYPE0F_STATE_MOVING:
        return cursor == UINT32_C(0x224d6) ||
               cursor == UINT32_C(0x224da);
    case NATIVE_ARCADE_SILLY_TYPE0F_STATE_ENDING:
        if (cursor >= UINT32_C(0x224e2) &&
            cursor <= UINT32_C(0x2253e)) return true;
        return cursor >= UINT32_C(0x22546) &&
               cursor <= UINT32_C(0x22552);
    default:
        return false;
    }
}

static bool record_valid(const NativeArcadeSillyType0fRecord *record,
                         uint8_t index)
{
    if (record->index != index || record->active > 1) return false;
    if (record->active == 0) return true;
    if (record->state > NATIVE_ARCADE_SILLY_TYPE0F_STATE_ENDING ||
        !animation_cursor_valid(record) || record->animation_divisor == 0 ||
        record->animation_tick >= record->animation_divisor) return false;
    if (record->state == NATIVE_ARCADE_SILLY_TYPE0F_STATE_INTRO) {
        return record->animation_divisor == 8 && record->dwell == 0 &&
               record->velocity_y == -INT32_C(0x40000);
    }
    if (record->state == NATIVE_ARCADE_SILLY_TYPE0F_STATE_MOVING) {
        return (record->animation_divisor == 1 &&
                record->velocity_y == -INT32_C(0x40000)) ||
               (record->animation_divisor == 4 &&
                record->velocity_y == -INT32_C(0x20000));
    }
    if (record->animation_cursor >= UINT32_C(0x224e2) &&
        record->animation_cursor <= UINT32_C(0x2253e)) {
        return record->animation_divisor == 1;
    }
    return record->animation_divisor == 4;
}

static size_t registry_count(const NativeArcadeSillyType0fState *state)
{
    size_t index;
    for (index = 0; index < NATIVE_ARCADE_SILLY_TYPE0F_REGISTRY_CAPACITY;
         ++index) {
        if (state->registry[index] == TYPE0F_REGISTRY_END) return index;
    }
    return NATIVE_ARCADE_SILLY_TYPE0F_REGISTRY_CAPACITY;
}

static bool registry_valid(const NativeArcadeSillyType0fState *state)
{
    uint8_t local_seen[NATIVE_ARCADE_SILLY_TYPE0F_SLOTS] = {0};
    uint8_t foreign_seen[128] = {0};
    bool ended = false;
    size_t index;
    for (index = 0; index < NATIVE_ARCADE_SILLY_TYPE0F_REGISTRY_CAPACITY;
         ++index) {
        uint8_t tag = state->registry[index];
        if (tag == TYPE0F_REGISTRY_END) {
            ended = true;
        } else {
            if (ended) return false;
            if (tag < NATIVE_ARCADE_SILLY_TYPE0F_SLOTS) {
                if (local_seen[tag] != 0) return false;
                local_seen[tag] = 1;
            } else if (tag >= TYPE0F_REGISTRY_FOREIGN_FIRST) {
                uint8_t foreign = (uint8_t)(tag - TYPE0F_REGISTRY_FOREIGN_FIRST);
                if (foreign_seen[foreign] != 0) return false;
                foreign_seen[foreign] = 1;
            } else {
                return false;
            }
        }
    }
    for (index = 0; index < NATIVE_ARCADE_SILLY_TYPE0F_SLOTS; ++index) {
        if ((state->records[index].active == 1) !=
            (local_seen[index] == 1)) return false;
    }
    return true;
}

static bool state_structure_valid(const NativeArcadeSillyType0fState *state)
{
    size_t index;
    if (state == NULL || !all_zero(state->reserved, sizeof(state->reserved)) ||
        !registry_valid(state)) return false;
    for (index = 0; index < NATIVE_ARCADE_SILLY_TYPE0F_SLOTS; ++index) {
        if (!record_valid(&state->records[index], (uint8_t)index)) {
            return false;
        }
    }
    return true;
}

bool native_arcade_silly_type0f_state_valid(
    const NativeArcadeSillyType0fState *state)
{
    return state_structure_valid(state) &&
           state->identity == state_identity(state);
}

void native_arcade_silly_type0f_state_init(
    NativeArcadeSillyType0fState *state,
    uint16_t rng)
{
    size_t index;
    if (state == NULL) return;
    memset(state, 0, sizeof(*state));
    state->rng = rng;
    memset(state->registry, TYPE0F_REGISTRY_END,
           sizeof(state->registry));
    for (index = 0; index < NATIVE_ARCADE_SILLY_TYPE0F_SLOTS; ++index) {
        state->records[index].index = (uint8_t)index;
    }
    state->identity = state_identity(state);
}

bool native_arcade_silly_type0f_state_reseal(
    NativeArcadeSillyType0fState *state)
{
    if (!state_structure_valid(state)) return false;
    state->identity = state_identity(state);
    return true;
}

static bool raw_event_valid(const NativeArcadeSillyType0fRawEvent *event)
{
    if (!all_zero(event->reserved, sizeof(event->reserved)) ||
        event->slot >= NATIVE_ARCADE_SILLY_TYPE0F_SLOTS) return false;
    switch (event->kind) {
    case NATIVE_ARCADE_SILLY_TYPE0F_EVENT_SPAWN:
        return event->source < NATIVE_ARCADE_SILLY_TYPE0F_SOURCES &&
               event->command ==
                   native_arcade_silly_type0f_sources[event->source].raw_command;
    case NATIVE_ARCADE_SILLY_TYPE0F_EVENT_TERRAIN:
        return event->source == UINT8_MAX &&
               event->command == NATIVE_ARCADE_SILLY_TYPE0F_COMMAND_TERRAIN;
    case NATIVE_ARCADE_SILLY_TYPE0F_EVENT_PLAYER_HIT:
        return event->source == UINT8_MAX &&
               event->command ==
                   NATIVE_ARCADE_SILLY_TYPE0F_COMMAND_PLAYER_HIT;
    default:
        return false;
    }
}

bool native_arcade_silly_type0f_event_buffer_valid(
    const NativeArcadeSillyType0fEventBuffer *events)
{
    size_t index;
    if (events == NULL ||
        events->capacity > NATIVE_ARCADE_SILLY_TYPE0F_EVENT_CAPACITY ||
        events->count > events->capacity ||
        events->last_sequence < events->count ||
        !all_zero(events->reserved, sizeof(events->reserved))) return false;
    for (index = 0; index < events->count; ++index) {
        uint64_t expected = events->last_sequence -
                            (uint64_t)events->count + (uint64_t)index + 1;
        if (!raw_event_valid(&events->items[index]) ||
            events->items[index].sequence != expected) return false;
    }
    for (; index < NATIVE_ARCADE_SILLY_TYPE0F_EVENT_CAPACITY; ++index) {
        if (!all_zero(&events->items[index], sizeof(events->items[index]))) {
            return false;
        }
    }
    return events->identity == event_identity(events);
}

void native_arcade_silly_type0f_event_buffer_init(
    NativeArcadeSillyType0fEventBuffer *events,
    uint8_t capacity,
    uint64_t last_sequence)
{
    if (events == NULL) return;
    memset(events, 0, sizeof(*events));
    if (capacity > NATIVE_ARCADE_SILLY_TYPE0F_EVENT_CAPACITY) return;
    events->capacity = capacity;
    events->last_sequence = last_sequence;
    events->identity = event_identity(events);
}

static bool players_valid(const NativeArcadeSillyType0fPlayer *players,
                          uint8_t player_count)
{
    uint8_t index;
    if (players == NULL || player_count == 0 || player_count > 2) return false;
    for (index = 0; index < player_count; ++index) {
        if (players[index].index != index || players[index].reserved != 0) {
            return false;
        }
    }
    return true;
}

static bool input_valid(const NativeArcadeSillyType0fInput *input)
{
    if (input == NULL || input->operation > NATIVE_ARCADE_SILLY_TYPE0F_STEP_BODY ||
        input->player_count == 0 || input->player_count > 2 ||
        input->spawn_gate > 1 ||
        !all_zero(input->reserved_0, sizeof(input->reserved_0)) ||
        input->reserved_1 != 0) return false;
    if (input->operation == NATIVE_ARCADE_SILLY_TYPE0F_COLLIDE_PLAYER) {
        return input->player_slot < input->player_count &&
               input->body_counter == 0 && input->camera_height == 0 &&
               input->terrain_sampler == NULL &&
               input->terrain_context == NULL &&
               input->aux_projector == NULL && input->aux_context == NULL;
    }
    return input->player_slot == 0 && input->terrain_sampler != NULL &&
           input->aux_projector != NULL;
}

static bool ranges_overlap(const void *left, size_t left_size,
                           const void *right, size_t right_size)
{
    uintptr_t left_start = (uintptr_t)left;
    uintptr_t right_start = (uintptr_t)right;
    if (left_size == 0 || right_size == 0) return false;
    if (left_start <= right_start) {
        return right_start - left_start < left_size;
    }
    return left_start - right_start < right_size;
}

static bool prepare_storage_disjoint(
    const NativeArcadeSillyType0fPlan *plan,
    const NativeArcadeSillyType0fState *state,
    const NativeArcadeSillyType0fPlayer *players,
    const NativeArcadeSillyType0fEventBuffer *events,
    const NativeArcadeSillyType0fInput *input,
    const NativeArcadeSillyType0fResult *result,
    uint8_t player_count)
{
    const size_t player_bytes =
        (size_t)player_count * sizeof(NativeArcadeSillyType0fPlayer);
    const void *slots[] = {plan, state, players, events, input, result};
    const size_t sizes[] = {sizeof(*plan), sizeof(*state), player_bytes,
                            sizeof(*events), sizeof(*input), sizeof(*result)};
    size_t left;
    size_t right;
    for (left = 0; left < sizeof(slots) / sizeof(slots[0]); ++left) {
        for (right = left + 1; right < sizeof(slots) / sizeof(slots[0]);
             ++right) {
            if (ranges_overlap(slots[left], sizes[left], slots[right],
                               sizes[right])) return false;
        }
    }
    return true;
}

static bool callback_contexts_disjoint(
    const NativeArcadeSillyType0fPlan *plan,
    const NativeArcadeSillyType0fState *state,
    const NativeArcadeSillyType0fPlayer *players,
    const NativeArcadeSillyType0fEventBuffer *events,
    const NativeArcadeSillyType0fInput *input,
    const NativeArcadeSillyType0fResult *result)
{
    const void *contexts[] = {input->terrain_context, input->aux_context};
    const void *slots[] = {plan, state, players, events, input, result};
    const size_t sizes[] = {
        sizeof(*plan), sizeof(*state),
        (size_t)input->player_count * sizeof(*players), sizeof(*events),
        sizeof(*input), sizeof(*result),
    };
    size_t context_index;
    size_t slot_index;
    if (input->operation != NATIVE_ARCADE_SILLY_TYPE0F_STEP_BODY) {
        return true;
    }
    for (context_index = 0;
         context_index < sizeof(contexts) / sizeof(contexts[0]);
         ++context_index) {
        if (contexts[context_index] == NULL) continue;
        for (slot_index = 0;
             slot_index < sizeof(slots) / sizeof(slots[0]); ++slot_index) {
            if (ranges_overlap(contexts[context_index], 1,
                               slots[slot_index], sizes[slot_index])) {
                return false;
            }
        }
    }
    return true;
}

static uint16_t rng_step(uint16_t seed)
{
    uint8_t mixed = (uint8_t)((seed >> 8) ^ (seed & UINT16_C(0x00ff)));
    uint16_t bit;
    if (mixed == 0) mixed = UINT8_C(0x40);
    bit = (mixed & UINT8_C(0x40)) != 0 ? UINT16_C(1) : UINT16_C(0);
    return (uint16_t)((uint16_t)(seed << 1) | bit);
}

static uint8_t rng_mod2(NativeArcadeSillyType0fState *state,
                        NativeArcadeSillyType0fResult *result)
{
    state->rng = rng_step(state->rng);
    result->rng_advanced++;
    return (uint8_t)(state->rng & UINT16_C(1));
}

static int16_t high_word(int32_t value)
{
    return (int16_t)((uint32_t)value >> 16);
}

static int16_t wrap_word(int32_t value)
{
    return (int16_t)(uint16_t)value;
}

static int32_t arithmetic_shift_one(int32_t value)
{
    if (value >= 0) return value / 2;
    return -(((-value) + 1) / 2);
}

static int16_t arithmetic_shift_three_word(int16_t value)
{
    int32_t wide = value;
    if (wide >= 0) return (int16_t)(wide / 8);
    return (int16_t)(-(((-wide) + 7) / 8));
}

static bool project_record(NativeArcadeSillyType0fRecord *record,
                           uint8_t slot,
                           int16_t camera_height,
                           NativeArcadeSillyType0fAuxProjector projector,
                           void *context)
{
    int16_t x = high_word(record->x);
    int16_t y = high_word(record->y);
    int16_t z = high_word(record->z);
    int16_t cross = wrap_word((int32_t)y - (int32_t)x + INT32_C(0x88));
    int32_t average = arithmetic_shift_one((int32_t)x + (int32_t)y);
    int16_t down = wrap_word((int32_t)z + camera_height + INT32_C(0x54) -
                             average);
    uint8_t cell_x = (uint8_t)arithmetic_shift_three_word(x);
    int8_t cell_y = (int8_t)arithmetic_shift_three_word(y);
    record->packed_screen = ((uint32_t)(uint16_t)cross << 16) |
                            (uint16_t)down;
    if ((cell_x == UINT8_C(0x39) || cell_x == UINT8_C(0x31) ||
         cell_x == UINT8_C(0x29)) && cell_y >= INT8_C(0x34)) {
        NativeArcadeSillyType0fAux output[3];
        NativeArcadeSillyType0fRecord record_before = *record;
        memcpy(output, record->aux, sizeof(output));
        if (!projector(context, slot, record, output) ||
            memcmp(record, &record_before, sizeof(*record)) != 0) {
            return false;
        }
        memcpy(record->aux, output, sizeof(output));
    } else {
        size_t index;
        for (index = 0; index < NATIVE_ARCADE_SILLY_TYPE0F_AUX_RECORDS;
             ++index) {
            record->aux[index].leading = 0;
        }
    }
    return true;
}

static bool registry_append(NativeArcadeSillyType0fState *state, uint8_t slot)
{
    size_t count = registry_count(state);
    if (count >= NATIVE_ARCADE_SILLY_TYPE0F_REGISTRY_CAPACITY) return false;
    state->registry[count] = slot;
    if (count + 1 < NATIVE_ARCADE_SILLY_TYPE0F_REGISTRY_CAPACITY) {
        state->registry[count + 1] = TYPE0F_REGISTRY_END;
    }
    return true;
}

static bool registry_remove(NativeArcadeSillyType0fState *state, uint8_t slot)
{
    size_t count = registry_count(state);
    size_t index;
    for (index = 0; index < count; ++index) {
        if (state->registry[index] == slot) {
            memmove(&state->registry[index], &state->registry[index + 1],
                    count - index - 1);
            state->registry[count - 1] = TYPE0F_REGISTRY_END;
            return true;
        }
    }
    return false;
}

static bool append_event(NativeArcadeSillyType0fEventBuffer *events,
                         uint8_t command,
                         uint8_t kind,
                         uint8_t slot,
                         uint8_t source)
{
    NativeArcadeSillyType0fRawEvent *event;
    if (events->count >= events->capacity ||
        events->last_sequence == UINT64_MAX) return false;
    event = &events->items[events->count];
    memset(event, 0, sizeof(*event));
    event->sequence = ++events->last_sequence;
    event->command = command;
    event->kind = kind;
    event->slot = slot;
    event->source = source;
    events->count++;
    return true;
}

static int find_free_slot(const NativeArcadeSillyType0fState *state)
{
    size_t slot;
    for (slot = 0; slot < NATIVE_ARCADE_SILLY_TYPE0F_SLOTS; ++slot) {
        if (state->records[slot].active == 0) return (int)slot;
    }
    return -1;
}

static bool source_allowed(const NativeArcadeSillyType0fState *state,
                           size_t source,
                           uint8_t pass)
{
    uint8_t count = 0;
    int16_t existing_y = 0;
    size_t slot;
    for (slot = 0; slot < NATIVE_ARCADE_SILLY_TYPE0F_SLOTS; ++slot) {
        const NativeArcadeSillyType0fRecord *record = &state->records[slot];
        if (record->active == 1 &&
            arithmetic_shift_three_word(high_word(record->x)) ==
                (int16_t)native_arcade_silly_type0f_sources[source].cell_x) {
            existing_y = arithmetic_shift_three_word(high_word(record->y));
            count++;
            if (count >= 2) break;
        }
    }
    if (count > pass) return false;
    if (count == 1) {
        int16_t candidate_y =
            native_arcade_silly_type0f_sources[source].cell_y;
        if ((int32_t)candidate_y - existing_y < 4) return false;
    }
    return true;
}

static bool can_append_events(
    const NativeArcadeSillyType0fEventBuffer *events,
    uint8_t count)
{
    return count <= (uint8_t)(events->capacity - events->count) &&
           (uint64_t)count <= UINT64_MAX - events->last_sequence;
}

static uint8_t planned_spawn_count(
    const NativeArcadeSillyType0fState *state)
{
    NativeArcadeSillyType0fState planned = *state;
    uint8_t count = 0;
    uint8_t pass;
    for (pass = 0; pass < 2; ++pass) {
        int free_slot = find_free_slot(&planned);
        size_t source;
        if (free_slot < 0) break;
        for (source = 0; source < NATIVE_ARCADE_SILLY_TYPE0F_SOURCES;
             ++source) {
            if (source_allowed(&planned, source, pass)) {
                NativeArcadeSillyType0fRecord *record =
                    &planned.records[(size_t)free_slot];
                record->active = 1;
                record->x =
                    (int32_t)((uint32_t)native_arcade_silly_type0f_sources
                                              [source].cell_x << 19) +
                    INT32_C(0x40000);
                record->y =
                    (int32_t)((uint32_t)native_arcade_silly_type0f_sources
                                              [source].cell_y << 19) +
                    INT32_C(0x40000);
                count++;
                break;
            }
        }
    }
    return count;
}

static bool spawn_records(NativeArcadeSillyType0fState *state,
                          NativeArcadeSillyType0fEventBuffer *events,
                          const NativeArcadeSillyType0fInput *input,
                          NativeArcadeSillyType0fResult *result)
{
    uint8_t pass;
    for (pass = 0; pass < 2; ++pass) {
        size_t source;
        int free_slot = find_free_slot(state);
        if (free_slot < 0) return true;
        for (source = 0; source < NATIVE_ARCADE_SILLY_TYPE0F_SOURCES;
             ++source) {
            if (source_allowed(state, source, pass)) {
                NativeArcadeSillyType0fRecord *record =
                    &state->records[(size_t)free_slot];
                uint8_t cell_x =
                    native_arcade_silly_type0f_sources[source].cell_x;
                uint8_t cell_y =
                    native_arcade_silly_type0f_sources[source].cell_y;
                record->active = 1;
                record->state = NATIVE_ARCADE_SILLY_TYPE0F_STATE_INTRO;
                record->x = (int32_t)((uint32_t)cell_x << 19) +
                            INT32_C(0x40000);
                record->y = (int32_t)((uint32_t)cell_y << 19) +
                            INT32_C(0x40000);
                record->z = INT32_C(0x3fd80000);
                record->animation_tick = 0;
                record->dwell = 0;
                record->animation_divisor = 8;
                record->animation_cursor =
                    NATIVE_ARCADE_SILLY_TYPE0F_ANIM_INTRO;
                record->velocity_y = -INT32_C(0x40000);
                if (!project_record(record, (uint8_t)free_slot,
                                    input->camera_height,
                                    input->aux_projector,
                                    input->aux_context) ||
                    !registry_append(state, (uint8_t)free_slot) ||
                    !append_event(events,
                        native_arcade_silly_type0f_sources[source].raw_command,
                        NATIVE_ARCADE_SILLY_TYPE0F_EVENT_SPAWN,
                        (uint8_t)free_slot, (uint8_t)source)) return false;
                result->spawned++;
                result->events_appended++;
                break;
            }
        }
    }
    return true;
}

static bool cursor_terminates(uint32_t cursor)
{
    return cursor == UINT32_C(0x224d2) ||
           cursor == UINT32_C(0x224de) ||
           cursor == UINT32_C(0x22542) ||
           cursor == UINT32_C(0x22556);
}

static bool no_smaller_same_x(const NativeArcadeSillyType0fState *state,
                              uint8_t current)
{
    const NativeArcadeSillyType0fRecord *record = &state->records[current];
    int16_t x = high_word(record->x);
    int16_t y = high_word(record->y);
    size_t slot;
    for (slot = 0; slot < NATIVE_ARCADE_SILLY_TYPE0F_SLOTS; ++slot) {
        const NativeArcadeSillyType0fRecord *other = &state->records[slot];
        if (slot != current && other->active == 1 &&
            high_word(other->x) == x && y > high_word(other->y)) return false;
    }
    return true;
}

static bool advance_animation(NativeArcadeSillyType0fState *state,
                              uint8_t slot,
                              NativeArcadeSillyType0fResult *result)
{
    NativeArcadeSillyType0fRecord *record = &state->records[slot];
    uint8_t tick = (uint8_t)(record->animation_tick + 1);
    record->animation_tick = tick;
    if (record->animation_divisor > tick) return true;
    record->animation_tick = 0;
    record->animation_cursor += UINT32_C(4);
    if (!cursor_terminates(record->animation_cursor)) return true;
    if (record->state == NATIVE_ARCADE_SILLY_TYPE0F_STATE_ENDING) {
        record->active = 0;
        if (!registry_remove(state, slot)) return false;
        result->despawned++;
        return true;
    }
    record->animation_cursor = NATIVE_ARCADE_SILLY_TYPE0F_ANIM_MOVING;
    record->state = NATIVE_ARCADE_SILLY_TYPE0F_STATE_MOVING;
    if (record->dwell != 0) record->dwell--;
    if (record->dwell != 0) return true;
    if (record->velocity_y == -INT32_C(0x20000) &&
        no_smaller_same_x(state, slot)) {
        record->animation_divisor = 1;
        record->velocity_y = -INT32_C(0x40000);
        record->dwell = (uint8_t)(rng_mod2(state, result) + 4);
    } else {
        record->animation_divisor = 4;
        record->velocity_y = -INT32_C(0x20000);
        record->dwell = (uint8_t)(rng_mod2(state, result) + 1);
    }
    return true;
}

static bool step_body(NativeArcadeSillyType0fState *state,
                      NativeArcadeSillyType0fEventBuffer *events,
                      const NativeArcadeSillyType0fInput *input,
                      NativeArcadeSillyType0fResult *result)
{
    bool sticky_impact = false;
    size_t slot;
    if (input->race != NATIVE_ARCADE_SILLY_RACE) return true;
    if (input->spawn_gate == 1 && (input->body_counter & UINT32_C(7)) == 0) {
        uint8_t spawn_count = planned_spawn_count(state);
        size_t used = registry_count(state);
        if ((size_t)spawn_count >
                NATIVE_ARCADE_SILLY_TYPE0F_REGISTRY_CAPACITY - used ||
            !can_append_events(events, spawn_count) ||
            !spawn_records(state, events, input, result)) return false;
    }
    for (slot = 0; slot < NATIVE_ARCADE_SILLY_TYPE0F_SLOTS; ++slot) {
        NativeArcadeSillyType0fRecord *record = &state->records[slot];
        if (record->active == 0) continue;
        if (!advance_animation(state, (uint8_t)slot, result)) return false;
        if (record->state == NATIVE_ARCADE_SILLY_TYPE0F_STATE_MOVING) {
            int32_t old_y = record->y;
            int32_t height;
            record->y = (int32_t)((uint32_t)record->y +
                                  (uint32_t)record->velocity_y);
            if (!input->terrain_sampler(input->terrain_context, (uint8_t)slot,
                                        record->x, record->y, &height)) {
                return false;
            }
            if (height > record->z) {
                record->y = (int32_t)((uint32_t)old_y & UINT32_C(0xfffc0000));
                record->animation_cursor =
                    NATIVE_ARCADE_SILLY_TYPE0F_ANIM_TERRAIN;
                record->animation_tick = 0;
                record->animation_divisor = 1;
                record->state = NATIVE_ARCADE_SILLY_TYPE0F_STATE_ENDING;
                sticky_impact = true;
                result->impacts++;
            }
        }
        if (!project_record(record, (uint8_t)slot, input->camera_height,
                            input->aux_projector, input->aux_context)) {
            return false;
        }
        if (sticky_impact) {
            int16_t cell_x =
                arithmetic_shift_three_word(high_word(record->x));
            int16_t screen_y = (int16_t)(uint16_t)record->packed_screen;
            if (cell_x < INT16_C(0x35) && screen_y >= 0 &&
                screen_y < INT16_C(0xf0)) {
                if (!append_event(events,
                        NATIVE_ARCADE_SILLY_TYPE0F_COMMAND_TERRAIN,
                        NATIVE_ARCADE_SILLY_TYPE0F_EVENT_TERRAIN,
                        (uint8_t)slot, UINT8_MAX)) return false;
                result->events_appended++;
            }
        }
    }
    return true;
}

static bool collide_player(NativeArcadeSillyType0fState *state,
                           NativeArcadeSillyType0fPlayer *players,
                           NativeArcadeSillyType0fEventBuffer *events,
                           const NativeArcadeSillyType0fInput *input,
                           NativeArcadeSillyType0fResult *result)
{
    NativeArcadeSillyType0fPlayer *player;
    int16_t player_x;
    int16_t player_y;
    size_t slot;
    uint8_t hit_count = 0;
    if (input->race != NATIVE_ARCADE_SILLY_RACE) return true;
    player = &players[input->player_slot];
    player_x = high_word(player->x);
    player_y = high_word(player->y);
    for (slot = 0; slot < NATIVE_ARCADE_SILLY_TYPE0F_SLOTS; ++slot) {
        const NativeArcadeSillyType0fRecord *record = &state->records[slot];
        int16_t lower_x;
        int16_t upper_x;
        int16_t lower_y;
        int16_t upper_y;
        if (record->active == 0 ||
            record->state != NATIVE_ARCADE_SILLY_TYPE0F_STATE_MOVING) {
            continue;
        }
        lower_x = wrap_word((int32_t)high_word(record->x) - 6);
        upper_x = wrap_word((int32_t)lower_x + 12);
        lower_y = wrap_word((int32_t)high_word(record->y) - 4);
        upper_y = wrap_word((int32_t)lower_y + 12);
        if (player_x >= lower_x && player_x < upper_x &&
            player_y >= lower_y && player_y < upper_y) {
            hit_count++;
        }
    }
    if (!can_append_events(events, hit_count)) return false;
    for (slot = 0; slot < NATIVE_ARCADE_SILLY_TYPE0F_SLOTS; ++slot) {
        NativeArcadeSillyType0fRecord *record = &state->records[slot];
        int16_t lower_x;
        int16_t upper_x;
        int16_t lower_y;
        int16_t upper_y;
        if (record->active == 0 ||
            record->state != NATIVE_ARCADE_SILLY_TYPE0F_STATE_MOVING) {
            continue;
        }
        lower_x = wrap_word((int32_t)high_word(record->x) - 6);
        upper_x = wrap_word((int32_t)lower_x + 12);
        lower_y = wrap_word((int32_t)high_word(record->y) - 4);
        upper_y = wrap_word((int32_t)lower_y + 12);
        if (player_x >= lower_x && player_x < upper_x &&
            player_y >= lower_y && player_y < upper_y) {
            record->state = NATIVE_ARCADE_SILLY_TYPE0F_STATE_ENDING;
            record->animation_cursor = NATIVE_ARCADE_SILLY_TYPE0F_ANIM_HIT;
            record->animation_divisor = 4;
            record->animation_tick = 0;
            player->state = UINT8_C(0x0b);
            player->counter_57 = UINT8_C(0x66);
            if (!append_event(events,
                    NATIVE_ARCADE_SILLY_TYPE0F_COMMAND_PLAYER_HIT,
                    NATIVE_ARCADE_SILLY_TYPE0F_EVENT_PLAYER_HIT,
                    (uint8_t)slot, UINT8_MAX)) return false;
            result->hits++;
            result->events_appended++;
        }
    }
    return true;
}

static uint64_t plan_seal(const NativeArcadeSillyType0fPlanPrivate *plan)
{
    return hash_bytes(UINT64_C(14695981039346656037), plan,
                      offsetof(NativeArcadeSillyType0fPlanPrivate, seal));
}

static bool plan_tail_zero(const NativeArcadeSillyType0fPlan *plan)
{
    return all_zero(plan->opaque + sizeof(NativeArcadeSillyType0fPlanPrivate),
                    sizeof(plan->opaque) -
                        sizeof(NativeArcadeSillyType0fPlanPrivate));
}

static bool plan_valid(const NativeArcadeSillyType0fPlan *plan,
                       NativeArcadeSillyType0fPlanPrivate *private_copy)
{
    NativeArcadeSillyType0fPlanPrivate current;
    if (plan == NULL || !plan_tail_zero(plan)) return false;
    memcpy(&current, plan->opaque, sizeof(current));
    if (current.self != plan || current.magic != type0f_plan_magic ||
        current.prepared != 1 ||
        !all_zero(current.reserved, sizeof(current.reserved)) ||
        current.seal == 0 || current.seal != plan_seal(&current)) return false;
    if (private_copy != NULL) *private_copy = current;
    return true;
}

void native_arcade_silly_type0f_plan_init(
    NativeArcadeSillyType0fPlan *plan)
{
    if (plan != NULL) memset(plan, 0, sizeof(*plan));
}

bool native_arcade_silly_type0f_prepare(
    NativeArcadeSillyType0fPlan *plan,
    const NativeArcadeSillyType0fState *state,
    const NativeArcadeSillyType0fPlayer *players,
    const NativeArcadeSillyType0fEventBuffer *events,
    const NativeArcadeSillyType0fInput *input,
    NativeArcadeSillyType0fResult *result)
{
    NativeArcadeSillyType0fPlanPrivate next;
    NativeArcadeSillyType0fPlan zero_plan;
    size_t player_bytes;
    bool ok;
    if (plan == NULL || state == NULL || players == NULL || events == NULL ||
        input == NULL || result == NULL || !input_valid(input) ||
        !native_arcade_silly_type0f_state_valid(state) ||
        !native_arcade_silly_type0f_event_buffer_valid(events) ||
        !players_valid(players, input->player_count) ||
        !prepare_storage_disjoint(plan, state, players, events, input, result,
                                  input->player_count) ||
        !callback_contexts_disjoint(plan, state, players, events, input,
                                    result)) return false;
    memset(&zero_plan, 0, sizeof(zero_plan));
    if (memcmp(plan, &zero_plan, sizeof(zero_plan)) != 0) return false;
    memset(&next, 0, sizeof(next));
    next.self = plan;
    next.state_slot = state;
    next.players_slot = players;
    next.events_slot = events;
    next.input_slot = input;
    next.result_slot = result;
    next.magic = type0f_plan_magic;
    next.state_before = *state;
    player_bytes = (size_t)input->player_count * sizeof(*players);
    memcpy(next.players_before, players, player_bytes);
    next.events_before = *events;
    next.input_before = *input;
    next.result_before = *result;
    next.next_state = *state;
    memcpy(next.next_players, players, player_bytes);
    next.next_events = *events;
    memset(&next.next_result, 0, sizeof(next.next_result));
    next.next_result.operation = input->operation;
    if (input->operation == NATIVE_ARCADE_SILLY_TYPE0F_COLLIDE_PLAYER) {
        ok = collide_player(&next.next_state, next.next_players,
                            &next.next_events, input, &next.next_result);
    } else {
        ok = step_body(&next.next_state, &next.next_events, input,
                       &next.next_result);
    }
    if (!ok || memcmp(state, &next.state_before, sizeof(*state)) != 0 ||
        memcmp(players, next.players_before, player_bytes) != 0 ||
        memcmp(events, &next.events_before, sizeof(*events)) != 0 ||
        memcmp(input, &next.input_before, sizeof(*input)) != 0 ||
        memcmp(result, &next.result_before, sizeof(*result)) != 0 ||
        !native_arcade_silly_type0f_state_reseal(&next.next_state)) {
        return false;
    }
    next.next_events.identity = event_identity(&next.next_events);
    if (!native_arcade_silly_type0f_event_buffer_valid(&next.next_events) ||
        !players_valid(next.next_players, input->player_count)) return false;
    next.prepared = 1;
    next.seal = plan_seal(&next);
    memset(plan, 0, sizeof(*plan));
    memcpy(plan->opaque, &next, sizeof(next));
    return true;
}

bool native_arcade_silly_type0f_commit(
    NativeArcadeSillyType0fPlan *plan,
    NativeArcadeSillyType0fState *state,
    NativeArcadeSillyType0fPlayer *players,
    NativeArcadeSillyType0fEventBuffer *events,
    NativeArcadeSillyType0fResult *result)
{
    NativeArcadeSillyType0fPlanPrivate current;
    size_t player_bytes;
    if (!plan_valid(plan, &current) || state == NULL || players == NULL ||
        events == NULL || result == NULL || current.state_slot != state ||
        current.players_slot != players || current.events_slot != events ||
        current.result_slot != result ||
        !input_valid(current.input_slot) ||
        current.input_before.player_count == 0 ||
        current.input_before.player_count > 2) return false;
    player_bytes = (size_t)current.input_before.player_count *
                   sizeof(*players);
    if (!prepare_storage_disjoint(plan, state, players, events,
                                  current.input_slot, result,
                                  current.input_before.player_count) ||
        memcmp(state, &current.state_before, sizeof(*state)) != 0 ||
        memcmp(players, current.players_before, player_bytes) != 0 ||
        memcmp(events, &current.events_before, sizeof(*events)) != 0 ||
        memcmp(current.input_slot, &current.input_before,
               sizeof(current.input_before)) != 0 ||
        memcmp(result, &current.result_before, sizeof(*result)) != 0 ||
        !native_arcade_silly_type0f_state_valid(&current.next_state) ||
        !native_arcade_silly_type0f_event_buffer_valid(&current.next_events) ||
        !players_valid(current.next_players,
                       current.input_before.player_count)) return false;
    *state = current.next_state;
    memcpy(players, current.next_players, player_bytes);
    *events = current.next_events;
    *result = current.next_result;
    native_arcade_silly_type0f_plan_init(plan);
    return true;
}
