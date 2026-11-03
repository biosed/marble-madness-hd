#include "native_arcade_dispatch_tables.h"

#include <string.h>

enum {
    PRACTICE_RECORD_COUNT = 13,
    BEGINNER_RECORD_COUNT = 9,
};

#define RECORD(minimum, maximum, x, y, z, record_kind, object_tag)         \
    {(minimum), (maximum), (x), (y), (z), (record_kind), (object_tag)}

/*
 * Constant spawn commands reached through the Practice dispatcher table, in
 * immutable source order.  Coordinates are the high words read by FUN_29CCE:
 * eight words per course cell.  Inferred labels do not claim original names.
 */
static const NativeArcadeDispatcherRecord practice_records[] = {
    RECORD(0, 13, 128, 128, 0,
           NATIVE_ARCADE_DISPATCH_RECORD_TERRAIN, 0x11),
    RECORD(0, 13, 192, 128, 0,
           NATIVE_ARCADE_DISPATCH_RECORD_BAR_PROXY, 0x1A),
    RECORD(0, 13, 128, 192, 0,
           NATIVE_ARCADE_DISPATCH_RECORD_BAR_PROXY, 0x1B),
    RECORD(0, 13, 224, 128, 0,
           NATIVE_ARCADE_DISPATCH_RECORD_BAR_PROXY, 0x1C),
    RECORD(0, 13, 128, 224, 0,
           NATIVE_ARCADE_DISPATCH_RECORD_BAR_PROXY, 0x1D),
    RECORD(0, 13, 224, 192, 0,
           NATIVE_ARCADE_DISPATCH_RECORD_BAR_PROXY, 0x1B),
    RECORD(0, 13, 192, 224, 0,
           NATIVE_ARCADE_DISPATCH_RECORD_BAR_PROXY, 0x1A),
    RECORD(0, 13, 272, 192, 0,
           NATIVE_ARCADE_DISPATCH_RECORD_BAR_PROXY, 0x1B),
    RECORD(0, 13, 192, 272, 0,
           NATIVE_ARCADE_DISPATCH_RECORD_BAR_PROXY, 0x1A),
    RECORD(3, 32, 416, 376, 0,
           NATIVE_ARCADE_DISPATCH_RECORD_BAR_PROXY, 0x1F),
    RECORD(3, 32, 384, 408, 0,
           NATIVE_ARCADE_DISPATCH_RECORD_BAR_PROXY, 0x1E),
    RECORD(13, 32, 576, 512, 0x3FDC,
           NATIVE_ARCADE_DISPATCH_RECORD_OBJECT,
           NATIVE_ARCADE_DISPATCH_TAG_FLAG),
    RECORD(13, 32, 576, 544, 0x3FDC,
           NATIVE_ARCADE_DISPATCH_RECORD_OBJECT,
           NATIVE_ARCADE_DISPATCH_TAG_FLAG),
};

/* Constant spawn commands reached through the Beginner dispatcher table. */
static const NativeArcadeDispatcherRecord beginner_records[] = {
    RECORD(13, 40, 488, 448, 0x3F88,
           NATIVE_ARCADE_DISPATCH_RECORD_TERRAIN, 0x03),
    RECORD(20, 47, 512, 624, 0x3F88,
           NATIVE_ARCADE_DISPATCH_RECORD_OBJECT,
           NATIVE_ARCADE_DISPATCH_TAG_FUNNEL),
    RECORD(20, 47, 536, 624, 0x3F30,
           NATIVE_ARCADE_DISPATCH_RECORD_OBJECT,
           NATIVE_ARCADE_DISPATCH_TAG_FUNNEL_MOUTH),
    RECORD(31, 64, 648, 688, 0x3F30,
           NATIVE_ARCADE_DISPATCH_RECORD_OBJECT,
           NATIVE_ARCADE_DISPATCH_TAG_THROAT_A),
    RECORD(31, 64, 696, 688, 0x3F30,
           NATIVE_ARCADE_DISPATCH_RECORD_OBJECT,
           NATIVE_ARCADE_DISPATCH_TAG_THROAT_B),
    RECORD(31, 64, 672, 752, 0x3F00,
           NATIVE_ARCADE_DISPATCH_RECORD_OBJECT,
           NATIVE_ARCADE_DISPATCH_TAG_THROAT_MOUTH),
    RECORD(41, 64, 840, 856, 0,
           NATIVE_ARCADE_DISPATCH_RECORD_OBJECT,
           NATIVE_ARCADE_DISPATCH_TAG_ZONE),
    RECORD(50, 64, 880, 872, 0x3EF4,
           NATIVE_ARCADE_DISPATCH_RECORD_OBJECT,
           NATIVE_ARCADE_DISPATCH_TAG_FLAG),
    RECORD(50, 64, 912, 872, 0x3EF4,
           NATIVE_ARCADE_DISPATCH_RECORD_OBJECT,
           NATIVE_ARCADE_DISPATCH_TAG_FLAG),
};

_Static_assert(sizeof(practice_records) / sizeof(practice_records[0]) ==
                   PRACTICE_RECORD_COUNT,
               "Practice record count changed");
_Static_assert(sizeof(beginner_records) / sizeof(beginner_records[0]) ==
                   BEGINNER_RECORD_COUNT,
               "Beginner record count changed");
_Static_assert((int)PRACTICE_RECORD_COUNT <=
                       (int)NATIVE_ARCADE_DISPATCH_SLOTS &&
                   (int)BEGINNER_RECORD_COUNT <=
                       (int)NATIVE_ARCADE_DISPATCH_SLOTS,
               "dispatcher records must fit the physical pool");

const NativeArcadeDispatcherTable native_arcade_dispatcher_practice = {
    UINT64_C(0x83b4e969560f9cc8),
    NATIVE_ARCADE_DISPATCH_TABLE_SCHEMA_MAJOR,
    NATIVE_ARCADE_DISPATCH_TABLE_SCHEMA_MINOR,
    NATIVE_ARCADE_RACE_PRACTICE,
    {0, 0, 0},
    PRACTICE_RECORD_COUNT,
    practice_records,
};

const NativeArcadeDispatcherTable native_arcade_dispatcher_beginner = {
    UINT64_C(0xc82f6fc37f1d3244),
    NATIVE_ARCADE_DISPATCH_TABLE_SCHEMA_MAJOR,
    NATIVE_ARCADE_DISPATCH_TABLE_SCHEMA_MINOR,
    NATIVE_ARCADE_RACE_BEGINNER,
    {0, 0, 0},
    BEGINNER_RECORD_COUNT,
    beginner_records,
};

#undef RECORD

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

static uint64_t hash_domain(uint64_t hash, const char *domain)
{
    while (*domain != '\0') {
        hash = hash_byte(hash, (uint8_t)*domain);
        ++domain;
    }
    return hash;
}

static bool reserved_zero(const uint8_t reserved[3])
{
    return reserved[0] == 0 && reserved[1] == 0 && reserved[2] == 0;
}

static bool record_valid(const NativeArcadeDispatcherRecord *record)
{
    return record->window_min <= record->window_max &&
           record->kind <= NATIVE_ARCADE_DISPATCH_RECORD_OBJECT;
}

uint64_t native_arcade_dispatcher_table_identity(
    const NativeArcadeDispatcherTable *table)
{
    uint64_t hash = UINT64_C(14695981039346656037);
    uint32_t i;

    if (table == NULL || table->records == NULL || table->record_count == 0 ||
        table->record_count > NATIVE_ARCADE_DISPATCH_MAX_RECORDS) {
        return 0;
    }
    hash = hash_domain(hash, "native-arcade-dispatch-table-v1");
    hash = hash_u16(hash, table->schema_major);
    hash = hash_u16(hash, table->schema_minor);
    hash = hash_byte(hash, table->race);
    hash = hash_u32(hash, table->record_count);
    for (i = 0; i < table->record_count; ++i) {
        const NativeArcadeDispatcherRecord *record = &table->records[i];
        hash = hash_byte(hash, (uint8_t)record->window_min);
        hash = hash_byte(hash, (uint8_t)record->window_max);
        hash = hash_u16(hash, (uint16_t)record->x_word);
        hash = hash_u16(hash, (uint16_t)record->y_word);
        hash = hash_u16(hash, (uint16_t)record->z_word);
        hash = hash_byte(hash, record->kind);
        hash = hash_byte(hash, record->tag);
    }
    return hash;
}

bool native_arcade_dispatcher_table_valid(
    const NativeArcadeDispatcherTable *table)
{
    uint32_t i;

    if (table == NULL || table->identity == 0 ||
        table->schema_major != NATIVE_ARCADE_DISPATCH_TABLE_SCHEMA_MAJOR ||
        table->schema_minor != NATIVE_ARCADE_DISPATCH_TABLE_SCHEMA_MINOR ||
        table->race > NATIVE_ARCADE_RACE_BEGINNER ||
        !reserved_zero(table->reserved) || table->records == NULL ||
        table->record_count == 0 ||
        table->record_count > NATIVE_ARCADE_DISPATCH_MAX_RECORDS ||
        native_arcade_dispatcher_table_identity(table) != table->identity) {
        return false;
    }
    for (i = 0; i < table->record_count; ++i) {
        if (!record_valid(&table->records[i])) return false;
    }
    return true;
}

bool native_arcade_dispatcher_table_canonical(
    const NativeArcadeDispatcherTable *table)
{
    if (!native_arcade_dispatcher_table_valid(table)) return false;
    if (table->race == NATIVE_ARCADE_RACE_PRACTICE) {
        return table->record_count == PRACTICE_RECORD_COUNT &&
               table->identity == UINT64_C(0x83b4e969560f9cc8);
    }
    return table->race == NATIVE_ARCADE_RACE_BEGINNER &&
           table->record_count == BEGINNER_RECORD_COUNT &&
           table->identity == UINT64_C(0xc82f6fc37f1d3244);
}

static bool object_equal(const NativeArcadeDispatchObject *a,
                         const NativeArcadeDispatchObject *b)
{
    return a->x_word == b->x_word && a->y_word == b->y_word &&
           a->z_word == b->z_word && a->active == b->active &&
           a->tag == b->tag;
}

static NativeArcadeDispatchObject object_for_record(
    const NativeArcadeDispatcherRecord *record)
{
    NativeArcadeDispatchObject object;
    object.x_word = record->x_word;
    object.y_word = record->y_word;
    object.z_word = record->z_word;
    object.active = 1;
    object.tag = record->tag;
    return object;
}

bool native_arcade_dispatch_slots_valid(
    const NativeArcadeDispatchSlots *runtime)
{
    bool owners[NATIVE_ARCADE_DISPATCH_MAX_RECORDS] = {false};
    size_t i;

    if (runtime == NULL ||
        !native_arcade_dispatcher_table_valid(runtime->table) ||
        runtime->table_identity != runtime->table->identity ||
        runtime->generation == 0) {
        return false;
    }
    for (i = 0; i < NATIVE_ARCADE_DISPATCH_SLOTS; ++i) {
        const NativeArcadeDispatchSlot *slot = &runtime->slots[i];
        if (slot->object.active > 1) return false;
        if (slot->object.active == 0) {
            if (slot->record_index != NATIVE_ARCADE_DISPATCH_RECORD_NONE ||
                slot->pending_spawn) {
                return false;
            }
            continue;
        }
        if (slot->record_index >= runtime->table->record_count ||
            owners[slot->record_index]) {
            return false;
        }
        owners[slot->record_index] = true;
        if (!slot->pending_spawn) {
            NativeArcadeDispatchObject expected = object_for_record(
                &runtime->table->records[slot->record_index]);
            if (!object_equal(&slot->object, &expected)) return false;
        }
    }
    return true;
}

static bool record_is_active(const NativeArcadeDispatchSlots *runtime,
                             uint8_t record_index)
{
    size_t i;
    for (i = 0; i < NATIVE_ARCADE_DISPATCH_SLOTS; ++i) {
        if (runtime->slots[i].object.active != 0 &&
            runtime->slots[i].record_index == record_index) {
            return true;
        }
    }
    return false;
}

static NativeArcadeDispatchSlot *first_free_slot(
    NativeArcadeDispatchSlots *runtime)
{
    size_t i;
    for (i = 0; i < NATIVE_ARCADE_DISPATCH_SLOTS; ++i) {
        if (runtime->slots[i].object.active == 0) return &runtime->slots[i];
    }
    return NULL;
}

static bool next_generation(uint64_t *generation)
{
    if (*generation == UINT64_MAX) return false;
    ++*generation;
    return true;
}

bool native_arcade_dispatch_slots_transition(
    NativeArcadeDispatchSlots *runtime,
    int8_t previous_sector,
    int8_t current_sector)
{
    NativeArcadeDispatchSlots next;
    bool changed = false;
    uint32_t i;
    size_t slot_index;

    if (!native_arcade_dispatch_slots_valid(runtime)) return false;
    next = *runtime;

    /* Allocate in immutable record order and physical first-free order. */
    for (i = 0; i < next.table->record_count; ++i) {
        const NativeArcadeDispatcherRecord *record = &next.table->records[i];
        NativeArcadeDispatchSlot *slot;
        bool at_boundary = current_sector == record->window_min ||
                           current_sector == record->window_max;
        bool entered = previous_sector < record->window_min ||
                       previous_sector > record->window_max;
        if (!at_boundary || !entered ||
            record_is_active(&next, (uint8_t)i)) {
            continue;
        }
        slot = first_free_slot(&next);
        if (slot == NULL) return false;
        /* x/y/z/tag intentionally retain the prior physical slot contents. */
        slot->object.active = 1;
        slot->record_index = (uint8_t)i;
        slot->pending_spawn = true;
        changed = true;
    }

    /* Removal is a second physical-slot pass after all allocations. */
    for (slot_index = 0; slot_index < NATIVE_ARCADE_DISPATCH_SLOTS;
         ++slot_index) {
        NativeArcadeDispatchSlot *slot = &next.slots[slot_index];
        const NativeArcadeDispatcherRecord *record;
        bool left;
        if (slot->object.active == 0) continue;
        record = &next.table->records[slot->record_index];
        left = (previous_sector == record->window_min &&
                current_sector < record->window_min) ||
               (previous_sector == record->window_max &&
                current_sector > record->window_max);
        if (!left) continue;
        slot->object.active = 0;
        slot->record_index = NATIVE_ARCADE_DISPATCH_RECORD_NONE;
        slot->pending_spawn = false;
        changed = true;
    }

    if (changed && !next_generation(&next.generation)) return false;
    *runtime = next;
    return true;
}

bool native_arcade_dispatch_slots_publish_pending(
    NativeArcadeDispatchSlots *runtime)
{
    NativeArcadeDispatchSlots next;
    bool changed = false;
    size_t i;

    if (!native_arcade_dispatch_slots_valid(runtime)) return false;
    next = *runtime;
    for (i = 0; i < NATIVE_ARCADE_DISPATCH_SLOTS; ++i) {
        NativeArcadeDispatchSlot *slot = &next.slots[i];
        if (!slot->pending_spawn) continue;
        slot->object = object_for_record(
            &next.table->records[slot->record_index]);
        slot->pending_spawn = false;
        changed = true;
    }
    if (changed && !next_generation(&next.generation)) return false;
    *runtime = next;
    return true;
}

bool native_arcade_dispatch_slots_setup(
    NativeArcadeDispatchSlots *runtime,
    const NativeArcadeDispatcherTable *table)
{
    NativeArcadeDispatchSlots next;
    size_t i;

    if (runtime == NULL || !native_arcade_dispatcher_table_canonical(table)) {
        return false;
    }
    memset(&next, 0, sizeof(next));
    next.table = table;
    next.table_identity = table->identity;
    next.generation = 1;
    for (i = 0; i < NATIVE_ARCADE_DISPATCH_SLOTS; ++i) {
        next.slots[i].record_index = NATIVE_ARCADE_DISPATCH_RECORD_NONE;
    }
    if (!native_arcade_dispatch_slots_transition(&next, -2, 0) ||
        !native_arcade_dispatch_slots_publish_pending(&next)) {
        return false;
    }
    *runtime = next;
    return true;
}

bool native_arcade_dispatch_slots_delete_record(
    NativeArcadeDispatchSlots *runtime,
    uint8_t record_index)
{
    NativeArcadeDispatchSlots next;
    size_t i;

    if (!native_arcade_dispatch_slots_valid(runtime) ||
        record_index >= runtime->table->record_count) {
        return false;
    }
    next = *runtime;
    for (i = 0; i < NATIVE_ARCADE_DISPATCH_SLOTS; ++i) {
        NativeArcadeDispatchSlot *slot = &next.slots[i];
        if (slot->object.active == 0 ||
            slot->record_index != record_index) {
            continue;
        }
        slot->object.active = 0;
        slot->record_index = NATIVE_ARCADE_DISPATCH_RECORD_NONE;
        slot->pending_spawn = false;
        if (!next_generation(&next.generation)) return false;
        *runtime = next;
        return true;
    }
    return false;
}

uint64_t native_arcade_dispatch_slots_hash(
    const NativeArcadeDispatchSlots *runtime)
{
    uint64_t hash = UINT64_C(14695981039346656037);
    size_t i;

    if (runtime == NULL) return 0;
    hash = hash_domain(hash, "native-arcade-dispatch-slots-v1");
    hash = hash_u64(hash, runtime->table_identity);
    hash = hash_u64(hash, runtime->generation);
    for (i = 0; i < NATIVE_ARCADE_DISPATCH_SLOTS; ++i) {
        const NativeArcadeDispatchSlot *slot = &runtime->slots[i];
        hash = hash_byte(hash, (uint8_t)i);
        hash = hash_u16(hash, (uint16_t)slot->object.x_word);
        hash = hash_u16(hash, (uint16_t)slot->object.y_word);
        hash = hash_u16(hash, (uint16_t)slot->object.z_word);
        hash = hash_byte(hash, slot->object.active);
        hash = hash_byte(hash, slot->object.tag);
        hash = hash_byte(hash, slot->record_index);
        hash = hash_byte(hash, slot->pending_spawn ? 1U : 0U);
    }
    return hash;
}

bool native_arcade_dispatch_slots_snapshot(
    const NativeArcadeDispatchSlots *runtime,
    NativeArcadeDispatchSlotSnapshot *snapshot)
{
    NativeArcadeDispatchSlotSnapshot next;
    size_t i;

    if (snapshot == NULL || !native_arcade_dispatch_slots_valid(runtime)) {
        return false;
    }
    next.table_identity = runtime->table_identity;
    next.generation = runtime->generation;
    for (i = 0; i < NATIVE_ARCADE_DISPATCH_SLOTS; ++i) {
        next.objects[i] = runtime->slots[i].object;
    }
    *snapshot = next;
    return true;
}

bool native_arcade_dispatch_slot_snapshot_valid(
    const NativeArcadeDispatchSlotSnapshot *snapshot)
{
    size_t i;
    if (snapshot == NULL || snapshot->table_identity == 0 ||
        snapshot->generation == 0) {
        return false;
    }
    for (i = 0; i < NATIVE_ARCADE_DISPATCH_SLOTS; ++i) {
        if (snapshot->objects[i].active > 1) return false;
    }
    return true;
}

void native_arcade_dispatch_timers_power_on(
    NativeArcadeDispatchTimers *timers)
{
    if (timers == NULL) return;
    *timers = (NativeArcadeDispatchTimers){{0, 0}, {0, 0}};
}

static uint8_t *timer_at(NativeArcadeDispatchTimers *timers,
                         NativeArcadeDispatchTimerKind kind,
                         uint8_t slot)
{
    if (timers == NULL) return NULL;
    if (kind == NATIVE_ARCADE_DISPATCH_TIMER_PLAYER &&
        slot < NATIVE_ARCADE_PLAYER_SLOTS) {
        return &timers->players[slot];
    }
    if (kind == NATIVE_ARCADE_DISPATCH_TIMER_STEELIE &&
        slot < NATIVE_ARCADE_STEELIE_SLOTS) {
        return &timers->steelies[slot];
    }
    return NULL;
}

static const uint8_t *timer_at_const(
    const NativeArcadeDispatchTimers *timers,
    NativeArcadeDispatchTimerKind kind,
    uint8_t slot)
{
    if (timers == NULL) return NULL;
    if (kind == NATIVE_ARCADE_DISPATCH_TIMER_PLAYER &&
        slot < NATIVE_ARCADE_PLAYER_SLOTS) {
        return &timers->players[slot];
    }
    if (kind == NATIVE_ARCADE_DISPATCH_TIMER_STEELIE &&
        slot < NATIVE_ARCADE_STEELIE_SLOTS) {
        return &timers->steelies[slot];
    }
    return NULL;
}

bool native_arcade_dispatch_timer_read(
    const NativeArcadeDispatchTimers *timers,
    NativeArcadeDispatchTimerKind kind,
    uint8_t slot,
    uint8_t *value)
{
    const uint8_t *selected = timer_at_const(timers, kind, slot);
    if (selected == NULL || value == NULL) return false;
    *value = *selected;
    return true;
}

bool native_arcade_dispatch_timer_write(
    NativeArcadeDispatchTimers *timers,
    NativeArcadeDispatchTimerKind kind,
    uint8_t slot,
    uint8_t value)
{
    uint8_t *selected = timer_at(timers, kind, slot);
    if (selected == NULL) return false;
    *selected = value;
    return true;
}

uint64_t native_arcade_dispatch_timers_hash(
    const NativeArcadeDispatchTimers *timers)
{
    uint64_t hash = UINT64_C(14695981039346656037);
    size_t i;
    if (timers == NULL) return 0;
    hash = hash_domain(hash, "native-arcade-dispatch-timers-v1");
    for (i = 0; i < NATIVE_ARCADE_PLAYER_SLOTS; ++i) {
        hash = hash_byte(hash, timers->players[i]);
    }
    for (i = 0; i < NATIVE_ARCADE_STEELIE_SLOTS; ++i) {
        hash = hash_byte(hash, timers->steelies[i]);
    }
    return hash;
}
